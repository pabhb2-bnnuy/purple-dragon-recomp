#pragma once

#include <SDL3/SDL_gpu.h>

#include <compare>
#include <cstdint>
#include <map>
#include <mutex>

#include "core/worker.h"

namespace purple {

// Empty textures for the game's ones. Making one takes the graphics card's driver half a millisecond,
// and the first picture of a level needs up to fifty, so there are always some ready, which another
// thread makes. Those that the game leaves are used again too.
class TextureStock {
public:
    struct Size {
        Uint32 width, height;
        Uint32 levels;  // it and its smaller copies
        bool packed = false;  // in BC7, and they come made
        bool only_alpha = false;  // one number for each pixel
        auto operator<=>(const Size&) const = default;
    };

    explicit TextureStock(SDL_GPUDevice* device);
    ~TextureStock();
    TextureStock(const TextureStock&) = delete;
    TextureStock& operator=(const TextureStock&) = delete;

    SDL_GPUTexture* take(const Size& size);
    // Nothing that is prepared after this can use it.
    void give_back(const Size& size, SDL_GPUTexture* texture);
    // Whether there are large ones ready too, for the HD textures.
    void keep_large(bool wanted);
    // Call it after each frame.
    void tidy();

private:
    struct Shelf {
        std::multimap<std::uint64_t, SDL_GPUTexture*> spare;  // by the frame when they came
        std::size_t wanted = 0, coming = 0;
    };
    [[nodiscard]] SDL_GPUTexture* make(const Size& size) const;
    void fill(const Size& size, Shelf& shelf);
    void keep(std::uint32_t times, bool packed, bool wanted);

    SDL_GPUDevice* device_;
    std::uint64_t frame_ = 2;
    std::mutex mutex_;  // for the shelves, which stay in place
    std::map<Size, Shelf> shelves_;
    Worker worker_;  // the last one, so that it ends before the rest goes away
};

}  // namespace purple
