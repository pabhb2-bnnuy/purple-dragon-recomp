#include "graphics/gx_renderer.h"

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

#include "graphics/gpu_tools.h"
#include "graphics/gx_frame.h"
#include "graphics/gx_sender.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers

#include "shaders/copy_fill_main.h"
#include "shaders/copy_vertex_main.h"
#include "shaders/gx_logic_main.h"
#include "shaders/gx_pixel_main.h"
#include "shaders/gx_vertex_main.h"

namespace ember {
namespace {

constexpr std::uint32_t kLargestSide = 8192;

inline std::uint32_t bits(std::uint32_t value, unsigned at, unsigned count) {
    return value >> at & ((1u << count) - 1);
}
float to_float(std::uint32_t value) { return std::bit_cast<float>(value); }

// Megabytes go through this in every frame, so it mixes four words at a time, each on its own.
std::uint64_t hash_bytes(std::span<const std::uint8_t> data) {
    const auto mix = [](std::uint64_t hash, std::uint64_t word) {
        return std::rotl(hash ^ word * 0xC2B2AE3D27D4EB4Full, 31) * 0x9E3779B185EBCA87ull;
    };
    std::array<std::uint64_t, 4> hashes{1, 2, 3, 4};
    for (; data.size() >= 32; data = data.subspan(32)) {
        std::array<std::uint64_t, 4> words;
        std::memcpy(words.data(), data.data(), 32);
        for (std::size_t i = 0; i < 4; ++i) hashes[i] = mix(hashes[i], words[i]);
    }
    std::uint64_t hash = data.size();
    for (const std::uint64_t one : hashes) hash = mix(hash, one);
    for (const std::uint8_t byte : data) hash = mix(hash, byte);
    return hash;
}

Float4 unpack_colour(std::uint32_t c) {
    return {static_cast<float>(c >> 24) / 255, static_cast<float>(c >> 16 & 255) / 255,
            static_cast<float>(c >> 8 & 255) / 255, static_cast<float>(c & 255) / 255};
}

struct PipelineKey {
    std::uint32_t blend = 0, depth = 0, cull = 0;
    bool lines = false, has_alpha = false, logic = false, wide = false;
    auto operator<=>(const PipelineKey&) const = default;
};

// The alpha that the colour stages give, if it is the same everywhere: the shader's sums, done with
// what is known beforehand. -1 if it is not known. `textures` has a bit for each opaque one.
int known_alpha(const Pixels& p, int vertex_alpha, std::uint32_t textures) {
    std::array<int, 4> registers;
    for (std::size_t i = 0; i < 4; ++i) registers[i] = p.registers[i][3];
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
                return c < 16 ? 0 : p.constants[c & 3][(c >> 2) - 4];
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

    SDL_GPUShader *gx_vertex = nullptr, *gx_pixel = nullptr, *gx_logic = nullptr;
    SDL_GPUShader *copy_vertex = nullptr, *copy_fill = nullptr;
    std::map<PipelineKey, SDL_GPUGraphicsPipeline*> pipelines;
    std::map<std::uint32_t, SDL_GPUGraphicsPipeline*> fills;  // by which parts they write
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
        bool opaque = false;
    };
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, CachedTexture> textures;
    struct CopiedTexture {
        SDL_GPUTexture* texture = nullptr;
        Uint32 width = 0, height = 0;
        std::uint64_t hash = 0;  // of the memory it would be in
        std::size_t size = 0;
        std::uint64_t checked = 0;
        std::uint32_t columns = 0, rows = 0;  // what the game believes its size is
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
    std::uint32_t matrices_version = 0, transform_version = 0;
    struct {
        std::uint32_t pixels_version = 0, transform_version = 0;
        GxShape shape = GxShape::Triangles;
        bool wide = false, opaque_colours = false;
        std::vector<Item> items;  // with everything but the shape itself; empty if it is not seen
    } prepared;
    bool joinable = false;  // whether more shapes can be added to the last item
    std::atomic<std::uint64_t> frames = 0;
    Stats current, last;
    mutable std::mutex last_mutex;  // the game looks at the last one while we draw

