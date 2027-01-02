#include "graphics/gx_renderer.h"

#include <memory>
#include <deque>
#include <array>
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <tuple>

#include "core/drawing_marks.h"
#include "core/hash_bytes.h"
#include "core/slow_notes.h"
#include "graphics/gpu_tools.h"
#include "graphics/gx_effects.h"
#include "graphics/gx_frame.h"
#include "graphics/gx_pipelines.h"
#include "graphics/gx_scene.h"
#include "graphics/gx_sender.h"
#include "graphics/texture_stock.h"
#include "textures/bc7.h"
#include "textures/enlarge.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers

#include "shaders/copy_fill_main.h"
#include "shaders/copy_vertex_main.h"

namespace purple {
namespace {

constexpr std::uint32_t kLargestSide = 8192;

inline std::uint32_t bits(std::uint32_t value, unsigned at, unsigned count) {
    return value >> at & ((1u << count) - 1);
}
float to_float(std::uint32_t value) { return std::bit_cast<float>(value); }

Float4 unpack_colour(std::uint32_t c) {
    return {static_cast<float>(c >> 24) / 255, static_cast<float>(c >> 16 & 255) / 255,
            static_cast<float>(c >> 8 & 255) / 255, static_cast<float>(c & 255) / 255};
}

// The alpha that the colour stages give, if it is the same everywhere: the shader's sums, done with
// what is known beforehand. -1 if it is not known. `textures` has a bit for each opaque one.
int known_alpha(const Pixels& p, int vertex_alpha, std::uint32_t textures) {
    std::array<int, 4> registers;
    for (std::size_t i = 0; i < 4; ++i) registers[i] = static_cast<int>(p.registers[i][3]);
    const auto swaps_alpha = [&](std::uint32_t order) { return (p.swaps[order] >> 6 & 3) != 3; };
    int result = -1;
    for (std::uint32_t i = 0; i < p.stage_count; ++i) {
        const Stage& stage = p.stages[i];
        const std::uint32_t s = stage.alpha;
        const auto input = [&](std::uint32_t choice) {
            if (choice < 4) return registers[choice];
            if (choice == 4) {
                const bool opaque = !(stage.order & 64) || (textures >> (stage.order & 7) & 1);
                return opaque && !swaps_alpha(s >> 2 & 3) ? 255 : -1;
            }
            if (choice == 5) return bits(stage.order, 7, 3) == 0 && !swaps_alpha(s & 3) ? vertex_alpha : -1;
            if (choice == 6) {
                const std::uint32_t c = bits(stage.constants, 5, 5);
                if (c < 8) return (255 * (8 - static_cast<int>(c)) + 4) / 8;
                return c < 16 ? 0 : static_cast<int>(p.constants[c & 3][(c >> 2) - 4]);
            }
            return 0;
        };
        const std::uint32_t scale = bits(s, 20, 2), bias = bits(s, 16, 2);
        const int a = input(bits(s, 13, 3)), b = input(bits(s, 10, 3));
        const int c = input(bits(s, 7, 3)), d = input(bits(s, 4, 3));
        result = -1;
        if (bias != 3 && a >= 0 && b >= 0 && c >= 0 && d >= 0) {
            const int offset = bias == 1 ? 128 : bias == 2 ? -128 : 0;
            const int shift = scale == 3 ? 0 : static_cast<int>(scale);
            const bool subtract = bits(s, 18, 1) != 0;
            int between = ((a & 255) << 8) + ((b & 255) - (a & 255)) * ((c & 255) + ((c & 255) >> 7));
            between = ((between << shift) + (subtract ? 127 : 128)) >> 8;
            result = ((d + offset) << shift) + (subtract ? -between : between);
            if (scale == 3) result >>= 1;
            result = bits(s, 19, 1) ? std::clamp(result, 0, 255) : -1;
        }
        registers[bits(s, 22, 2)] = result;
    }
    return result;
}

// What of a shape has to fade so that it disappears little by little, for each way to mix it with what is
// behind: a bit for its alpha and one for its colour. None if it cannot be done.
std::uint8_t what_fades(std::uint32_t blend) {
    constexpr std::uint8_t kAlpha = 1, kColour = 2;
    if (blend & 0x800) return kColour;  // subtracts it
    if (!(blend & 1)) return 0;
    const std::uint32_t source = bits(blend, 8, 3), under = bits(blend, 5, 3);
    if (source == 4) return under == 1 || under == 5 ? kAlpha : 0;
    if (source == 1 && under == 5) return kAlpha | kColour;
    return source != 0 && source != 2 && source != 5 && (under == 1 || under == 3) ? kColour : 0;
}

}  // namespace

struct GxRenderer::Impl {
    Impl(GxShapes& all_shapes, GxCommands::Memory game_memory) : shapes(all_shapes), memory(std::move(game_memory)) {}

    GxShapes& shapes;  // of the frame being prepared
    GxFrame frame;     // and the rest of it
    std::unique_ptr<GxSender> sender;
    SDL_Window* window = nullptr;
    GxCommands::Memory memory;
    SDL_GPUDevice* device = nullptr;
    bool window_claimed = false;

    std::unique_ptr<GxPipelines> pipelines;
    GxScene scene;
    SDL_GPUPresentMode present_mode = SDL_GPU_PRESENTMODE_VSYNC;
    SDL_GPUShader *copy_vertex = nullptr, *copy_fill = nullptr;
    std::map<std::uint32_t, SDL_GPUGraphicsPipeline*> fills;  // by which parts they write, and samples
    std::map<std::uint32_t, SDL_GPUSampler*> samplers;
    SDL_GPUSampler* plain_sampler = nullptr;

    SDL_GPUTexture* white = nullptr;
    SDL_GPUTexture* shown = nullptr;  // the last finished picture
    Uint32 shown_width = 0, shown_height = 0;

    struct CachedTexture {
        SDL_GPUTexture* texture = nullptr;
        std::uint64_t hash = 0;
        std::uint64_t checked = 0;  // when we last looked whether the memory changed
        std::uint64_t used = 0;
        TextureStock::Size size{};
        bool opaque = false;
        bool from_pack = false;  // even if the pack turned out to be damaged there
        std::shared_ptr<const LargeTexture> replaced;
        std::shared_ptr<const VideoPicture> video;
    };
    const TexturePack* pack = nullptr;
    std::map<TextureName, std::shared_ptr<const LargeTexture>> replacements;
    std::mutex video_mutex;
    struct VideoTextures {
        std::array<TextureName, 3> names;
        std::shared_ptr<const VideoPicture> picture;
    };
    std::deque<VideoTextures> video;  // the last ones first
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, CachedTexture> textures;
    std::unique_ptr<TextureStock> stock;
    struct CopiedTexture {
        SDL_GPUTexture* texture = nullptr;
        Uint32 width = 0, height = 0;
        std::uint64_t hash = 0;  // of the memory it would be in
        std::size_t size = 0;
        std::uint64_t checked = 0;
        std::uint32_t columns = 0, rows = 0;  // what the game believes its size is
        bool only_alpha = false;  // the game wants no more, but the rest is there too
        // The place in the frame where it was last copied, if nothing has used it since.
        std::uint64_t copied_in = 0;
        std::size_t item = 0;
        bool used = true;
        // Together with the copies that come after it in memory, for when the game reads them as one.
        SDL_GPUTexture* whole = nullptr;
        Uint32 whole_width = 0, whole_height = 0;
    };
    std::map<std::uint32_t, CopiedTexture> copies;  // by address
    std::uint64_t moment = 1;  // grows when the game says that textures may have changed

    // Textures to copy to, by size. The game copies parts of different sizes to the same place many
    // times in a frame, and making a texture is slow.
    struct Target {
        SDL_GPUTexture* texture;
        std::uint64_t used;
    };
    std::multimap<std::pair<Uint32, Uint32>, Target> spare_targets, used_targets;
    // What the last shape needed, to use it again while the game changes nothing.
    struct Given {
        std::uint32_t version = 0;
        Block block;
    };
    Given positions, normals, finals, transform_given, grass;
    Transform transform{};
    std::uint32_t transform_version = 0;
    struct {
        std::uint32_t pixels_version = 0, transform_version = 0;
        GxShape shape = GxShape::Triangles;
        GxVertices vertices = GxVertices::Plain;
        bool opaque_colours = false;
        bool all_joinable = false;  // see add_draw
        bool all_special = false;   // see GxPipelines::Found
        Item::Kind kind = Item::Draw;  // or what we do instead
        std::vector<CopiedTexture*> copies;  // that it reads
        std::vector<Item> items;  // with everything but the shape itself; empty if it is not seen
        bool round = false;
    } prepared;
    // For the enhancements.
    GxEffects::About about;  // the last solid things of the scene
    Float4 fog_colour{};
    Item ground;  // what has touched it in this picture
    std::uint32_t scene_mark = 0, level_mark = 0, over_mark = 0;  // the last ones
    bool gives_shade = true;  // whether what comes next does, as the ground and the trees, and not Spyro
    bool polished = false;  // whether something in the picture reflects
    bool hot = false;       // or is hot
    bool measured = false;  // whether the particles know how far everything is
    bool joinable = false;  // whether more shapes can be added to the last items
    float picture_end = kPictureHeight;  // the row where the picture ended the last time it was shown

