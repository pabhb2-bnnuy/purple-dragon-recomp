#pragma once

#include <cstdint>

namespace purple {

inline constexpr std::uint64_t kNanosecondsPerSecond = 1'000'000'000;

// Measures the real length of each frame. This is what will drive the engine's
// gUpdateTimeDelta: the game advances by the time that really passed, at any frame rate,
// with no interpolated frames. See docs/timing.md for how the original did it and why
// its clock cannot be used as is above 60 Hz.
//
// The caller passes the time in, so tests can run any frame rate without waiting.
class FrameClock {
public:
    // Longest step the game ever sees, like the original: four frames at 60 Hz. After a
    // hitch (loading, dragging the window) the game slows down instead of jumping ahead.
    static constexpr std::uint64_t kLongestStep = kNanosecondsPerSecond * 4 / 60;

    // Starts a frame at `now` and returns the nanoseconds the game must advance.
    // The first call returns 0, and so does a clock that goes backwards.
    std::uint64_t tick(std::uint64_t now);

    // Forgets the last frame, so time spent paused or loading is not simulated.
    void reset() { started_ = false; }

private:
    std::uint64_t last_ = 0;
    bool started_ = false;
};

[[nodiscard]] constexpr double to_seconds(std::uint64_t nanoseconds) {
    return static_cast<double>(nanoseconds) / static_cast<double>(kNanosecondsPerSecond);
}

}  // namespace purple