    ~Impl() {
        if (!device) return;
        sender.reset();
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
        for (SDL_GPUTexture* t : {frame.canvas.colour, frame.canvas.depth, frame.canvas.copy, white, shown}) SDL_ReleaseGPUTexture(device, t);
        for (auto& [key, p] : pipelines) SDL_ReleaseGPUGraphicsPipeline(device, p);
        for (auto& [key, p] : fills) SDL_ReleaseGPUGraphicsPipeline(device, p);
        for (auto& [key, s] : samplers) SDL_ReleaseGPUSampler(device, s);
        SDL_ReleaseGPUSampler(device, plain_sampler);
        for (SDL_GPUShader* s : {gx_vertex, gx_pixel, gx_logic, copy_vertex, copy_fill}) {
            SDL_ReleaseGPUShader(device, s);
        }
        if (window_claimed) SDL_ReleaseWindowFromGPUDevice(device, window);
        SDL_DestroyGPUDevice(device);
    }

    // The canvas for the next frame: the same one, or another if the window has a new size.
    Canvas canvas_for(float scale) {
        const auto w = static_cast<Uint32>(std::lround(kCanvasWidth * scale));
        const auto h = static_cast<Uint32>(std::lround(kCanvasHeight * scale));
        const Canvas& old = frame.canvas;
        if (old.colour && w == old.width && h == old.height) return old;
        for (SDL_GPUTexture* texture : {old.colour, old.depth, old.copy}) frame.discarded.push_back(texture);
        constexpr SDL_GPUTextureUsageFlags kColour = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        return {create_texture(device, kColourFormat, kColour, w, h),
                create_texture(device, kDepthFormat, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, w, h),
                create_texture(device, kColourFormat, kColour, w, h), scale, w, h};
    }

    // ---- Turning the game's settings into ours ----

