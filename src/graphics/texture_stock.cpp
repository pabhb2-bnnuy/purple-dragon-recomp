#include "graphics/texture_stock.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>

#include "core/slow_notes.h"
#include "graphics/gpu_tools.h"
#include "textures/bc7.h"
#include "textures/enlarge.h"

namespace purple {
namespace {

struct Usual {
    Uint32 width, height;
    std::size_t count;
};
// A little more than what the first pictures of the game's levels need.
constexpr Usual kUsual[] = {{128, 128, 48}, {64, 64, 16}, {64, 128, 12}, {128, 64, 10}, {32, 32, 6},
                            {256, 256, 4},  {256, 128, 3}, {256, 64, 3}, {64, 32, 3},   {128, 32, 2}};
constexpr std::uint64_t kInUse = 2;   // the frame before may be on its way to the graphics card
constexpr std::uint64_t kKept = 120;  // how many frames the rest stay

}  // namespace

TextureStock::TextureStock(SDL_GPUDevice* device) : device_(device) { keep(1, false, true); }

void TextureStock::keep_large(bool wanted) { keep(kLarger, true, wanted); }

void TextureStock::keep(std::uint32_t times, bool packed, bool wanted) {
    const std::scoped_lock lock(mutex_);
    for (const Usual& usual : kUsual) {
        const Uint32 w = usual.width * times, h = usual.height * times;
        const Size size{w, h, packed ? bc7_levels(w, h) : static_cast<Uint32>(std::bit_width(std::max(w, h))), packed};
        Shelf& shelf = shelves_[size];
        shelf.wanted = wanted ? usual.count : 0;
        fill(size, shelf);
    }
}

TextureStock::~TextureStock() {
    worker_.stop();
    for (auto& [size, shelf] : shelves_) {
        for (auto& [used, texture] : shelf.spare) SDL_ReleaseGPUTexture(device_, texture);
    }
}

SDL_GPUTexture* TextureStock::make(const Size& size) const {
    if (size.packed) {
        return create_texture(device_, SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, size.width,
                              size.height, size.levels);
    }
    if (size.only_alpha) {
        return create_texture(device_, SDL_GPU_TEXTUREFORMAT_A8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, size.width, size.height,
                              size.levels);
    }
    constexpr SDL_GPUTextureUsageFlags kUsage =
        SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;  // for making the smaller copies
    return create_texture(device_, kColourFormat, kUsage, size.width, size.height, size.levels);
}

// Only with the lock.
void TextureStock::fill(const Size& size, Shelf& shelf) {
    for (; shelf.spare.size() + shelf.coming < shelf.wanted; ++shelf.coming) {
        worker_.add([this, size, &shelf] {
            SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
            SDL_GPUTexture* const texture = make(size);
            const std::scoped_lock lock(mutex_);
            shelf.spare.emplace(0, texture);
            --shelf.coming;
        });
    }
}

SDL_GPUTexture* TextureStock::take(const Size& size) {
    {
        const std::scoped_lock lock(mutex_);
        Shelf& shelf = shelves_[size];
        const auto first = shelf.spare.begin();
        if (first != shelf.spare.end() && first->first + kInUse <= frame_) {
            SDL_GPUTexture* const texture = first->second;
            shelf.spare.erase(first);
            fill(size, shelf);
            return texture;
        }
    }
    const SlowNote note("making a texture");
    return make(size);
}

void TextureStock::give_back(const Size& size, SDL_GPUTexture* texture) {
    const std::scoped_lock lock(mutex_);
    shelves_[size].spare.emplace(frame_, texture);
}

void TextureStock::tidy() {
    const std::scoped_lock lock(mutex_);
    ++frame_;
    for (auto& [size, shelf] : shelves_) {
        while (shelf.spare.size() > shelf.wanted && shelf.spare.begin()->first + kKept < frame_) {
            SDL_ReleaseGPUTexture(device_, shelf.spare.begin()->second);
            shelf.spare.erase(shelf.spare.begin());
        }
    }
}

}  // namespace purple
