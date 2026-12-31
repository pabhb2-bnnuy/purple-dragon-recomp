#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace purple {

enum class Blend : std::uint32_t { Add = 1, Subtract = 2, Alpha = 3 };
enum class Cull : std::uint8_t { None = 0, Back = 1, Front = 2 };

// How a surface is drawn. A .mdl names its materials; the .min file of that name, if there is
// one, changes some of these defaults. See docs/formats/min.md.
struct Material {
    std::string texture;  // without ".tex"
    std::array<float, 4> colour{1, 1, 1, 1};
    float alpha_cutoff = 0;  // pixels with less alpha, or the same, are not drawn
    Blend blend = Blend::Alpha;
    Cull cull = Cull::Back;
    bool environment_map = false;  // texture follows the reflection instead of the surface
    bool clamp_u = false;
    bool clamp_v = false;
    bool depth_write = true;
    bool depth_test = true;
};

// A material with no .min file: everything by default, and a texture with its own name.
Material default_material(std::string_view name);

Material parse_material(std::string_view name, std::span<const std::uint8_t> file);

}  // namespace purple