    // The alpha that the picture has, from 0 to 255, wherever something was drawn since its depth was
    // cleared, which is wherever the depth is no longer the farthest. It is one and the same for nearly
    // everything. If a shape would have to be drawn again only to write it, it is owed, and a single
    // rectangle writes it for all of them before anything looks at it.
    static constexpr float kNothingDrawn = -1, kDifferent = -2;
    float drawn_alpha = kDifferent;
    bool owes_alpha = false;
    std::atomic<std::uint64_t> frames = 0;
    Stats current, last;
    mutable std::mutex last_mutex;  // the game looks at the last one while we draw

    ~Impl() {
        if (!device) return;
        try {
            if (sender) sender->finish();
        } catch (const std::exception&) {
            // Someone has already been told.
        }
        SDL_WaitForGPUIdle(device);
        if (window_claimed) SDL_ReleaseWindowFromGPUDevice(device, window);
        sender.reset();
        pipelines.reset();
        stock.reset();
        SDL_WaitForGPUIdle(device);
        for (auto& [key, cached] : textures) SDL_ReleaseGPUTexture(device, cached.texture);
        for (auto& [address, copied] : copies) {
            SDL_ReleaseGPUTexture(device, copied.texture);
            SDL_ReleaseGPUTexture(device, copied.whole);
        }
        for (SDL_GPUTexture* t : frame.discarded) SDL_ReleaseGPUTexture(device, t);
        for (auto* targets : {&spare_targets, &used_targets}) {
            for (auto& [size, target] : *targets) SDL_ReleaseGPUTexture(device, target.texture);
        }
        for (SDL_GPUTexture* t : textures_of(frame.canvas)) SDL_ReleaseGPUTexture(device, t);
        for (SDL_GPUTexture* t : {white, shown}) SDL_ReleaseGPUTexture(device, t);
        for (auto& [key, p] : fills) SDL_ReleaseGPUGraphicsPipeline(device, p);
        for (auto& [key, s] : samplers) SDL_ReleaseGPUSampler(device, s);
        SDL_ReleaseGPUSampler(device, plain_sampler);
        for (SDL_GPUShader* s : {copy_vertex, copy_fill}) {
            SDL_ReleaseGPUShader(device, s);
        }
        SDL_DestroyGPUDevice(device);
    }

    static std::array<SDL_GPUTexture*, 8> textures_of(const Canvas& canvas) {
        return {canvas.picture.colour, canvas.picture.depth, canvas.flat, canvas.below.colour, canvas.below.depth,
                canvas.finished.colour, canvas.finished.depth, canvas.motion};
    }

    // What the player wants to see. In the first picture after choosing it, the canvas is still the one before.
    [[nodiscard]] bool has_soft_particles() const {
        return frame.canvas.reads_depth && sender->view().soft_particles;
    }
    [[nodiscard]] bool has_shadows() const {
        return frame.canvas.reads_depth && (sender->view().contact_shadows || sender->view().deep_light);
    }
    [[nodiscard]] bool has_soft_shadows() const { return frame.canvas.reads_depth && sender->view().soft_shadows; }

    [[nodiscard]] bool has_reflections() const { return frame.canvas.reads_depth && sender->view().reflections; }
    [[nodiscard]] bool has_hot_air() const { return frame.canvas.reads_depth && sender->view().hot_air; }
    [[nodiscard]] bool has_bounced_light() const {
        return frame.canvas.reads_depth && (sender->view().bounced_light || sender->view().deep_light);
    }
    [[nodiscard]] bool has_sun_shadows() const { return frame.canvas.reads_depth && sender->view().sun_shadows; }
    [[nodiscard]] bool has_living_ground() const { return frame.canvas.reads_depth && sender->view().living_ground; }
    [[nodiscard]] bool has_live_air() const { return frame.canvas.reads_depth && sender->view().live_air; }
    [[nodiscard]] bool has_sun_rays() const { return frame.canvas.reads_depth && sender->view().sun_rays; }

    // The canvas for these rows of picture: the same one, or another if something has changed.
    // With FSR there is also a scale for the finished picture.
    Canvas canvas_for(Scale scale, Scale below_scale, std::uint32_t samples, float rows, const Scale* finished_scale) {
        const Canvas& old = frame.canvas;
        Canvas canvas;
        canvas.rows = rows;
        for (const auto format : {kColourFormat, kDepthFormat}) {  // not every card has 8 of them
            while (samples > 1 && !SDL_GPUTextureSupportsSampleCount(device, format, sample_count(samples))) samples /= 2;
        }
        canvas.samples = samples;
        const GxView& view = sender->view();
        canvas.reads_depth = finished_scale || view.soft_particles || view.contact_shadows || view.soft_shadows ||
                             view.sun_rays || view.bounced_light || view.reflections || view.film_focus ||
                             view.hot_air || view.sun_shadows || view.live_air || view.living_ground ||
                             view.deep_light;
        canvas.enlarged = finished_scale ? 1 : sender->view().enlarged;
        const auto sized = [](Scale size, float all_rows) {
            return Surface{nullptr, nullptr, size, static_cast<Uint32>(std::lround(kCanvasWidth * size.x)),
                           static_cast<Uint32>(std::lround(all_rows * size.y))};
        };
        canvas.picture = sized(scale, rows);
        canvas.below = sized(below_scale, kCanvasHeight);
        if (finished_scale) canvas.finished = sized(*finished_scale, rows);
        const auto same = [](const Surface& a, const Surface& b) { return a.width == b.width && a.height == b.height; };
        if (old.flat && samples == old.samples && canvas.reads_depth == old.reads_depth &&
            canvas.enlarged == old.enlarged && same(canvas.picture, old.picture) && same(canvas.below, old.below) &&
            same(canvas.finished, old.finished)) {
            return old;
        }
        for (SDL_GPUTexture* texture : textures_of(old)) frame.discarded.push_back(texture);
        const auto create = [&](Surface& surface, std::uint32_t count) {
            const SDL_GPUTextureUsageFlags readable = count > 1 ? 0 : SDL_GPU_TEXTUREUSAGE_SAMPLER;
            surface.colour = create_texture(device, kColourFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | readable,
                                            surface.width, surface.height, 1, count);
            // FSR and the effects read that of the scene.
            const SDL_GPUTextureUsageFlags read_later = canvas.reads_depth ? SDL_GPU_TEXTUREUSAGE_SAMPLER : 0;
            surface.depth = create_texture(device, kDepthFormat, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | read_later,
                                           surface.width, surface.height, 1, count);
        };
        create(canvas.picture, samples);
        create(canvas.below, 1);
        if (finished_scale) {
            constexpr SDL_GPUTextureUsageFlags kColour = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            canvas.finished.colour = create_texture(device, kColourFormat,
                                                    kColour | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE,
                                                    canvas.finished.width, canvas.finished.height);
            canvas.finished.depth = create_texture(device, kDepthFormat, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,
                                                   canvas.finished.width, canvas.finished.height);
            canvas.motion = create_texture(device, kMotionFormat, kColour, canvas.picture.width, canvas.picture.height);
            scene.forget();
        }
        canvas.flat = create_texture(device, kColourFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                     canvas.picture.width, canvas.picture.height);
        return canvas;
    }

    // On which surfaces of the canvas something in this part of it goes.
    [[nodiscard]] bool is_on(bool below, const std::array<float, 4>& area) const {
        return below ? area[1] + area[3] > picture_end : area[1] < picture_end;
    }

    // ---- Turning the game's settings into ours ----

    SDL_GPUSampler* sampler_for(std::uint32_t mode, bool large) {
        // How to repeat, how to blur when bigger, and how when smaller.
        constexpr std::uint32_t kLarge = 0x100;
        const std::uint32_t key = (mode & 0xFF) | (large ? kLarge : 0);
        SDL_GPUSampler*& sampler = samplers[key];
        if (sampler) return sampler;
        const auto address = [](std::uint32_t n) {
            return n == 1   ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT
                   : n == 2 ? SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT
                            : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        };
        const std::uint32_t mip = bits(key, 5, 2);
        SDL_GPUSamplerCreateInfo info{};
        info.address_mode_u = address(bits(key, 0, 2));
        info.address_mode_v = address(bits(key, 2, 2));
        info.mag_filter = bits(key, 4, 1) ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
        info.min_filter = bits(key, 7, 1) ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
        info.mipmap_mode = mip ? SDL_GPU_SAMPLERMIPMAPMODE_LINEAR : SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        info.max_lod = mip ? 1000.0f : 0.0f;
        if (mip && bits(key, 7, 1) && bits(key, 4, 1)) {  // sharper than the console at an angle
            info.enable_anisotropy = true;
            info.max_anisotropy = 16;
        }
        if (large && !mip) {
            // Most are now larger than what they cover, letters too, so they need their smaller copies.
            info.mag_filter = info.min_filter = SDL_GPU_FILTER_LINEAR;
            info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            info.mip_lod_bias = -0.5f;
            info.max_lod = 1000;
        }
        sampler = check(SDL_CreateGPUSampler(device, &info), "Could not set up textures");
        return sampler;
    }

    struct Bound {
        SDL_GPUTexture* texture;
        std::uint32_t width, height;
        bool opaque = false;
        bool large = false;               // it is more times larger than that size says
        bool only_alpha = false;          // it has nothing else, and the game wants the same everywhere
        CopiedTexture* copied = nullptr;  // if it is a copy
    };

