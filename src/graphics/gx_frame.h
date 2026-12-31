#pragma once

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <vector>

#include "formats/texture.h"
#include "graphics/gx_commands.h"
#include "graphics/gx_view.h"

namespace purple {

// The memory the console draws in.
constexpr float kCanvasWidth = 640, kCanvasHeight = 528;
// The part of it that has the picture when it is finished.
constexpr float kPictureHeight = 448;

// Every shader takes this many textures, even if it uses one. SDL (3.4.22) writes them to lists of
// 2048 and starts another when one is full, but does not see that a group does not fit. Groups of
// 8 always do; if there is a single one of another size among them, it writes past the end.
constexpr Uint32 kTextureCount = 8;

using Float4 = std::array<float, 4>;
using Uint4 = std::array<std::uint32_t, 4>;
using Int4 = std::array<std::int32_t, 4>;

// These match the cbuffers in gx.hlsl.
struct Matrices {
    std::array<std::uint32_t, 256> positions, finals;  // floats, copied as they are
    std::array<Float4, 32> normals;
};
struct Light {
    Float4 colour, angle, distance, position, direction;
};
struct Transform {
    std::array<Light, 8> lights;
    std::array<Float4, 4> projection;
    std::array<Float4, 2> ambient, material;
    Uint4 channels;
    std::array<Uint4, 8> texgen;
    std::uint32_t colour_count, texgen_count, use_finals, padding;
};
struct Stage {
    std::uint32_t colour, alpha, order, constants;
};
struct Pixels {
    std::array<Stage, 16> stages;
    std::array<Int4, 4> registers, constants;
    Uint4 swaps;
    std::array<Float4, 8> scales;
    Float4 fog_colour;
    std::uint32_t stage_count, alpha_test, fog_settings;
    float fog_a, fog_b, fog_c;
    std::uint32_t has_alpha;
    std::int32_t fixed_alpha;
    std::uint32_t logic_operation, padding[3];
};

// Something to do for a frame. They are collected first, so that all the vertices can be sent to
// the graphics card at once, and then done in order.
struct Item {
    enum Kind { Draw, Copy, Fill, Join } kind = Draw;
    // Draw
    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    bool logic = false, wide = false;
    Uint32 first_index = 0, index_count = 0;
    std::size_t matrices = 0, transform = 0, pixels = 0;
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> textures{};
    SDL_GPUViewport viewport{};
    std::array<float, 4> area{};  // corner and size, in the game's pixels
    // Copy and Fill
    SDL_GPUTexture* target = nullptr;
    std::uint32_t channels = 0;
    Float4 colour{};
    float depth = 1;
    // Join
    struct Part {
        SDL_GPUTexture* texture = nullptr;
        SDL_GPUViewport place{};
    };
    std::vector<Part> parts;
};

// Pixels for each of the game's, across and down.
struct Scale {
    float x = 1, y = 1;
};

// The picture that the game is drawing, at the size of the window.
struct Canvas {
    SDL_GPUTexture *colour = nullptr, *depth = nullptr;
    SDL_GPUTexture* copy = nullptr;  // for drawings that need to know what is behind them
    Scale scale;
    Uint32 width = 0, height = 0;
};

// A texture to fill before drawing.
struct TextureUpload {
    SDL_GPUTexture* texture = nullptr;
    Image image;
    bool mipmaps = false;  // whether it has smaller copies
};

// Everything needed to draw a picture and show it.
struct GxFrame {
    std::vector<TextureUpload> uploads;
    GxShapes shapes;
    std::vector<Item> items;
    std::vector<Matrices> matrices;
    std::vector<Transform> transforms;
    std::vector<Pixels> pixels;
    Canvas canvas;
    bool canvas_is_new = true;
    SDL_GPUTexture* shown = nullptr;  // the finished picture
    // No longer needed once this has been drawn.
    std::vector<SDL_GPUTexture*> discarded;
};

}  // namespace purple
