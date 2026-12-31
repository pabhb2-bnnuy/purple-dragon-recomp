#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <initializer_list>

#include "check.h"
#include "core/frame_clock.h"
#include "core/frame_limiter.h"
#include "core/precise_sleep.h"

using namespace purple;

namespace {

constexpr std::uint64_t kStart = 123'456'789;

std::uint64_t frame_start(std::uint64_t frame, std::uint64_t fps) {
    return kStart + frame * kNanosecondsPerSecond / fps;
}

// Ten seconds must last ten seconds in the game, whatever the frame rate.
void test_speed_is_the_same_at_any_frame_rate() {
    for (const std::uint64_t fps : {30, 60, 120, 144, 180, 240, 1000, 5000}) {
        FrameClock clock;
        std::uint64_t total = 0;
        for (std::uint64_t frame = 0; frame <= 10 * fps; ++frame) {
            total += clock.tick(frame_start(frame, fps));
        }
        CHECK(total == 10 * kNanosecondsPerSecond);
    }
}

// The original counts whole milliseconds and drops the rest of every frame. This records
// the size of the error the new clock removes; the numbers are quoted in docs/timing.md.
double original_speed(std::uint64_t fps) {
    std::uint64_t game_ms = 0;
    for (std::uint64_t frame = 1; frame <= 10 * fps; ++frame) {
        game_ms += (frame_start(frame, fps) - frame_start(frame - 1, fps)) / 1'000'000;
    }
    return static_cast<double>(game_ms) / 10'000.0;
}

void test_original_clock_runs_slow() {
    CHECK(std::abs(original_speed(60) - 0.96) < 0.001);
    CHECK(std::abs(original_speed(180) - 0.90) < 0.001);
    CHECK(std::abs(original_speed(240) - 0.96) < 0.001);
    CHECK(original_speed(5000) == 0.0);  // the game would stand still
}

void test_clock_edges() {
    FrameClock clock;
    CHECK(clock.tick(kStart) == 0);
    CHECK(clock.tick(kStart + 5) == 5);
    CHECK(clock.tick(kStart) == 0);  // backwards
    CHECK(clock.tick(kStart + 60 * kNanosecondsPerSecond) == FrameClock::kLongestStep);
    clock.reset();
    CHECK(clock.tick(kStart + 90 * kNanosecondsPerSecond) == 0);
}

void test_limiter_keeps_pace() {
    for (const std::uint32_t fps : {30u, 60u, 144u, 180u, 240u}) {
        FrameLimiter limiter;
        limiter.set_limit(fps);
        std::uint64_t now = kStart;
        for (std::uint32_t frame = 0; frame < 10 * fps; ++frame) {
            now += 1'000'000;  // a frame that takes 1 ms of work
            now += limiter.wait_time(now);
        }
        // The first call starts the schedule, 1 ms in.
        CHECK(now == kStart + 1'000'000 + 10 * kNanosecondsPerSecond);
    }
}

void test_limiter_edges() {
    FrameLimiter limiter;
    CHECK(limiter.wait_time(kStart) == 0);  // no limit
    limiter.set_limit(100);
    CHECK(limiter.wait_time(kStart) == 10'000'000);
    limiter.set_limit(100);  // the same: a frame that took 4 ms only waits for the other 6
    CHECK(limiter.wait_time(kStart + 14'000'000) == 6'000'000);
    const std::uint64_t late = kStart + 5 * kNanosecondsPerSecond;
    CHECK(limiter.wait_time(late) == 0);
    CHECK(limiter.wait_time(late) == 10'000'000);  // back to the normal pace at once
}

// Never early, and usually not late. "Usually", because other programs also want the processor.
void test_sleep_is_precise() {
    using Clock = std::chrono::steady_clock;
    std::array<double, 15> late{};
    for (double& ms : late) {
        const auto start = Clock::now();
        precise_sleep(4'000'000);
        ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count() - 4;
        CHECK(ms >= 0);
    }
    std::ranges::sort(late);
    CHECK(late[late.size() / 2] < 1);
}

}  // namespace

int main() {
    test_speed_is_the_same_at_any_frame_rate();
    test_original_clock_runs_slow();
    test_clock_edges();
    test_limiter_keeps_pace();
    test_limiter_edges();
    test_sleep_is_precise();
    return check::finish();
}