    // A texture to copy to, of a size.
    SDL_GPUTexture* take_target(Uint32 w, Uint32 h) {
        if (const auto spare = spare_targets.find({w, h}); spare != spare_targets.end()) {
            SDL_GPUTexture* texture = spare->second.texture;
            spare_targets.erase(spare);
            return texture;
        }
        return create_texture(device, kColourFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                              w, h);
    }

    void forget_whole(CopiedTexture& copied) {
        if (!copied.whole) return;
        used_targets.insert({{copied.whole_width, copied.whole_height}, {copied.whole, frames}});
        copied.whole = nullptr;
    }

    // The game makes some pictures out of several copies, one right after the other in memory, and
    // then reads all as a single one. Returns nothing if that is not the case.
    SDL_GPUTexture* join_copies(std::uint32_t address, PixelFormat format, std::uint32_t w, std::uint32_t h) {
        CopiedTexture& first = copies[address];
        if (first.columns != w || first.rows >= h) return nullptr;
        if (first.whole) return first.whole;
        std::vector<const CopiedTexture*> parts;
        std::uint32_t rows = 0;
        while (rows < h) {
            const auto next = copies.find(address + static_cast<std::uint32_t>(pixels_size(format, w, rows)));
            if (next == copies.end() || next->second.columns != w || next->second.rows == 0) return nullptr;
            next->second.used = true;
            parts.push_back(&next->second);
            rows += next->second.rows;
        }
        const float row = static_cast<float>(first.height) / static_cast<float>(first.rows);
        first.whole_width = first.width;
        first.whole_height = static_cast<Uint32>(std::lround(row * static_cast<float>(h)));
        first.whole = take_target(first.whole_width, first.whole_height);
        Item item;
        item.kind = Item::Join;
        item.target = first.whole;
        rows = 0;
        for (const CopiedTexture* part : parts) {
            const float top = std::round(row * static_cast<float>(rows));
            rows += part->rows;
            const float bottom = std::round(row * static_cast<float>(rows));
            item.parts.push_back({part->texture, {0, top, static_cast<float>(first.width), bottom - top, 0, 1}});
        }
        frame.items.push_back(std::move(item));
        return first.whole;
    }

    struct VideoPart {
        std::shared_ptr<const VideoPicture> picture;
        int part = 0;
    };
    VideoPart find_video(const TextureName& name) {
        const std::scoped_lock lock(video_mutex);
        for (const VideoTextures& one : video) {
            const auto found = std::ranges::find(one.names, name);
            if (found != one.names.end()) return {one.picture, static_cast<int>(found - one.names.begin())};
        }
        return {};
    }

    Bound texture_for(const GxState& state, std::uint32_t map) {
        const std::uint32_t reg = map < 4 ? map : 0x20 + map - 4;
        const std::uint32_t size = state.bp[0x88 + reg], mode = state.bp[0x80 + reg];
        const std::uint32_t w = bits(size, 0, 10) + 1, h = bits(size, 10, 10) + 1;
        const auto format = static_cast<PixelFormat>(bits(size, 20, 4));
        const std::uint32_t address = (state.bp[0x94 + reg] << 5) & 0x3FFFFFFF;
        const auto from = memory(address);

        if (const auto it = copies.find(address); it != copies.end()) {
            CopiedTexture& copied = it->second;
            if (copied.checked != moment) {
                // If the game has written something else there since, the copy is gone.
                copied.checked = moment;
                if (hash_bytes(from.first(std::min(copied.size, from.size()))) != copied.hash) {
                    forget_whole(copied);
                    used_targets.insert({{copied.width, copied.height}, {copied.texture, frames}});
                    copies.erase(it);
                }
            }
        }
        if (const auto it = copies.find(address); it != copies.end()) {
            SDL_GPUTexture* whole = join_copies(address, format, w, h);
            return {whole ? whole : it->second.texture, w, h, false, false, false, &it->second};
        }

        std::size_t bytes = 0;
        try {
            bytes = pixels_size(format, w, h);
        } catch (const std::exception&) {
            return {white, w, h};
        }
        if (bytes > from.size()) return {white, w, h};
        const bool mipmaps = bits(mode, 5, 2) != 0;
        CachedTexture& cached = textures[{address, size, mipmaps}];
        cached.used = frames;
        const auto bound = [&] {
            return Bound{cached.texture, w, h, cached.opaque, cached.size.packed, cached.size.only_alpha};
        };
        if (cached.checked == moment) return bound();
        cached.checked = moment;
        const std::uint64_t hash = hash_bytes(from.first(bytes));
        const TextureName name{hash, w, h};
        const auto replacement = replacements.find(name);
        const std::shared_ptr<const LargeTexture> replaced =
            replacement == replacements.end() ? nullptr : replacement->second;
        const bool from_pack = !replaced && pack && sender->view().hd_textures && pack->has(name);
        const auto [video_picture, part] = format == PixelFormat::I8 ? find_video(name) : VideoPart{};
        if (cached.texture && hash == cached.hash && from_pack == cached.from_pack && replaced == cached.replaced &&
            video_picture == cached.video) {
            return bound();
        }

        const SlowNote note("reading a texture");
        cached.hash = hash;
        cached.from_pack = from_pack;
        cached.replaced = replaced;
        cached.video = video_picture;
        Uint32 levels = 1;
        while (mipmaps && std::max(w, h) >> levels) ++levels;
        if (cached.texture) stock->give_back(cached.size, cached.texture);
        std::optional<LargeTexture> large;
        if (from_pack) large = pack->read(name);
        if (replaced) large = *replaced;
        cached.size = {w, h, levels};
        if (large) cached.size = {large->width, large->height, bc7_levels(large->width, large->height), true};
        if (video_picture) {
            const std::uint32_t times = part == 0 ? 1 : 2;
            cached.size = {video_picture->width / times, video_picture->height / times, 1, false, true};
        }
        cached.texture = stock->take(cached.size);
        Image image = decode_pixels(format, w, h, from);
        std::uint8_t alphas = 255;
        for (std::size_t i = 3; i < image.rgba.size(); i += 4) alphas &= image.rgba[i];
        cached.opaque = alphas == 255;
        const bool needs_mipmaps = !large && !video_picture && levels > 1;
        frame.uploads.push_back({cached.texture, std::move(image), needs_mipmaps, std::move(large), video_picture, part});
        ++current.textures;
        return bound();
    }

    // Adds numbers for the shaders if they are not there yet, or not so many of them. `write` gets
    // the place. Returns whether they were there.
    template <typename Write>
    bool give(Given& given, std::uint32_t version, std::size_t size, const Write& write) {
        if (given.version == version && given.block.size >= size) return true;
        given = {version, {static_cast<std::uint32_t>(frame.numbers.size()), static_cast<std::uint32_t>(size)}};
        write(frame.numbers.add(size));
        return false;
    }

    bool give_matrices(const GxState& state, const GxRows& rows) {
        const bool same = give(positions, state.matrices_version, rows.positions * 4, [&](std::uint32_t* to) {
            constexpr std::size_t kMoved = GxRows::kMoved * 4;
            std::copy_n(state.xf.begin() + 256 - kMoved, kMoved, to);
            std::copy_n(state.xf.begin(), rows.positions * 4 - kMoved, to + kMoved);
        });
        const bool same_normals = give(normals, state.normals_version, rows.normals * 4, [&](std::uint32_t* to) {
            for (std::size_t row = 0; row < rows.normals; ++row) {
                std::copy_n(state.xf.begin() + 0x400 + row * 3, 3, to + row * 4);
                to[row * 4 + 3] = 0;
            }
        });
        const bool same_finals = give(finals, state.finals_version, 256, [&](std::uint32_t* to) {
            std::copy_n(state.xf.begin() + 0x500, 256, to);
        });
        return same && same_normals && same_finals;
    }

    // How many lights the colours use, or rather the last one of them.
    static std::size_t light_count(const Transform& t) {
        std::uint32_t used = 0;
        for (std::uint32_t i = 0; i < 4; ++i) {
            const std::uint32_t settings = t.channels[i];
            if (i % 2 >= t.colour_count || !(settings & 2)) continue;
            used |= (settings >> 2 & 15) | (settings >> 11 & 15) << 4;
        }
        return static_cast<std::size_t>(std::bit_width(used));
    }

    // Games give each texture coordinate a second matrix, even if it is one that changes nothing.
    static bool uses_finals(const GxState& state, const Transform& t) {
        if (!(state.xf[0x1012] & 1)) return false;
        for (std::size_t i = 0; i < t.texgen_count; ++i) {
            const std::uint32_t second = t.texgen[i][1];
            if (second & 256) return true;
            for (std::size_t n = 0; n < 12; ++n) {
                const float number = state.xf_float(0x500 + ((second & 63) * 4 + n) % 256);
                if (number != (n % 5 == 0 ? 1.0f : 0.0f)) return true;
            }
        }
        return false;
    }

