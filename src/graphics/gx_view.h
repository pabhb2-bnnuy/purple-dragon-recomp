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
    // Instead of those two: FSR draws the scene this many times smaller, and finds the rest in the
    // pictures before. What goes over the scene keeps its size. 0 without it.
    float fsr = 0;
    // And it makes up one more picture between every two.
    bool generates = false;

    // What is added to how the game looks: see Enhancements.
    bool soft_particles = false, contact_shadows = false, soft_shadows = false, smooth_glow = false;
    bool rich_light = false, sun_rays = false, bounced_light = false, reflections = false, film_focus = false;
    bool hot_air = false, rich_colours = false, sun_shadows = false, live_air = false, living_ground = false;
    bool round_models = false, deep_light = false, fine_spyro = false;
    bool hd_textures = false;

    [[nodiscard]] bool has_effects() const {
        return soft_particles || contact_shadows || soft_shadows || smooth_glow || sun_rays ||
               bounced_light || reflections || film_focus || hot_air || rich_colours || sun_shadows ||
               live_air || living_ground || deep_light;
    }

    bool operator==(const GxView&) const = default;
};

}  // namespace purple