    SDL_GPUGraphicsPipeline* pipeline_for(const PipelineKey& key) {
        SDL_GPUGraphicsPipeline*& pipeline = pipelines[key];
        if (pipeline) return pipeline;

        SDL_GPUVertexBufferDescription buffer{};
        buffer.pitch = key.wide ? sizeof(GxWideVertex) : sizeof(GxVertex);
        buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        constexpr Uint32 kUv = offsetof(GxVertex, uv), kMatrices = offsetof(GxVertex, matrices);
        std::array<SDL_GPUVertexAttribute, 15> attributes{{
            {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, position)},
            {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, normal)},
            {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GxVertex, colour)},
            {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GxVertex, colour) + 4},
            {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, kUv},
        }};
        for (Uint32 i = 1; i < 8; ++i) {
            attributes[4 + i] = {4 + i, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, kUv + i * 8};
            // The shader asks for them all, so the ones that are missing are read from two zeros.
            if (!key.wide) attributes[4 + i] = {4 + i, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE2_NORM, kMatrices + 10};
        }
        for (Uint32 i = 0; i < 3; ++i) {
            attributes[12 + i] = {12 + i, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, kMatrices + i * 4};
        }

        SDL_GPUColorTargetDescription target{};
        target.format = kColourFormat;
        SDL_GPUColorTargetBlendState& blend = target.blend_state;
        blend.enable_color_write_mask = true;
        if (key.blend & 8) {
            blend.color_write_mask |=
                SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
        }
        if (key.blend & 16) blend.color_write_mask |= SDL_GPU_COLORCOMPONENT_A;
        const auto factor = [&](std::uint32_t n, bool source, bool for_alpha) {
            switch (n) {
            case 0: return SDL_GPU_BLENDFACTOR_ZERO;
            case 1: return SDL_GPU_BLENDFACTOR_ONE;
            case 2:
                return source ? for_alpha ? SDL_GPU_BLENDFACTOR_DST_ALPHA : SDL_GPU_BLENDFACTOR_DST_COLOR
                       : for_alpha ? SDL_GPU_BLENDFACTOR_SRC_ALPHA
                                   : SDL_GPU_BLENDFACTOR_SRC_COLOR;
            case 3:
                return source ? for_alpha ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA
                                          : SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR
                       : for_alpha ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
                                   : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
            case 4: return SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            case 5: return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            case 6: return key.has_alpha ? SDL_GPU_BLENDFACTOR_DST_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
            default:
                return key.has_alpha ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA
                                     : SDL_GPU_BLENDFACTOR_ZERO;
            }
        };
        if (key.blend & 0x800) {
            blend.enable_blend = true;
            blend.color_blend_op = blend.alpha_blend_op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
            blend.src_color_blendfactor = blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blend.src_alpha_blendfactor = blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        } else if (key.blend & 1) {
            const std::uint32_t source = bits(key.blend, 8, 3), under = bits(key.blend, 5, 3);
            blend.enable_blend = true;
            blend.color_blend_op = blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            blend.src_color_blendfactor = factor(source, true, false);
            blend.dst_color_blendfactor = factor(under, false, false);
            blend.src_alpha_blendfactor = factor(source, true, true);
            blend.dst_alpha_blendfactor = factor(under, false, true);
        }

        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = gx_vertex;
        info.fragment_shader = key.logic ? gx_logic : gx_pixel;
        info.vertex_input_state.vertex_buffer_descriptions = &buffer;
        info.vertex_input_state.num_vertex_buffers = 1;
        info.vertex_input_state.vertex_attributes = attributes.data();
        info.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(attributes.size());
        info.primitive_type =
            key.lines ? SDL_GPU_PRIMITIVETYPE_LINELIST : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_CLOCKWISE;
        info.rasterizer_state.cull_mode = key.cull == 1   ? SDL_GPU_CULLMODE_BACK
                                          : key.cull == 2 ? SDL_GPU_CULLMODE_FRONT
                                                          : SDL_GPU_CULLMODE_NONE;
        info.rasterizer_state.enable_depth_clip = true;
        const bool depth = key.depth & 1;
        constexpr std::array kCompare{
            SDL_GPU_COMPAREOP_NEVER,   SDL_GPU_COMPAREOP_LESS,      SDL_GPU_COMPAREOP_EQUAL,
            SDL_GPU_COMPAREOP_LESS_OR_EQUAL, SDL_GPU_COMPAREOP_GREATER, SDL_GPU_COMPAREOP_NOT_EQUAL,
            SDL_GPU_COMPAREOP_GREATER_OR_EQUAL, SDL_GPU_COMPAREOP_ALWAYS};
        info.depth_stencil_state.enable_depth_test = depth;
        info.depth_stencil_state.enable_depth_write = depth && (key.depth & 16);
        info.depth_stencil_state.compare_op = kCompare[bits(key.depth, 1, 3)];
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = kDepthFormat;
        pipeline = check(SDL_CreateGPUGraphicsPipeline(device, &info),
                         "Could not set up the graphics card for a surface");
        return pipeline;
    }

    SDL_GPUSampler* sampler_for(std::uint32_t mode) {
        // How to repeat, how to blur when bigger, and how when smaller.
        const std::uint32_t key = mode & 0xFF;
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
        sampler = check(SDL_CreateGPUSampler(device, &info), "Could not set up textures");
        return sampler;
    }

    struct Bound {
        SDL_GPUTexture* texture;
        std::uint32_t width, height;
        bool opaque = false;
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
            return {whole ? whole : it->second.texture, w, h};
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
        if (cached.checked == moment) return {cached.texture, w, h, cached.opaque};
        cached.checked = moment;
        const std::uint64_t hash = hash_bytes(from.first(bytes));
        if (cached.texture && hash == cached.hash) return {cached.texture, w, h, cached.opaque};

        cached.hash = hash;
        frame.discarded.push_back(cached.texture);
        Uint32 levels = 1;
        while (mipmaps && std::max(w, h) >> levels) ++levels;
        cached.texture = create_texture(device, 
            kColourFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, w, h, levels);
        const Image image = decode_pixels(format, w, h, from);
        cached.opaque = true;
        for (std::size_t i = 3; i < image.rgba.size() && cached.opaque; i += 4) {
            cached.opaque = image.rgba[i] == 255;
        }
        upload_texture(device, cached.texture, image, levels > 1);
        ++current.textures;
        return {cached.texture, w, h, cached.opaque};
    }

    static Matrices read_matrices(const GxState& state) {
        Matrices m{};
        std::copy_n(state.xf.begin(), 256, m.positions.begin());
        std::copy_n(state.xf.begin() + 0x500, 256, m.finals.begin());
        for (std::size_t i = 0; i < 96; ++i) m.normals[i / 3][i % 3] = state.xf_float(0x400 + i);
        return m;
    }

    static Transform read_transform(const GxState& state) {
        Transform t{};
        for (std::size_t i = 0; i < 8; ++i) {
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
        for (std::size_t i = 0; i < 4; ++i) t.channels[i] = state.xf[0x100E + i];
        for (std::size_t i = 0; i < 8; ++i) t.texgen[i] = {state.xf[0x1040 + i], state.xf[0x1050 + i], 0, 0};
        t.colour_count = state.xf[0x1009] & 3;
        t.texgen_count = std::min(state.xf[0x103F] & 15, 8u);
        t.use_finals = state.xf[0x1012] & 1;
        return t;
    }

    // Decimal numbers in the chip's own short format.
    static float short_float(std::uint32_t v, bool has_sign_at_19) {
        const std::uint32_t mantissa = bits(v, 0, 11), exponent = bits(v, 11, 8);
        const std::uint32_t sign = has_sign_at_19 ? bits(v, 19, 1) : 0;
        return to_float(sign << 31 | exponent << 23 | mantissa << 12);
    }

    Pixels read_pixels(const GxState& state) {
        Pixels p{};
        p.stage_count = bits(state.bp[0], 10, 4) + 1;
        for (std::uint32_t i = 0; i < p.stage_count; ++i) {
            const std::uint32_t order = state.bp[0x28 + i / 2] >> (i % 2 ? 12 : 0) & 0x3FF;
            const std::uint32_t constants = state.bp[0xF6 + i / 2] >> (i % 2 ? 14 : 4) & 0x3FF;
            p.stages[i] = {state.bp[0xC0 + i * 2], state.bp[0xC1 + i * 2], order, constants};
        }
        p.registers = state.tev_colour;
        p.constants = state.tev_constant;
        for (std::size_t i = 0; i < 4; ++i) {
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
        p.has_alpha = bits(state.bp[0x43], 0, 3) == 1;
        const std::uint32_t fixed = state.bp[0x42];
        p.fixed_alpha = p.has_alpha && bits(fixed, 8, 1) ? static_cast<std::int32_t>(bits(fixed, 0, 8)) : -1;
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

    // Works out everything about how to draw with the current settings.
    void prepare(const GxState& state, const GxDraw& draw) {
        prepared.pixels_version = state.pixels_version;
        prepared.transform_version = state.transform_version;
        prepared.shape = draw.shape;
        prepared.wide = draw.wide;
        prepared.opaque_colours = draw.opaque_colours;
        prepared.items.clear();

        const std::uint32_t cull = bits(state.bp[0], 14, 2);
        if (cull == 3) return;
        Item item;
        item.wide = draw.wide;
        const bool has_alpha = bits(state.bp[0x43], 0, 3) == 1;
        PipelineKey key{state.bp[0x41] & 0xFF9, state.bp[0x40] & 0x1F, cull, draw.shape == GxShape::Lines,
                        has_alpha, false, draw.wide};
        if ((key.blend & 0x18) == 0 && (key.depth & 17) != 17) return;  // changes nothing
        const std::uint32_t logic_operation = bits(state.bp[0x41], 12, 4);
        if (!(key.blend & 1) && bits(state.bp[0x41], 1, 1) && logic_operation != 3) {
            key.logic = item.logic = true;
        }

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
            item.textures[map] = {bound.texture, sampler_for(mode)};
            // Coordinates are multiplied by one size and then divided by the texture's own.
            const auto stretch = [&](std::uint32_t set, std::uint32_t size) {
                const float to = static_cast<float>(bits(set, 0, 16) + 1);
                return to / static_cast<float>(size);
            };
            p.scales[map] = {stretch(state.bp[0x30 + coordinate * 2], bound.width),
                             stretch(state.bp[0x31 + coordinate * 2], bound.height),
                             static_cast<float>(static_cast<std::int8_t>(bits(mode, 9, 8))) / 32, 0};
        }

        // Most of the world is mixed with what is behind by its alpha, and is opaque.
        const int alpha = known_alpha(p, lit_alpha(frame.transforms.back(), draw.opaque_colours), opaque_textures);
        if ((key.blend & 0xFE1) == 0x4A1 && alpha == 255) key.blend &= ~1u;
        // Sometimes one alpha is used to mix the colours and another, always the same, is kept.
        // Graphics cards can, but not SDL_GPU: a second drawing writes the one that is kept.
        const bool blends = (key.blend & 0x801) != 0;
        const std::int32_t fixed_alpha = p.fixed_alpha;
        const bool second = fixed_alpha >= 0 && (key.blend & 16) && blends;
        if (second) key.blend &= ~16u;
        if (blends) p.fixed_alpha = -1;
        item.pipeline = pipeline_for(key);
        item.pixels = frame.pixels.size();
        frame.pixels.push_back(p);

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

        prepared.items.push_back(item);
        if (second) {
            key.blend = 16;
            if ((key.depth & 17) == 17) key.depth = 1 | 2 << 1;  // where the first one was drawn
            item.pipeline = pipeline_for(key);
            p.fixed_alpha = fixed_alpha;
            item.pixels = frame.pixels.size();
            frame.pixels.push_back(p);
            prepared.items.push_back(item);
        }
    }

    void add_draw(const GxState& state, const GxDraw& draw) {
        ++current.shapes;
        bool same = true;
        if (matrices_version != state.matrices_version) {
            matrices_version = state.matrices_version;
            frame.matrices.push_back(read_matrices(state));
            same = false;
        }
        if (transform_version != state.transform_version) {
            transform_version = state.transform_version;
            frame.transforms.push_back(read_transform(state));
            same = false;
        }
        if (prepared.pixels_version != state.pixels_version ||
            prepared.transform_version != state.transform_version || prepared.shape != draw.shape ||
            prepared.wide != draw.wide || prepared.opaque_colours != draw.opaque_colours) {
            prepare(state, draw);
            same = false;
        }
        if (prepared.items.empty()) {
            shapes.indices.shorten(draw.first_index);
            if (draw.wide) shapes.wide_vertices.shorten(draw.first_vertex);
            else shapes.vertices.shorten(draw.first_vertex);
            return;
        }
        const auto count = static_cast<Uint32>(draw.index_count);
        current.triangles += count / 3;
        if (same && joinable && prepared.items.size() == 1) {
            frame.items.back().index_count += count;
            return;
        }
        for (Item item : prepared.items) {
            item.matrices = frame.matrices.size() - 1;
            item.transform = frame.transforms.size() - 1;
            item.first_index = static_cast<Uint32>(draw.first_index);
            item.index_count = count;
            frame.items.push_back(item);
            ++current.draws;
        }
        joinable = true;
    }

    // Settings are worked out again after this: textures may be others.
    void forget_settings() {
        matrices_version = transform_version = prepared.pixels_version = 0;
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

    void add_copy(const GxState& state) {
        forget_settings();
        const std::uint32_t corner = state.bp[0x49], size = state.bp[0x4A], how = state.bp[0x52];
        Item item;
        item.kind = Item::Copy;
        item.area = {static_cast<float>(bits(corner, 0, 10)), static_cast<float>(bits(corner, 10, 10)),
                     static_cast<float>(bits(size, 0, 10) + 1), static_cast<float>(bits(size, 10, 10) + 1)};
        const auto w = std::clamp(static_cast<Uint32>(std::lround(item.area[2] * frame.canvas.scale)), 1u, kLargestSide);
        const auto h = std::clamp(static_cast<Uint32>(std::lround(item.area[3] * frame.canvas.scale)), 1u, kLargestSide);
        const auto prepare = [&](SDL_GPUTexture*& texture, Uint32& old_w, Uint32& old_h) {
            if (texture && old_w == w && old_h == h) return;
            if (texture) used_targets.insert({{old_w, old_h}, {texture, frames}});
            texture = take_target(w, h);
            old_w = w;
            old_h = h;
        };
        const bool has_alpha = bits(state.bp[0x43], 0, 3) == 1;
        const bool to_screen = bits(how, 14, 1) != 0;
        if (to_screen) {
            prepare(shown, shown_width, shown_height);
            item.target = shown;
            item.channels = 1;
        } else {
            const std::uint32_t address = (state.bp[0x4B] << 5) & 0x3FFFFFFF;
            const std::uint32_t format = bits(how, 4, 3) | bits(how, 3, 1) << 3;
            const std::uint32_t half = bits(how, 9, 1);
            const std::uint32_t columns = (bits(size, 0, 10) + 1) >> half, rows = (bits(size, 10, 10) + 1) >> half;
            forget_overwritten(address, format, columns, rows);
            CopiedTexture& copied = copies[address];
            prepare(copied.texture, copied.width, copied.height);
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
            item.channels = format == 7 ? 2 : has_alpha ? 0 : 1;  // 7 keeps only alpha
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
            SDL_GPUGraphicsPipeline*& pipeline = fills[parts];
            if (!pipeline) {
                SDL_GPUColorComponentFlags channels = 0;
                if (parts & 1) channels |= SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
                if (parts & 2) channels |= SDL_GPU_COLORCOMPONENT_A;
                pipeline = create_simple_pipeline(device, copy_vertex, copy_fill, kColourFormat, channels, true, (parts & 4) != 0);
            }
            fill.pipeline = pipeline;
            frame.items.push_back(fill);
        }
        if (to_screen) show();
    }


    void show() {
        sender->finish();
        const Canvas next = canvas_for(sender->wanted_scale());
        const bool is_new = next.colour != frame.canvas.colour;
        frame.shown = shown;
        std::swap(shapes, frame.shapes);
        sender->send(frame);
        std::swap(shapes, frame.shapes);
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
            SDL_ReleaseGPUTexture(device, entry.second.texture);
            return true;
        });
    }
};