    static Transform read_transform(const GxState& state, bool all_lights) {
        Transform t{};
        for (std::size_t i = 0; i < 4; ++i) t.channels[i] = state.xf[0x100E + i];
        for (std::size_t i = 0; i < 8; ++i) t.texgen[i] = {state.xf[0x1040 + i], state.xf[0x1050 + i], 0, 0};
        t.colour_count = state.xf[0x1009] & 3;
        t.texgen_count = std::min(state.xf[0x103F] & 15, 8u);
        t.use_finals = uses_finals(state, t);
        const std::size_t lights = all_lights ? t.lights.size() : light_count(t);
        for (std::size_t i = 0; i < lights; ++i) {
            const std::size_t at = 0x600 + i * 16;
            const auto three = [&](std::size_t from) {
                return Float4{state.xf_float(from), state.xf_float(from + 1), state.xf_float(from + 2), 0};
            };
            t.lights[i] = {unpack_colour(state.xf[at + 3]), three(at + 4), three(at + 7),
                           three(at + 10), three(at + 13)};
        }
        std::array<float, 6> p{};
        for (std::size_t i = 0; i < 6; ++i) p[i] = state.xf_float(0x1020 + i);
        Float4 z{0, 0, p[4], p[5]}, w{};
        if (state.xf[0x1026] == 0) {  // perspective
            t.projection[0] = {p[0], 0, p[1], 0};
            t.projection[1] = {0, p[2], p[3], 0};
            w = {0, 0, -1, 0};
        } else {
            t.projection[0] = {p[0], 0, 0, p[1]};
            t.projection[1] = {0, p[2], 0, p[3]};
            w = {0, 0, 0, 1};
        }
        // The console's depth goes from -1 to 0 before the viewport; ours from 0 to 1 after it.
        const float range = state.xf_float(0x101C) / 16777216, end = state.xf_float(0x101F) / 16777216;
        for (std::size_t i = 0; i < 4; ++i) z[i] = z[i] * range + w[i] * end;
        t.projection[2] = z;
        t.projection[3] = w;
        for (std::size_t i = 0; i < 2; ++i) {
            t.ambient[i] = unpack_colour(state.xf[0x100A + i]);
            t.material[i] = unpack_colour(state.xf[0x100C + i]);
        }
        return t;
    }

    // Decimal numbers in the chip's own short format.
    static float short_float(std::uint32_t v, bool has_sign_at_19) {
        const std::uint32_t mantissa = bits(v, 0, 11), exponent = bits(v, 11, 8);
        const std::uint32_t sign = has_sign_at_19 ? bits(v, 19, 1) : 0;
        return to_float(sign << 31 | exponent << 23 | mantissa << 12);
    }

    Pixels read_pixels(const GxState& state) {
        const auto to_whole = [](std::int32_t number) { return static_cast<float>(number); };
        Pixels p{};
        p.stage_count = bits(state.bp[0], 10, 4) + 1;
        for (std::uint32_t i = 0; i < p.stage_count; ++i) {
            const std::uint32_t order = state.bp[0x28 + i / 2] >> (i % 2 ? 12 : 0) & 0x3FF;
            const std::uint32_t constants = state.bp[0xF6 + i / 2] >> (i % 2 ? 14 : 4) & 0x3FF;
            p.stages[i] = {state.bp[0xC0 + i * 2], state.bp[0xC1 + i * 2], order, constants};
        }
        for (std::size_t i = 0; i < 4; ++i) {
            std::ranges::transform(state.tev_colour[i], p.registers[i].begin(), to_whole);
            std::ranges::transform(state.tev_constant[i], p.constants[i].begin(), to_whole);
            p.swaps[i] = bits(state.bp[0xF6 + i * 2], 0, 4) | bits(state.bp[0xF7 + i * 2], 0, 4) << 4;
        }
        p.alpha_test = state.bp[0xF3];
        const std::uint32_t fog = state.bp[0xF1];
        p.fog_settings = fog;
        const float shift = std::exp2(static_cast<float>(bits(state.bp[0xF0], 0, 5)));
        const bool flat = bits(fog, 20, 1) != 0;
        p.fog_a = short_float(state.bp[0xEE], true) * (flat ? 1 : shift);
        p.fog_b = static_cast<float>(state.bp[0xEF]) * shift / 16777216;
        p.fog_c = short_float(fog, true);
        p.fog_colour = unpack_colour(state.bp[0xF2] << 8);
        const bool has_alpha = bits(state.bp[0x43], 0, 3) == 1;
        const std::uint32_t fixed = state.bp[0x42];
        p.fixed_alpha = has_alpha && bits(fixed, 8, 1) ? static_cast<float>(bits(fixed, 0, 8)) : -1;
        return p;
    }

    // The alpha of the vertices once lit, or -1.
    static int lit_alpha(const Transform& t, bool opaque_colours) {
        const std::uint32_t settings = t.channels[2];
        const int vertex = opaque_colours ? 255 : -1;
        if (t.colour_count == 0) return vertex;
        const float surface = settings & 1 ? static_cast<float>(vertex) : t.material[0][3] * 255;
        if (!(settings & 2)) return static_cast<int>(std::lround(surface));
        if ((settings >> 2 & 15) || (settings >> 11 & 15)) return -1;  // depends on the lights
        const float light = settings & 64 ? static_cast<float>(vertex) / 255 : t.ambient[0][3];
        return surface < 0 || light < 0 ? -1 : static_cast<int>(std::lround(surface * light));
    }

    // Whether the alpha test cuts shapes, and does not only leave out what cannot be seen anyway.
    static bool cuts(std::uint32_t alpha_test) {
        const auto matters = [](std::uint32_t test, std::uint32_t reference) {
            return test != 7 && !(test == 4 && reference < 8);
        };
        return matters(bits(alpha_test, 16, 3), bits(alpha_test, 0, 8)) ||
               matters(bits(alpha_test, 19, 3), bits(alpha_test, 8, 8));
    }

    // What the effects need to know about the scene, from something solid in it.
    void look_at_scene(const Item& item, const Pixels& p) {
        const Scale scale = frame.canvas.picture.scale;
        const auto times = static_cast<float>(frame.canvas.enlarged);
        const auto& lens = transform.projection;
        const SDL_GPUViewport& seen = item.viewport;
        about.slope = lens[2][2];
        about.offset = lens[2][3];
        about.times = frame.canvas.enlarged;
        about.reach = lens[0][0] * seen.w / 2 * scale.x / times;
        about.rays = {2 * times / scale.x / seen.w / lens[0][0], -2 * times / scale.y / seen.h / lens[1][1],
                      (lens[0][2] - 1 - 2 * seen.x / seen.w) / lens[0][0],
                      (lens[1][2] + 1 + 2 * seen.y / seen.h) / lens[1][1]};
        if (const std::uint32_t fog = bits(p.fog_settings, 21, 3)) {  // some things have none
            about.fog = fog;
            fog_colour = p.fog_colour;
            about.fog_a = p.fog_a;
            about.fog_b = p.fog_b;
            about.fog_c = p.fog_c;
        }
    }

    // Returns whether it can be seen from here.
    bool look_at_sun(const GxState& state) {
        std::array<float, 3> light{};
        for (std::size_t i = 0; i < 3; ++i) {
            const std::uint32_t mark = state.bp[kSunMark + i];
            about.sun[i] = static_cast<float>(static_cast<std::int16_t>(mark)) / 32767;
            light[i] = static_cast<float>(bits(mark, 16, 8)) / 255;
        }
        about.sunlight = {light[0], light[1], light[2], static_cast<float>(bits(state.bp[kTimeMark], 0, 24)) / 100};
        return light != std::array<float, 3>{} && about.sun[2] > 0;
    }

    // Whether we do it in another way.
    [[nodiscard]] Item::Kind kind_of(const GxState& state, const Item& item, const PipelineKey& key) const {
        constexpr std::uint32_t kAdds = 0x129, kDarkens = 0x0E9;  // by the alpha of what is there
        const std::uint32_t mix = key.blend & 0xFE9;
        if (item.from_camera || !is_on(false, item.area)) return Item::Draw;
        if (state.bp[kCastMark] && mix == kDarkens && has_soft_shadows() && about.slope != 0) return Item::Soften;
        const bool twice = bits(state.bp[0xC0], 20, 2) == 1;
        const bool is_glow = state.bp[kGlowMark] && mix == kAdds && twice && !prepared.copies.empty();
        return is_glow && sender->view().smooth_glow ? Item::Glow : Item::Draw;
    }

    void add_effect(Item::Kind kind, Item item = {}) {
        item.kind = kind;
        item.pixels = {static_cast<std::uint32_t>(frame.numbers.size()), sizeof about / 4};
        std::memcpy(frame.numbers.add(item.pixels.size), &about, sizeof about);
        frame.items.push_back(item);
        joinable = false;
    }

    Block add_numbers(const void* from, std::size_t size) {
        const Block block{static_cast<std::uint32_t>(frame.numbers.size()), static_cast<std::uint32_t>(size / 4)};
        std::memcpy(frame.numbers.add(block.size), from, size);
        return block;
    }

    void add_ground(const GxState& state) {
        std::array<float, 15> world{};
        for (std::size_t i = 0; i < world.size(); ++i) world[i] = state.xf_float(kWorldMark + i);
        std::array<float, 2 + kMostTouches * 6> numbers{};
        for (std::size_t i = 0; i < numbers.size(); ++i) numbers[i] = state.xf_float(kTouchesMark + i);
        const GroundTouches touches = find_touches(world, numbers);
        ground = {};
        ground.transform = add_numbers(&touches, sizeof touches);
        add_effect(Item::Ground, ground);
    }

