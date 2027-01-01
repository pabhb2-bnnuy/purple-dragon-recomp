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

// These match the cbuffers in gx.hlsl. Those numbers are sent for nearly every shape, so what is
// always needed goes first, and only the start of each block is sent.
struct Light {
    Float4 colour, angle, distance, position, direction;
};
struct Transform {
    std::array<Float4, 4> projection;
    std::array<Float4, 2> ambient, material;
    std::array<Light, 8> lights;
    // From here on, the shaders for a single combination have it written in them.
    Uint4 channels;
    std::array<Uint4, 8> texgen;
    std::uint32_t colour_count, texgen_count, use_finals, padding;
};
struct Stage {
    std::uint32_t colour, alpha, order, constants;
};
struct Pixels {
    std::array<Float4, 4> registers, constants;  // whole numbers
    Float4 fog_colour;
    float fog_a, fog_b, fog_c;
    std::uint32_t fog_settings, alpha_test;
    float fixed_alpha;
    std::uint32_t logic_operation, stage_count;
    std::array<Float4, 8> scales;
    // From here on, the same.
    Uint4 swaps;
    std::array<Stage, 16> stages;
};
// A part of GxFrame::numbers.
struct Block {
    std::uint32_t first = 0, size = 0;  // in 32-bit numbers
    bool operator==(const Block&) const = default;
};

// Something to do for a frame. They are collected first, so that all the vertices can be sent to
// the graphics card at once, and then done in order.
struct Item {
    enum Kind { Draw, Copy, Fill, Join, Nothing } kind = Draw;
    // Draw
    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    bool logic = false;  // needs to know what is behind
    GxVertices vertices = GxVertices::Plain;
    bool below = false;  // Draw, Copy and Fill: on the surface below the picture
    Uint32 first_index = 0, index_count = 0;
    Block positions, normals, finals, transform, pixels;
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> textures{};
    SDL_GPUViewport viewport{};
    std::array<float, 4> area{};  // corner and size, in the game's pixels
    // Copy and Fill
    SDL_GPUTexture* target = nullptr;
    std::uint32_t channels = 0;
    bool to_screen = false;
    Float4 colour{};
    float depth = 1;
    enum { Some, OnlyDepth, Everything } clears = Some;  // what a Fill writes of the whole surface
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

struct Surface {
    SDL_GPUTexture *colour = nullptr, *depth = nullptr;
    Scale scale;
    Uint32 width = 0, height = 0;
};

// The picture that the game is drawing, at the size of the window.
struct Canvas {
    Surface picture;
    // How many places of each pixel the picture has. If there are several, it cannot be read, and
    // `flat` or whatever it is copied to gets the average of each pixel. If not, `flat` is a copy of
    // the picture, for drawings that need to know what is behind them.
    std::uint32_t samples = 1;
    SDL_GPUTexture* flat = nullptr;
    // The game uses the rows under the picture to prepare effects, with many small copies. Here
    // they are a surface of their own, always with one sample: making the whole picture flat for
    // each copy would be slow. Also, sizes are not exact when the picture is larger than in the
    // console, and its last row would get into the effects. It is not enlarged for antialiasing:
    // those effects are all blurs.
    Surface below;
    float rows = kPictureHeight;  // of the picture, in the game's pixels. The surface below has them all

    [[nodiscard]] const Surface& surface(bool is_below) const { return is_below ? below : picture; }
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
    GxList<std::uint32_t> numbers;  // matrices and settings, for the shaders
    Canvas canvas;
    bool canvas_is_new = true;
    SDL_GPUTexture* shown = nullptr;  // the finished picture
    // No longer needed once this has been drawn.
    std::vector<SDL_GPUTexture*> discarded;
};

}  // namespace purple
