#include "core/precise_sleep.h"

#include <chrono>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace purple {

using Clock = std::chrono::steady_clock;

#ifdef _WIN32
namespace {

struct Timer {
    HANDLE handle =
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ~Timer() {
        if (handle) CloseHandle(handle);
    }
};

}  // namespace
#endif

void precise_sleep(std::uint64_t nanoseconds) {
    const auto end = Clock::now() + std::chrono::nanoseconds(nanoseconds);
    // Even the good timers may be half a millisecond late: the rest is spent looking at the clock.
    constexpr std::uint64_t kMargin = 700'000;
    if (nanoseconds > kMargin) {
#ifdef _WIN32
        thread_local Timer timer;
        LARGE_INTEGER due;
        due.QuadPart = -static_cast<LONGLONG>((nanoseconds - kMargin) / 100);  // negative: from now
        if (timer.handle && SetWaitableTimerEx(timer.handle, &due, 0, nullptr, nullptr, nullptr, 0)) {
            WaitForSingleObject(timer.handle, INFINITE);
        }  // Windows before 2018 has none: then all the time is spent looking at the clock.
#else
        std::this_thread::sleep_for(std::chrono::nanoseconds(nanoseconds - kMargin));
#endif
    }
    while (Clock::now() < end) std::this_thread::yield();
}

void prefer_speed() {
#ifdef _WIN32
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    // Says that we choose, and that we choose none.
    state.ControlMask =
        PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof state);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
}

}  // namespace purple