    // The shade of the sun, and the light of the air.
    void add_sunlight(const GxState& state) {
        std::array<float, 15> world{};
        for (std::size_t i = 0; i < world.size(); ++i) world[i] = state.xf_float(kWorldMark + i);
        const bool has_sun = world[12] != 0 || world[13] != 0 || world[14] != 0;
        const auto& lens = transform.projection;
        const SunMaps maps = has_sun ? find_sun_maps(world, {1 / lens[0][0], 1 / lens[1][1]}) : SunMaps{};
        Item item;
        item.transform = add_numbers(&maps, sizeof maps);
        const bool shades = has_sun && has_sun_shadows();
        if (shades) add_effect(Item::Sunlight, item);
        if (!has_live_air()) return;
        std::array<float, 1 + kMostNearLights * 7> numbers{};
        for (std::size_t i = 0; i < numbers.size(); ++i) numbers[i] = state.xf_float(kNearLightsMark + i);
        AirLights lights = find_air_lights(world, numbers);
        lights.own_light = fog_colour;
        item.normals = add_numbers(&lights, sizeof lights);
        item.casts = !shades;  // the maps are not there yet
        look_at_sun(state);
        add_effect(Item::Mist, item);
    }

    // The characters come after the shadows, and the game moves their skin itself. They are the only ones that are made
    // rounder: what is walked on has to be where the game believes that it is.
    [[nodiscard]] bool can_be_round(const GxState& state, const GxDraw& draw) const {
        if (!sender->view().round_models || gives_shade || draw.vertices != GxVertices::Plain ||
            draw.shape != GxShape::Triangles || state.xf[0x1026] != 0 || transform.use_finals || state.bp[kSkyMark] ||
            state.bp[kParticleMark] || state.bp[kGrassMark] || draw.index_count == 0) {
            return false;
        }
        const auto& normal = shapes.vertices.data()[draw.first_vertex].normal;
        return normal[0] != 0 || normal[1] != 0 || normal[2] != 0;
    }

    // Works out everything about how to draw with the current settings.
    void prepare(const GxState& state, const GxDraw& draw, bool round) {
        prepared.pixels_version = state.pixels_version;
        prepared.transform_version = state.transform_version;
        prepared.shape = draw.shape;
        prepared.vertices = draw.vertices;
        prepared.opaque_colours = draw.opaque_colours;
        prepared.round = round;
        prepared.items.clear();
        prepared.copies.clear();
        prepared.all_special = true;
        prepared.kind = Item::Draw;

        const std::uint32_t cull = bits(state.bp[0], 14, 2);
        if (cull == 3) return;
        Item item;
        item.vertices = draw.vertices;
        item.from_camera = state.xf[0x1026] == 0;
        const bool has_alpha = bits(state.bp[0x43], 0, 3) == 1;
        PipelineKey key{state.bp[0x41] & 0xFF9, state.bp[0x40] & 0x1F, cull, draw.shape == GxShape::Lines,
                        has_alpha, false, draw.vertices == GxVertices::Wide};
        if ((key.blend & 0x18) == 0 && (key.depth & 17) != 17) return;  // changes nothing
        const std::uint32_t logic_operation = bits(state.bp[0x41], 12, 4);
        if (!(key.blend & 1) && bits(state.bp[0x41], 1, 1) && logic_operation != 3) {
            key.logic = true;
            // Some of them do not look at what is behind: 0, 3, 12 and 15.
            item.logic = (logic_operation & 1) != (logic_operation >> 1 & 1) ||
                         (logic_operation >> 2 & 1) != (logic_operation >> 3 & 1);
        }

        item.solid = (key.depth & 17) == 17;
        // FSR puts together many pictures, and there is more detail in all of them than in one.
        const bool finer = sender->fsr() > 0 && item.from_camera;
        const float detail = finer ? -std::log2(sender->fsr()) - 1 : 0;

        Pixels p = read_pixels(state);
        p.logic_operation = logic_operation;
        std::uint32_t opaque_textures = 0;
        for (auto& binding : item.textures) binding = {white, plain_sampler};
        for (std::uint32_t i = 0; i < p.stage_count; ++i) {
            if (!(p.stages[i].order & 64)) continue;
            const std::uint32_t map = p.stages[i].order & 7, coordinate = p.stages[i].order >> 3 & 7;
            const std::uint32_t reg = map < 4 ? map : 0x20 + map - 4;
            const Bound bound = texture_for(state, map);
            const std::uint32_t mode = state.bp[0x80 + reg];
            if (bound.opaque) opaque_textures |= 1u << map;
            if (bound.copied) {
                prepared.copies.push_back(bound.copied);
                if (bound.copied->only_alpha) p.stages[i].order |= 1024;
            }
            if (bound.only_alpha) p.stages[i].order |= 1024;
            item.textures[map] = {bound.texture, sampler_for(mode, bound.large)};
            // Coordinates are multiplied by one size and then divided by the texture's own.
            const auto stretch = [&](std::uint32_t set, std::uint32_t size) {
                const float to = static_cast<float>(bits(set, 0, 16) + 1);
                return to / static_cast<float>(size);
            };
            p.scales[map] = {stretch(state.bp[0x30 + coordinate * 2], bound.width),
                             stretch(state.bp[0x31 + coordinate * 2], bound.height),
                             static_cast<float>(static_cast<std::int8_t>(bits(mode, 9, 8))) / 32 + detail,
                             bound.large ? static_cast<float>(kLarger) : 0};
        }

        item.of_scene = item.from_camera || item.logic || !prepared.copies.empty();

        // Most of the world is mixed with what is behind by its alpha, and is opaque.
        const int alpha = known_alpha(p, lit_alpha(transform, draw.opaque_colours), opaque_textures);
        if ((key.blend & 0xFE1) == 0x4A1 && alpha == 255) key.blend &= ~1u;
        // Sometimes one alpha is used to mix the colours and another, always the same, is kept.
        // Graphics cards can, but not SDL_GPU: a second drawing writes the one that is kept.
        const bool blends = (key.blend & 0x801) != 0;
        const auto is_source_alpha = [&](unsigned at) { return bits(key.blend, at, 2) == 2; };
        const bool alpha_mixes = blends && !(key.blend & 0x800) && (is_source_alpha(6) || is_source_alpha(9));
        const float fixed_alpha = p.fixed_alpha;
        const bool writes_alpha = (key.blend & 16) != 0;
        bool second = fixed_alpha >= 0 && writes_alpha && alpha_mixes;
        if (second) key.blend &= ~16u;
        if (alpha_mixes) p.fixed_alpha = -1;
        else if (blends && fixed_alpha >= 0) key.blend |= PipelineKey::kPlainAlpha;
        const bool each_sample = alpha < 0 && cuts(p.alpha_test);
        const bool reads_alpha = (key.blend & 1) && !(key.blend & 0x800) &&
                                 (bits(key.blend, 9, 2) == 3 || bits(key.blend, 6, 2) == 3);
        prepared.all_joinable = !item.logic && !(second && reads_alpha);

        // The chip counts from 342 pixels up and left of the corner.
        const float half_width = state.xf_float(0x101A), half_height = -state.xf_float(0x101B);
        item.viewport.x = state.xf_float(0x101D) - 342 - half_width;
        item.viewport.y = state.xf_float(0x101E) - 342 - half_height;
        item.viewport.w = half_width * 2;
        item.viewport.h = half_height * 2;
        item.viewport.max_depth = 1;
        const auto corner = [&](std::uint32_t v, unsigned at) {
            return static_cast<float>(bits(v, at, 11)) - 342;
        };
        // An offset of the whole picture, kept halved.
        const float offset_x = static_cast<float>(bits(state.bp[0x59], 0, 10)) * 2 - 342;
        const float offset_y = static_cast<float>(bits(state.bp[0x59], 10, 10)) * 2 - 342;
        const float left = corner(state.bp[0x20], 12) - offset_x;
        const float top = corner(state.bp[0x20], 0) - offset_y;
        const float right = corner(state.bp[0x21], 12) + 1 - offset_x;
        const float bottom = corner(state.bp[0x21], 0) + 1 - offset_y;
        item.viewport.x -= offset_x;
        item.viewport.y -= offset_y;
        item.area = {left, top, right - left, bottom - top};
        if (item.viewport.w <= 0 || item.viewport.h <= 0 || right <= left || bottom <= top) return;

        if (is_on(false, item.area)) {
            const bool writes_depth = (key.depth & 17) == 17;
            const bool same = writes_alpha && fixed_alpha >= 0 &&
                              (drawn_alpha == fixed_alpha || drawn_alpha == kNothingDrawn);
            const bool changes = (writes_alpha || writes_depth) && !same;
            if (changes || reads_alpha || item.logic) write_owed_alpha();
            if (changes) drawn_alpha = kDifferent;
            else if (writes_depth) drawn_alpha = fixed_alpha;
            if (second && writes_depth && same && !reads_alpha && !is_on(true, item.area)) {
                second = false;
                owes_alpha = true;
            }
        }

        prepared.kind = kind_of(state, item, key);
        std::size_t maps = 0;  // up to the last one that it uses
        for (std::uint32_t i = 0; i < p.stage_count; ++i) {
            if (p.stages[i].order & 64) maps = std::max<std::size_t>(maps, (p.stages[i].order & 7) + 1);
        }
        if (frame.canvas.reads_depth && item.solid && item.from_camera && is_on(false, item.area)) {
            look_at_scene(item, p);
        }
        constexpr std::size_t kLastMap = kTextureCount - 1;
        if (has_soft_particles() && state.bp[kParticleMark] && item.from_camera && !item.solid &&
            (key.depth & 1) && !key.logic && maps <= kLastMap && !is_on(true, item.area)) {
            key.soft = what_fades(key.blend);
        }
        if (key.soft) {
            constexpr float kFades = 40;  // the game's units
            item.soft = true;
            p.scales[kLastMap] = {transform.projection[2][2], transform.projection[2][3], 1 / kFades,
                                  static_cast<float>(about.times)};
            maps = kLastMap + 1;
        }
        // Not the sky, and not leaves and grass: they are thin, and each of their samples would need its own light.
        const bool covers = (key.blend & 8) && (!(key.blend & 1) || (key.blend & 0xFE1) == 0x4A1);
        constexpr std::size_t kSunMap = kTextureCount - 2;
        const bool skin = sender->view().fine_spyro && (state.bp[kPolishMark] & 512) && maps <= kSunMap;
        if ((sender->view().rich_light || skin) && item.solid && item.from_camera && covers && !key.logic && !each_sample &&
            !state.bp[kSkyMark] && prepared.copies.empty() && is_on(false, item.area) && !is_on(true, item.area)) {
            key.rich = skin ? 2 : 1;
            if (skin) {  // where the sun is, and its colour in one number
                const auto light = [&](std::uint8_t i) { return bits(state.bp[kSunMark + i], 16, 8); };
                look_at_sun(state);
                p.scales[kSunMap] = {about.sun[0], about.sun[1], -about.sun[2],
                                     static_cast<float>(light(0) << 16 | light(1) << 8 | light(2))};
            }
            item.rich = true;
            p.fog_settings |= state.bp[kLightsMark] << 24;
        }
        if (state.bp[kGrassMark] && !transform.use_finals) {
            key.grass = 1;
            item.grass = true;
        }
        if (round) key.round = 1;
        if ((has_reflections() || has_hot_air()) && item.solid && item.from_camera && (key.blend & 8) && !key.logic &&
            draw.vertices != GxVertices::Wide && !state.bp[kSkyMark]) {
            item.polish = state.bp[kPolishMark] & 511;
            item.faint = (key.blend & 1) != 0;
        }
        // The characters have a shadow of their own in the game.
        if ((has_sun_shadows() || has_live_air()) && item.solid && item.from_camera && gives_shade && !state.bp[kSkyMark] &&
            draw.vertices != GxVertices::Wide && draw.shape == GxShape::Triangles) {
            item.casts = true;
            if (each_sample && prepared.copies.empty()) item.cut = 128;
        }
        const auto add = [&] {
            const std::size_t first = prepared.items.size();
            bool all_special = true;
            for (const bool below : {false, true}) {
                if (!is_on(below, item.area)) continue;
                item.layer = below ? Layer::Below : Layer::Picture;
                key.samples = static_cast<std::uint16_t>(below ? 1 : frame.canvas.samples);
                key.each_sample = key.samples > 1 && each_sample;
                const GxPipelines::Found found = pipelines->find(key, transform, p);
                item.pipeline = found.pipeline;
                all_special &= found.special;
                item.round = key.round && found.special;
                prepared.items.push_back(item);
            }
            prepared.all_special &= all_special;
            const std::size_t bytes = all_special ? offsetof(Pixels, scales) + maps * sizeof(Float4) : sizeof p;
            const Block block{static_cast<std::uint32_t>(frame.numbers.size()), static_cast<std::uint32_t>(bytes / 4)};
            std::memcpy(frame.numbers.add(block.size), &p, bytes);
            for (std::size_t i = first; i < prepared.items.size(); ++i) prepared.items[i].pixels = block;
        };
        add();
        if (second) {
            key.blend = 16;
            key.soft = 0;
            key.rich = 0;
            item.polish = 0;
            item.solid = item.soft = item.rich = item.casts = false;
            if ((key.depth & 17) == 17) key.depth = 1 | 2 << 1;  // where the first one was drawn
            p.fixed_alpha = fixed_alpha;
            add();
        }
    }

