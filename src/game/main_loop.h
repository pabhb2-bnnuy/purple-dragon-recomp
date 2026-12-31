#pragma once

#include <cstdint>
#include <functional>

#include "core/frame_clock.h"
#include "core/frame_limiter.h"
#include "runtime/console.h"

namespace purple {

// The heart of the game's main loop, written again so that it runs at any frame rate. The original
// waits for two refreshes of a 60 Hz screen, and counts time in whole milliseconds. Here every
// frame advances the game by the time that really passed. There is one at most.
class MainLoop {
public:
    // Puts it in place of the original.
    explicit MainLoop(Console& console);
    ~MainLoop();
    MainLoop(const MainLoop&) = delete;
    MainLoop& operator=(const MainLoop&) = delete;

    // The most frames in a second; 0 for as many as possible.
    void set_limit(std::uint32_t frames_per_second) { limiter_.set_limit(frames_per_second); }
    // Called at the start of each frame.
    std::function<void()> on_frame;

private:
    static void update(Cpu* c);
    static void finish_frame(Cpu* c);

    Console& console_;
    FrameClock clock_;
    // Time since the last 30th of a second.
    double since_count_ = 0;
    FrameLimiter limiter_;
    // Variables and functions of the game.
    std::uint32_t time_step_, frame_counter_, picture_, dynamic_bones_, cloth_,
        last_idle_;
};

}  // namespace purple
