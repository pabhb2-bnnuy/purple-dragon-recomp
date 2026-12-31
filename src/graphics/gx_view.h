#pragma once

#include <cstdint>

namespace purple {

// A television shows 480 lines in a 4:3 picture; the game fills 448 of them.
constexpr float kOriginalShape = 640.0f / 448.0f;

// How the finished picture goes in the window.
struct GxView {
    // Its width for each unit of height. If the window is not like that, there are black bars.
    float shape = kOriginalShape;
    // The size to draw it at, or 0 for that of the window.
    std::uint32_t width = 0, height = 0;
    // For softer edges, it is drawn this many times wider and taller, and then made smaller.
    int enlarged = 1;
    // And the graphics card looks at this many places of each pixel to know what covers it: 1, 2,
    // 4 or 8. It still works out one colour for each shape, so this costs much less.
    int samples = 1;

    bool operator==(const GxView&) const = default;
};

}  // namespace purple