    // See `drawn_alpha`.
    void write_owed_alpha() {
        if (!std::exchange(owes_alpha, false)) return;
        Item fill;
        fill.kind = Item::Fill;
        fill.area = {0, 0, kCanvasWidth, picture_end};
        fill.colour = {0, 0, 0, drawn_alpha / 255};
        fill.depth = 1;
        fill.pipeline = fill_pipeline(kAlphaPart | kWhereDrawn, frame.canvas.samples);
        frame.items.push_back(fill);
    }

    // For when the picture is no longer the same one.
    void forget_alpha() {
        write_owed_alpha();
        drawn_alpha = kDifferent;
    }

    // Whether some of the last shape may be in the picture. Only looks at small ones.
    [[nodiscard]] bool can_be_seen(const GxState& state, const GxDraw& draw) const {
        if (draw.vertices == GxVertices::Kept || draw.index_count > 1000) return true;
        unsigned outside = 63;  // of which sides of what the camera sees they all are
        for (std::size_t i = 0; i < draw.index_count; ++i) {
            const std::uint32_t at = shapes.indices.data()[draw.first_index + i];
            const GxVertex& vertex = draw.vertices == GxVertices::Wide ? shapes.wide_vertices.data()[at]
                                                                       : shapes.vertices.data()[at];
            const auto [x, y, z] = vertex.position;
            Float4 place{0, 0, 0, 1}, seen{};
            for (std::size_t row = 0; row < 3; ++row) {
                const std::size_t from = (vertex.matrices[0] + row) % GxRows::kCount * 4;
                place[row] = state.xf_float(from) * x + state.xf_float(from + 1) * y +
                             state.xf_float(from + 2) * z + state.xf_float(from + 3);
            }
            for (std::size_t row = 0; row < 4; ++row) {
                for (std::size_t n = 0; n < 4; ++n) seen[row] += transform.projection[row][n] * place[n];
            }
            const float w = seen[3];
            unsigned sides = 0;
            if (seen[0] < -w) sides |= 1;
            if (seen[0] > w) sides |= 2;
            if (seen[1] < -w) sides |= 4;
            if (seen[1] > w) sides |= 8;
            if (seen[2] < 0) sides |= 16;
            if (seen[2] > w) sides |= 32;
            outside &= sides;
            if (outside == 0) return true;
        }
        return false;
    }

    // Some of our effects go when the game has drawn a part of the picture.
    void notice_marks(const GxState& state) {
        const bool is_scene = std::exchange(scene_mark, state.bp[kSceneMark]) != state.bp[kSceneMark];
        const bool is_level = std::exchange(level_mark, state.bp[kLevelMark]) != state.bp[kLevelMark];
        const bool is_over = std::exchange(over_mark, state.bp[kOverMark]) != state.bp[kOverMark];
        if (state.bp[kCastMark]) gives_shade = false;  // the characters come after this
        if (about.slope == 0) return;
        // The light that goes from some things to others uses what the shade finds out, so that has to know the
        // characters. If not, what is behind them would be seen on them.
        const bool after = is_scene && (state.bp[kSceneMark] & kAfterCharacters);
        const bool before = is_scene && (state.bp[kSceneMark] & kBeforeCharacters);
        if (after && has_shadows()) {
            add_effect(Item::Shade);
            measured = true;
        }
        if (is_scene && !after) {
            if (has_living_ground()) add_ground(state);
            if (has_shadows() && !before) add_effect(Item::Shade);
            if (has_sun_shadows() || has_live_air()) add_sunlight(state);
            const bool has_rays = has_sun_rays() && look_at_sun(state);
            if (has_rays) add_effect(Item::Shine);
            // For that, what is there has been measured, unless more is drawn now.
            if (!before && (has_shadows() || has_rays || has_sun_shadows() || has_live_air())) measured = true;
        }
        if (is_level) {
            const bool reflects = polished && has_reflections();
            if (reflects) add_effect(Item::Reflect);
            if (has_living_ground()) add_effect(Item::Waves, ground);
            if (has_bounced_light()) add_effect(Item::Bounce);
            if (reflects || has_bounced_light()) measured = true;
        }
        if (!is_over) return;
        if (hot && has_hot_air()) {
            add_effect(Item::Warm);
            measured = true;
        }
        const std::uint32_t focus = state.bp[kFocusMark] & 0xFFFFFF;
        if (focus != 0 && frame.canvas.reads_depth && sender->view().film_focus) {
            about.focus = {static_cast<float>(focus), static_cast<float>(state.bp[kFocusMark + 1] & 0xFFFFFF)};
            add_effect(Item::Focus);
            measured = true;
        }
        if (sender->view().rich_colours) add_effect(Item::Colour);
    }

