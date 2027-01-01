#pragma once

#include <array>
#include <cstddef>
#include <span>

#include "graphics/gx_frame.h"

namespace purple {

// What gives shade is drawn as the sun sees it, in a few maps: a small one around the camera, with a lot of
// detail, and others that reach farther. They are four parts of a single texture.
struct SunMaps {
    static constexpr std::size_t kCount = 4;
    static constexpr Uint32 kSide = 2048;  // of each one, in pixels
    // These match the cbuffer in effects.hlsl. From what the camera sees (to the right, up and ahead) to
    // each map, three rows: across and up from -1 to 1, and how far from the sun from 0 to 1.
    std::array<std::array<Float4, 3>, kCount> to_map{};
    Float4 widths{};      // how much of the world each one takes, in the game's units
    Float4 sun{};         // where it is, for the camera, and how deep the maps are
};

// `world` has what kWorldMark says, and `lens` is how far to the side and up the camera sees, one unit ahead.
SunMaps find_sun_maps(std::span<const float, 15> world, std::array<float, 2> lens);

}  // namespace purple
