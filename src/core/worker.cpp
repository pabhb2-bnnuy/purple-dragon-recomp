#include "core/worker.h"

#include <utility>

namespace purple {

Worker::Worker() : thread_([this] { work(); }) {}

void Worker::stop() {
    {
        const std::scoped_lock lock(mutex_);
        ended_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Worker::add(std::function<void()> job) {
    {
        const std::scoped_lock lock(mutex_);
        jobs_.push_back(std::move(job));
    }
    changed_.notify_all();
}

void Worker::finish() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return jobs_.empty(); });
    if (error_) std::rethrow_exception(std::exchange(error_, nullptr));
}

void Worker::work() {
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [this] { return ended_ || !jobs_.empty(); });
        if (ended_) return;
        const std::function<void()>& job = jobs_.front();  // stays in place while others are added
        lock.unlock();
        std::exception_ptr error;
        try {
            job();
        } catch (...) {
            error = std::current_exception();
        }
        lock.lock();
        jobs_.pop_front();
        if (error && !error_) error_ = error;
        changed_.notify_all();
    }
}

}  // namespace purple