    void add_draw(const GxState& state, const GxDraw& draw) {
        ++current.shapes;
        bool same = true;
        notice_marks(state);
        if (transform_version != state.transform_version) {
            transform_version = state.transform_version;
            transform = read_transform(state, sender->view().rich_light || sender->view().fine_spyro);
        }
        const bool round = can_be_round(state, draw);
        if (prepared.pixels_version != state.pixels_version ||
            prepared.transform_version != state.transform_version || prepared.shape != draw.shape ||
            prepared.vertices != draw.vertices || prepared.opaque_colours != draw.opaque_colours ||
            prepared.round != round) {
            prepare(state, draw, round);
            same = false;
        }
        // The game draws some effects that read the picture even when they are behind the camera. If
        // nothing uses a copy of the picture, it is not made.
        const bool seen = !prepared.items.empty() && (prepared.copies.empty() || can_be_seen(state, draw));
        if (!seen) {
            if (draw.vertices != GxVertices::Kept) shapes.indices.shorten(draw.first_index);
            if (draw.vertices == GxVertices::Wide) shapes.wide_vertices.shorten(draw.first_vertex);
            if (draw.vertices == GxVertices::Plain) shapes.vertices.shorten(draw.first_vertex);
            return;
        }
        for (CopiedTexture* copied : prepared.copies) copied->used = true;
        if (prepared.kind != Item::Draw) return add_effect(prepared.kind, prepared.items.front());
        same &= give_matrices(state, draw.rows);
        const std::size_t transform_size =
            !prepared.all_special       ? sizeof transform
            : sender->view().rich_light || sender->view().fine_spyro ? offsetof(Transform, channels)
                                        : offsetof(Transform, lights) + light_count(transform) * sizeof(Light);
        same &= give(transform_given, state.transform_version, transform_size / 4,
                     [&](std::uint32_t* to) { std::memcpy(to, &transform, transform_size); });
        if (sender->fsr() > 0 && draw.vertices == GxVertices::Kept && state.xf[0x1026] == 0) {
            scene.add(frame, draw, positions.block, transform);
        }
        const auto count = static_cast<Uint32>(draw.index_count);
        current.triangles += count / 3;
        // Two shapes with the same settings are one longer shape. If they are drawn in two steps, all
        // of the first step can go before the second one, unless it looks at what that one writes.
        const auto follows = [&] {
            return frame.items.back().first_index + frame.items.back().index_count == draw.first_index;
        };
        if (same && joinable && prepared.all_joinable && follows()) {
            for (std::size_t i = 0; i < prepared.items.size(); ++i) {
                Item& item = frame.items[frame.items.size() - 1 - i];
                item.index_count += count;
                for (std::size_t n = 0; n < 3; ++n) {
                    item.lowest[n] = std::min(item.lowest[n], draw.lowest[n]);
                    item.highest[n] = std::max(item.highest[n], draw.highest[n]);
                }
            }
            return;
        }
        if (prepared.items.front().soft && !std::exchange(measured, true)) add_effect(Item::Measure);
        for (Item item : prepared.items) {
            item.positions = positions.block;
            item.normals = normals.block;
            item.finals = finals.block;
            if (item.grass) {
                give(grass, state.bp[kGrassMark], 256, [&](std::uint32_t* to) {
                    std::copy_n(state.xf.begin() + kGrassRowsMark, 256, to);
                });
                item.finals = grass.block;
            }
            if (item.round) {
                const std::array<std::uint32_t, 4> numbers{0, RoundModels::kSides, 0, 0};
                item.finals = add_numbers(&numbers, sizeof numbers);
            }
            item.transform = transform_given.block;
            item.first_index = static_cast<Uint32>(draw.first_index);
            item.index_count = count;
            item.lowest = draw.lowest;
            item.highest = draw.highest;
            frame.items.push_back(item);
            if (item.layer == Layer::Picture && item.polish != 0) (item.polish & 256 ? hot : polished) = true;
            ++current.draws;
        }
        joinable = true;
    }

    // Settings are worked out again after this: textures may be others.
    void forget_settings() {
        transform_version = prepared.pixels_version = 0;
        positions = normals = finals = transform_given = grass = {};
        joinable = false;
    }

    static std::size_t copy_size(std::uint32_t format, std::uint32_t columns, std::uint32_t rows) {
        const bool two_bytes = (format >= 3 && format <= 5) || format >= 11;
        const PixelFormat same = format == 6 ? PixelFormat::Rgba8 : two_bytes ? PixelFormat::Rgb565 : PixelFormat::I8;
        return pixels_size(same, columns, rows);
    }

    // A new copy replaces what there was in its place, except for the one with the same address,
    // whose texture can be used again.
    void forget_overwritten(std::uint32_t address, std::uint32_t format, std::uint32_t columns, std::uint32_t rows) {
        const std::size_t end = address + copy_size(format, columns, rows);
        for (auto it = copies.begin(); it != copies.end() && it->first < end;) {
            CopiedTexture& old = it->second;
            if (it->first <= address) {
                forget_whole(old);  // may reach here
                ++it;
            } else {
                forget_whole(old);
                used_targets.insert({{old.width, old.height}, {old.texture, frames}});
                it = copies.erase(it);
            }
        }
    }

    // What to fill. With the last one, only where the depth is not the farthest.
    enum : std::uint32_t { kColourPart = 1, kAlphaPart = 2, kDepthPart = 4, kWhereDrawn = 8 };

    SDL_GPUGraphicsPipeline* fill_pipeline(std::uint32_t parts, std::uint32_t samples) {
        SDL_GPUGraphicsPipeline*& pipeline = fills[parts | samples << 4];
        if (!pipeline) {
            SDL_GPUColorComponentFlags channels = 0;
            if (parts & kColourPart) {
                channels |= SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
            }
            if (parts & kAlphaPart) channels |= SDL_GPU_COLORCOMPONENT_A;
            const auto compare = parts & kWhereDrawn ? SDL_GPU_COMPAREOP_GREATER : SDL_GPU_COMPAREOP_ALWAYS;
            pipeline = create_simple_pipeline(device, copy_vertex, copy_fill, kColourFormat, channels, true,
                                              (parts & kDepthPart) != 0, samples, compare);
        }
        return pipeline;
    }

    void add_copy(const GxState& state) {
        notice_marks(state);
        forget_settings();
        const std::uint32_t corner = state.bp[0x49], size = state.bp[0x4A], how = state.bp[0x52];
        Item item;
        item.kind = Item::Copy;
        item.area = {static_cast<float>(bits(corner, 0, 10)), static_cast<float>(bits(corner, 10, 10)),
                     static_cast<float>(bits(size, 0, 10) + 1), static_cast<float>(bits(size, 10, 10) + 1)};
        item.layer = is_on(false, item.area) ? Layer::Picture : Layer::Below;
        if (item.layer == Layer::Picture) write_owed_alpha();
        const bool to_screen = bits(how, 14, 1) != 0;
        const bool is_finished = to_screen && frame.canvas.finished.colour;
        const Scale scale = frame.canvas.surface(is_finished ? Layer::Finished : item.layer).scale;
        const auto w = std::clamp(static_cast<Uint32>(std::lround(item.area[2] * scale.x)), 1u, kLargestSide);
        const auto h = std::clamp(static_cast<Uint32>(std::lround(item.area[3] * scale.y)), 1u, kLargestSide);
        const auto prepare = [&](SDL_GPUTexture*& texture, Uint32& old_w, Uint32& old_h) {
            if (texture && old_w == w && old_h == h) return;
            if (texture) used_targets.insert({{old_w, old_h}, {texture, frames}});
            texture = take_target(w, h);
            old_w = w;
            old_h = h;
        };
        const bool has_alpha = bits(state.bp[0x43], 0, 3) == 1;
        if (to_screen) {
            prepare(shown, shown_width, shown_height);
            // What did not fit in the last pictures is lost, but only in this one.
            if (const float end = item.area[1] + item.area[3]; end > frame.canvas.rows) use_canvas(end);
            item.target = shown;
            item.to_screen = true;
            item.channels = 1;
        } else {
            const std::uint32_t address = (state.bp[0x4B] << 5) & 0x3FFFFFFF;
            const std::uint32_t format = bits(how, 4, 3) | bits(how, 3, 1) << 3;
            const std::uint32_t half = bits(how, 9, 1);
            const std::uint32_t columns = (bits(size, 0, 10) + 1) >> half, rows = (bits(size, 10, 10) + 1) >> half;
            forget_overwritten(address, format, columns, rows);
            CopiedTexture& copied = copies[address];
            SDL_GPUTexture* const old = copied.texture;
            prepare(copied.texture, copied.width, copied.height);
            // The game copies the picture several times to the same place, and does not always use it.
            if (!copied.used && copied.copied_in == frames && copied.texture == old) {
                frame.items[copied.item].kind = Item::Nothing;
            }
            copied.used = false;
            copied.copied_in = frames;
            copied.item = frame.items.size();
            copied.columns = columns;
            copied.rows = rows;
            const auto from = memory(address);
            // What is in memory now, to notice when the game puts something else there.
            copied.size = std::min<std::size_t>(
                (static_cast<std::size_t>(item.area[2]) >> half) * (static_cast<std::size_t>(item.area[3]) >> half) *
                    (format == 6 ? 4 : 1),
                from.size());
            copied.hash = hash_bytes(from.first(copied.size));
            copied.checked = moment;
            item.target = copied.texture;
            copied.only_alpha = format == 7;
            item.channels = has_alpha || copied.only_alpha ? 0 : 1;
        }
        ++current.copies;
        frame.items.push_back(item);

        if (bits(how, 11, 1)) {
            Item fill;
            fill.kind = Item::Fill;
            fill.area = item.area;
            const std::uint32_t ar = state.bp[0x4F], gb = state.bp[0x50];
            fill.colour = unpack_colour((ar & 255) << 24 | (gb & 0xFF00) << 8 | (gb & 255) << 8 | bits(ar, 8, 8));
            fill.depth = static_cast<float>(state.bp[0x51]) / 16777215;
            const std::uint32_t parts = bits(state.bp[0x41], 3, 2) | bits(state.bp[0x40], 4, 1) << 2;
            const bool whole = item.area[0] == 0 && item.area[1] == 0 && item.area[2] >= kCanvasWidth &&
                               item.area[3] >= picture_end;
            if (whole && (parts & kDepthPart)) measured = false;
            if (is_on(false, fill.area) && (parts & (kAlphaPart | kDepthPart))) {
                drawn_alpha = whole && (parts & kDepthPart) && fill.depth == 1 ? kNothingDrawn : kDifferent;
            }
            for (const bool below : {false, true}) {
                if (!is_on(below, fill.area)) continue;
                fill.layer = below ? Layer::Below : Layer::Picture;
                fill.pipeline = fill_pipeline(parts, below ? 1 : frame.canvas.samples);
                fill.clears = Item::Some;
                if (whole && !below) {
                    if (parts == (kColourPart | kAlphaPart | kDepthPart)) {
                        fill.clears = Item::Everything;
                        if (!to_screen) scene.start_again();
                    }
                    if (parts == kDepthPart) fill.clears = Item::OnlyDepth;
                }
                frame.items.push_back(fill);
            }
        }
        if (to_screen) {
            if (picture_end != item.area[1] + item.area[3]) forget_alpha();
            const float before = std::exchange(picture_end, item.area[1] + item.area[3]);
            show(std::max(before, picture_end));
        }
    }


