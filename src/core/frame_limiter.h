#pragma once

#include <cstdint>

namespace purple {

// Decides how long to wait so frames start at an even pace. Waiting is up to the caller.
class FrameLimiter {
public:
    // 0 means no limit. Setting the same one again changes nothing.
    void set_limit(std::uint32_t frames_per_second);
    [[nodiscard]] std::uint32_t limit() const { return limit_; }

    // Call once per frame. Returns the nanoseconds to wait before starting the next one.
    std::uint64_t wait_time(std::uint64_t now);

private:
    std::uint32_t limit_ = 0;
    // The schedule is start_ + frame_ / limit_, computed afresh each time: adding a rounded
    // frame length over and over would drift.
    std::uint64_t start_ = 0;
    std::uint64_t frame_ = 0;
    bool started_ = false;
};

}  // namespace purple
