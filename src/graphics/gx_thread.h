#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

#include "graphics/gx_commands.h"

namespace purple {

// Reads the stream and draws in another thread, while the game goes on. The console did the same:
// its graphics chip worked on its own, and games had to wait for it before changing anything that
// it could still be reading. This game does so once per frame, and then calls `finish`.
class GxThread {
public:
    explicit GxThread(GxCommands& commands);
    ~GxThread();
    GxThread(const GxThread&) = delete;
    GxThread& operator=(const GxThread&) = delete;

    // Both throw if something went wrong while drawing.
    void send(std::span<const std::uint8_t> stream);
    // Waits until everything sent has been drawn. After this, nothing happens until the next `send`.
    void finish();

    // Seconds on the wall since the start: drawing, and with the game waiting for it.
    [[nodiscard]] double busy_time() const { return busy_time_; }
    [[nodiscard]] double wait_time() const { return wait_time_; }

private:
    void work();
    void throw_error();

    GxCommands& commands_;
    std::mutex mutex_;
    std::condition_variable sent_more_, finished_;
    std::vector<std::uint8_t> sent_;  // and not taken yet
    bool drawing_ = false, ended_ = false;
    std::exception_ptr error_;
    std::atomic<double> busy_time_ = 0;
    double wait_time_ = 0;
    std::thread thread_;  // the last one, so that it starts when the rest is ready
};

}  // namespace purple