    void use_canvas(float rows) {
        const Canvas& now = frame.canvas;
        const Canvas next = canvas_for(now.picture.scale, now.below.scale, now.samples, rows,
                                       now.finished.colour ? &now.finished.scale : nullptr);
        if (next.flat != frame.canvas.flat) {
            forget_alpha();
            frame.canvas_is_new = true;
        }
        frame.canvas = next;
    }

    // As the player wants it now.
    Canvas wanted_canvas(float rows) {
        const float times = sender->fsr();
        if (times <= 0) {
            return canvas_for(sender->wanted_scale(true), sender->wanted_scale(false), sender->wanted_samples(), rows,
                              nullptr);
        }
        const Scale finished = sender->finished_scale(rows);
        const Scale smaller{finished.x / times, finished.y / times};
        return canvas_for(smaller, smaller, 1, rows, &finished);
    }

    // `rows` is how many the next picture may have.
    void show(float rows) {
        sender->finish();
        about = {};
        measured = polished = hot = false;
        gives_shade = true;
        frame.scene = {};
        const Canvas& now = frame.canvas;
        if (now.finished.colour) scene.finish(frame, now.finished.scale.x / now.picture.scale.x);
        const Canvas next = wanted_canvas(rows);
        const bool is_new = next.flat != frame.canvas.flat;
        if (is_new) forget_alpha();
        frame.shown = shown;
        const std::size_t kept = shapes.kept_before + shapes.kept.size();
        const std::size_t kept_indices = shapes.kept_indices_before + shapes.kept_indices.size();
        std::swap(shapes, frame.shapes);
        sender->send(frame);
        std::swap(shapes, frame.shapes);
        shapes.kept_before = kept;
        shapes.kept_indices_before = kept_indices;
        frame.canvas = next;
        frame.canvas_is_new = is_new;

        ++frames;
        ++moment;
        {
            const std::scoped_lock lock(last_mutex);
            last = current;
        }
        current = {};
        std::erase_if(spare_targets, [this](auto& entry) {
            if (entry.second.used + 120 > frames) return false;
            SDL_ReleaseGPUTexture(device, entry.second.texture);
            return true;
        });
        spare_targets.merge(used_targets);
        std::erase_if(textures, [this](auto& entry) {
            if (entry.second.used + 600 > frames) return false;
            stock->give_back(entry.second.size, entry.second.texture);
            return true;
        });
        stock->tidy();
    }
};

GxRenderer::GxRenderer(SDL_Window* window, GxCommands::Memory memory)
    : impl_(std::make_unique<Impl>(shapes, std::move(memory))) {
    Impl& r = *impl_;
    r.window = window;
    r.device = check(SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_DXBC, false, nullptr),
                     "Could not start Direct3D 12");
    check(SDL_ClaimWindowForGPUDevice(r.device, window), "Could not draw in the window");
    r.window_claimed = true;
    r.sender = std::make_unique<GxSender>(r.device, window);
    r.pipelines = std::make_unique<GxPipelines>(r.device);
    r.stock = std::make_unique<TextureStock>(r.device);
    r.copy_vertex = load_shader(r.device, k_copy_vertex_main, "vertex_main", false, 0, 1);
    r.copy_fill = load_shader(r.device, k_copy_fill_main, "fill_main", true, 0, 1);
    SDL_GPUSamplerCreateInfo plain{};
    plain.min_filter = plain.mag_filter = SDL_GPU_FILTER_LINEAR;
    plain.address_mode_u = plain.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    r.plain_sampler = check(SDL_CreateGPUSampler(r.device, &plain), "Could not set up textures");
    r.white = create_texture(r.device, kColourFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
    upload_texture(r.device, r.white, {1, 1, {255, 255, 255, 255}}, false);
    r.frame.canvas = r.wanted_canvas(kPictureHeight);
}

GxRenderer::~GxRenderer() = default;

void GxRenderer::draw(const GxState& state, const GxDraw& draw) { impl_->add_draw(state, draw); }
void GxRenderer::copy(const GxState& state) { impl_->add_copy(state); }
std::uint64_t GxRenderer::frames() const { return impl_->frames; }
std::uint64_t GxRenderer::made_up_frames() const { return impl_->sender->made_up(); }
GxRenderer::Stats GxRenderer::stats() const {
    const std::scoped_lock lock(impl_->last_mutex);
    return impl_->last;
}
double GxRenderer::send_time() const { return impl_->sender->send_time(); }
double GxRenderer::wait_time() const { return impl_->sender->wait_time(); }
void GxRenderer::use_one_shader() { impl_->pipelines->specialize = false; }
void GxRenderer::use_shader_file(const std::filesystem::path& path) {
    impl_->pipelines->use_file(path, impl_->sender->wanted_samples());
}
void GxRenderer::use_textures(const TexturePack& pack) { impl_->pack = &pack; }

void GxRenderer::replace_texture(const TextureName& name, std::shared_ptr<const LargeTexture> texture) {
    finish();
    if (texture) impl_->replacements[name] = std::move(texture);
    else impl_->replacements.erase(name);
}
void GxRenderer::add_video_picture(const std::array<TextureName, 3>& names, std::shared_ptr<const VideoPicture> picture) {
    constexpr std::size_t kKept = 4;  // the game has three ready, at most
    const std::scoped_lock lock(impl_->video_mutex);
    impl_->video.push_front({names, std::move(picture)});
    if (impl_->video.size() > kKept) impl_->video.pop_back();
}
void GxRenderer::finish() { impl_->sender->finish(); }

void GxRenderer::set_view(const GxView& view) {
    finish();
    Impl& r = *impl_;
    r.sender->set_view(view);
    r.stock->keep_large(view.hd_textures);
    if (!r.sender->needs_other_window()) return;
    SDL_WaitForGPUIdle(r.device);
    SDL_ReleaseWindowFromGPUDevice(r.device, r.window);
    r.sender->prepare_window();
    check(SDL_ClaimWindowForGPUDevice(r.device, r.window), "Could not draw in the window");
    SDL_SetGPUSwapchainParameters(r.device, r.window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, r.present_mode);
}

bool GxRenderer::makes_up_frames() const { return impl_->sender->makes_up(); }
bool GxRenderer::has_fsr() const { return impl_->sender->has_fsr(); }

bool GxRenderer::set_vsync(bool enabled) {
    finish();
    SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_VSYNC;
    if (!enabled) {
        mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
        if (!SDL_WindowSupportsGPUPresentMode(impl_->device, impl_->window, mode)) {
            mode = SDL_GPU_PRESENTMODE_MAILBOX;
        }
        if (!SDL_WindowSupportsGPUPresentMode(impl_->device, impl_->window, mode)) return false;
    }
    impl_->present_mode = mode;
    return SDL_SetGPUSwapchainParameters(impl_->device, impl_->window,
                                         SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode);
}

Image GxRenderer::read_picture() {
    finish();
    Impl& r = *impl_;
    SDL_GPUTexture* const shown = r.sender->shown();
    if (!shown) throw std::runtime_error("nothing has been drawn yet");
    Image image{r.shown_width, r.shown_height, {}};
    image.rgba.resize(std::size_t{image.width} * image.height * 4);
    const SDL_GPUTransferBufferCreateInfo info{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
                                               static_cast<Uint32>(image.rgba.size()), 0};
    SDL_GPUTransferBuffer* buffer =
        check(SDL_CreateGPUTransferBuffer(r.device, &info), "Out of graphics memory");
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(r.device), "The graphics card is not responding");
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureRegion from{};
    from.texture = shown;
    from.w = image.width;
    from.h = image.height;
    from.d = 1;
    SDL_GPUTextureTransferInfo to{};
    to.transfer_buffer = buffer;
    SDL_DownloadFromGPUTexture(pass, &from, &to);
    SDL_EndGPUCopyPass(pass);
    SDL_GPUFence* fence = check(SDL_SubmitGPUCommandBufferAndAcquireFence(commands),
                                "The graphics card is not responding");
    SDL_WaitForGPUFences(r.device, true, &fence, 1);
    SDL_ReleaseGPUFence(r.device, fence);
    std::memcpy(image.rgba.data(),
                check(SDL_MapGPUTransferBuffer(r.device, buffer, false), "Out of memory"),
                image.rgba.size());
    SDL_UnmapGPUTransferBuffer(r.device, buffer);
    SDL_ReleaseGPUTransferBuffer(r.device, buffer);
    return image;
}

}  // namespace purple
