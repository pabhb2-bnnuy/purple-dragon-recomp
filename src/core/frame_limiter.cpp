#include "core/frame_limiter.h"

#include "core/frame_clock.h"

namespace purple {

void FrameLimiter::set_limit(std::uint32_t frames_per_second) {
    if (frames_per_second == limit_) return;
    limit_ = frames_per_second;
    started_ = false;
}

std::uint64_t FrameLimiter::wait_time(std::uint64_t now) {
    if (limit_ == 0) {
        return 0;
    }
    if (!started_) {
        start_ = now;
        frame_ = 0;
        started_ = true;
    }
    ++frame_;
    const std::uint64_t next = start_ + frame_ * kNanosecondsPerSecond / limit_;
    if (now < next) {
        return next - now;
    }
    if (now - next > kNanosecondsPerSecond / limit_) {
        // More than a frame late: start over rather than rush frames to catch up.
        start_ = now;
        frame_ = 0;
    }
    return 0;
}

}  // namespace purple
