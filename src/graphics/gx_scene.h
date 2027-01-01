#pragma once

#include <array>
#include <cstdint>

#include "graphics/gx_frame.h"
#include "graphics/gx_motion.h"

namespace purple {

// Tells the scene from what goes over it, and prepares it for FSR. The game does not say which is
// which, but it always draws in the same order: what the camera sees, effects made out of that, and
// then flat things, like the numbers of gems.
class GxScene {
public:
    // A model that the camera sees, as it has been added to the frame.
    void add(const GxFrame& frame, const GxDraw& draw, const Block& positions, const Transform& transform);
    // The picture is cleared in the middle of the frame: what there was is not for the screen.
    void start_again() { motion_.start_again(); }
    // When the frame is complete. What goes over the scene is taken to the finished picture, which is
    // this many times larger.
    void finish(GxFrame& frame, float times);
    // The next scene has nothing to do with the last one.
    void forget();

private:
    void describe(GxFrame& frame, float times);

    GxMotion motion_;
    std::array<Float4, 4> projection_{}, projection_before_{};
    Move camera_ = kNoMove;  // where it is, from where it was at the start
    std::uint32_t picture_ = 0;
    std::uint64_t last_time_ = 0;  // in nanoseconds
};

// Where to draw the scene each time, from -0.5 to 0.5 of a pixel: always in a different place, and
// in the end everywhere alike.
std::array<float, 2> scene_jitter(std::uint32_t picture, float times);

}  // namespace purple
