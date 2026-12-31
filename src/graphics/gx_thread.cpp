#include "graphics/gx_thread.h"

#include <chrono>
#include <utility>

#include "core/slow_notes.h"

namespace purple {
namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

}  // namespace

GxThread::GxThread(GxCommands& commands) : commands_(commands), thread_([this] { work(); }) {}

GxThread::~GxThread() {
    {
        const std::scoped_lock lock(mutex_);
        ended_ = true;
    }
    sent_more_.notify_one();
    thread_.join();
}

void GxThread::throw_error() {
    if (error_) std::rethrow_exception(std::exchange(error_, nullptr));
}

void GxThread::send(std::span<const std::uint8_t> stream) {
    if (stream.empty()) return;
    bool resting = false;
    {
        const std::scoped_lock lock(mutex_);
        throw_error();
        resting = sent_.empty() && !drawing_;
        sent_.insert(sent_.end(), stream.begin(), stream.end());
    }
    if (resting) sent_more_.notify_one();
}

void GxThread::finish() {
    std::unique_lock lock(mutex_);
    if (!sent_.empty() || drawing_) {
        const Clock::time_point start = Clock::now();
        const SlowNote note("waiting for the drawing thread");
        finished_.wait(lock, [this] { return sent_.empty() && !drawing_; });
        wait_time_ += seconds_since(start);
    }
    throw_error();
}

void GxThread::work() {
    std::vector<std::uint8_t> stream;
    std::unique_lock lock(mutex_);
    while (true) {
        sent_more_.wait(lock, [this] { return ended_ || !sent_.empty(); });
        if (ended_) return;
        std::swap(stream, sent_);
        drawing_ = true;
        lock.unlock();
        const Clock::time_point start = Clock::now();
        std::exception_ptr error;
        try {
            commands_.read(stream);
        } catch (...) {
            error = std::current_exception();
        }
        stream.clear();
        busy_time_ = busy_time_ + seconds_since(start);
        lock.lock();
        drawing_ = false;
        if (error) error_ = error;
        if (sent_.empty()) finished_.notify_one();
    }
}

}  // namespace purple
