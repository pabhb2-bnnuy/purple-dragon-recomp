#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "graphics/gx_frame.h"

namespace purple {

// What has touched the ground, as kTouchesMark says: see core/drawing_marks.h.
struct GroundTouches {
    std::array<Float4, 4> world{};  // the camera's right, up and ahead, and where it is
    Float4 light{};                 // to where the light comes from, in the world
    struct Touch {
        Float4 place{};  // in the world, and the radius
        Float4 what{};   // how deep in the snow, and how hard it pushes the water
    };
    std::array<Touch, 32> touches{};
    std::uint32_t count = 0;
    float seconds = 0;  // since the last picture
    std::array<float, 2> padding{};
};

GroundTouches find_touches(std::span<const float, 15> world, std::span<const float> numbers);

// A picture of the ground around the camera, seen from above. It keeps the tracks in the snow and the waves of the
// water. This says where it is, and what has to be done to it in each picture.
class GroundMap {
public:
    static constexpr std::uint32_t kAcross = 1024;  // pixels

    // As in effects.hlsl.
    struct Step {
        std::array<float, 2> corner{};  // in the world
        float size = 0;                 // how much of the world the map has
        float seconds = 0;
        std::array<std::int32_t, 2> moved{};  // pixels since the last time
        float fills = 0;                      // how much the tracks fill in
        float water = 0;                      // how high the water is
    };

    // Returns how many times the map has to be done again, and fills `step` in.
    int advance(const GroundTouches& touches, Step& step);
    [[nodiscard]] bool has_tracks() const { return now_ - last_track_ < kTracksLast; }
    [[nodiscard]] bool has_waves() const { return now_ - last_wave_ < kWavesLast; }

private:
    static constexpr float kTracksLast = 100, kWavesLast = 6;  // in seconds

    Step step_;
    double now_ = 0, last_track_ = -1000, last_wave_ = -1000;
    float filled_ = 0;
};

}  // namespace purple
