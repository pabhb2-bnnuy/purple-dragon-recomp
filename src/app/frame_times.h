#pragma once

#include <vector>

namespace purple {

class Console;
class GxRenderer;
class GxThread;

// Prints every second how long frames take, and in what.
class FrameTimes {
public:
    // Call at the same point of every frame.
    void add_frame(const Console& console, const GxRenderer& renderer, const GxThread& drawing);

private:
    double last_time_ = 0, last_idle_ = 0;  // at the last frame
    std::vector<double> busy_;              // of each frame since we last printed
    double usual_ = 1;                      // how long most frames took before that
    // When we last printed.
    double time_ = 0, idle_ = 0, sending_ = 0, card_ = 0, waiting_ = 0, drawing_ = 0;
};

}  // namespace purple
