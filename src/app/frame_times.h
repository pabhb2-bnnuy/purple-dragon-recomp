#pragma once

#include <cstdint>

namespace ember {

class Console;
class GxRenderer;
class GxThread;

// Prints every second how long frames take, and in what.
class FrameTimes {
public:
    // Call often: it notices by itself when there is a new frame.
    void update(const Console& console, const GxRenderer& renderer, const GxThread& drawing);

private:
    std::uint64_t last_frame_ = 0;
    double last_time_ = 0, last_idle_ = 0;  // at that frame
    double longest_ = 0;
    // When we last printed.
    std::uint64_t frames_ = 0;
    double time_ = 0, idle_ = 0, sending_ = 0, card_ = 0, waiting_ = 0, drawing_ = 0;
};

}  // namespace ember
