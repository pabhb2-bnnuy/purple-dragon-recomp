#include "core/frame_clock.h"

#include <algorithm>

namespace purple {

std::uint64_t FrameClock::tick(std::uint64_t now) {
    const std::uint64_t elapsed = started_ && now > last_ ? now - last_ : 0;
    last_ = now;
    started_ = true;
    return std::min(elapsed, kLongestStep);
}

}  // namespace purple