GxRenderer::GxRenderer(SDL_Window* window, GxCommands::Memory memory)
    : impl_(std::make_unique<Impl>(shapes, std::move(memory))) {
    Impl& r = *impl_;
    r.window = window;
    r.device = check(SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_DXIL, false, nullptr),
                     "Could not start Direct3D 12");
    check(SDL_ClaimWindowForGPUDevice(r.device, window), "Could not draw in the window");
    r.window_claimed = true;
    r.sender = std::make_unique<GxSender>(r.device, window);
    r.gx_vertex = load_shader(r.device, k_gx_vertex_main, "vertex_main", false, 0, 2);
    r.gx_pixel = load_shader(r.device, k_gx_pixel_main, "pixel_main", true, kTextureCount, 1);
    r.gx_logic = load_shader(r.device, k_gx_logic_main, "logic_main", true, kTextureCount, 1);
    r.copy_vertex = load_shader(r.device, k_copy_vertex_main, "vertex_main", false, 0, 1);
    r.copy_fill = load_shader(r.device, k_copy_fill_main, "fill_main", true, 0, 1);
    SDL_GPUSamplerCreateInfo plain{};
    plain.min_filter = plain.mag_filter = SDL_GPU_FILTER_LINEAR;
    plain.address_mode_u = plain.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    r.plain_sampler = check(SDL_CreateGPUSampler(r.device, &plain), "Could not set up textures");
    r.white = create_texture(r.device, kColourFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
    upload_texture(r.device, r.white, {1, 1, {255, 255, 255, 255}}, false);
    r.frame.canvas = r.canvas_for(r.sender->wanted_scale());
}

GxRenderer::~GxRenderer() = default;

void GxRenderer::draw(const GxState& state, const GxDraw& draw) { impl_->add_draw(state, draw); }
void GxRenderer::copy(const GxState& state) { impl_->add_copy(state); }
std::uint64_t GxRenderer::frames() const { return impl_->frames; }
GxRenderer::Stats GxRenderer::stats() const {
    const std::scoped_lock lock(impl_->last_mutex);
    return impl_->last;
}
double GxRenderer::send_time() const { return impl_->sender->send_time(); }
double GxRenderer::wait_time() const { return impl_->sender->wait_time(); }
void GxRenderer::finish() { impl_->sender->finish(); }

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
    return SDL_SetGPUSwapchainParameters(impl_->device, impl_->window,
                                         SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode);
}

Image GxRenderer::read_picture() {
    finish();
    Impl& r = *impl_;
    if (!r.shown) throw std::runtime_error("nothing has been drawn yet");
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
    from.texture = r.shown;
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

}  // namespace ember
