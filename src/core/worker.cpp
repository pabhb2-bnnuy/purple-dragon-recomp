#include "core/worker.h"

#include <utility>

namespace ember {

Worker::Worker() : thread_([this] { work(); }) {}

Worker::~Worker() {
    {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return !job_; });
        ended_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

void Worker::wait(std::unique_lock<std::mutex>& lock) {
    changed_.wait(lock, [this] { return !job_; });
    if (error_) std::rethrow_exception(std::exchange(error_, nullptr));
}

void Worker::start(std::function<void()> job) {
    {
        std::unique_lock lock(mutex_);
        wait(lock);
        job_ = std::move(job);
    }
    changed_.notify_all();
}

void Worker::finish() {
    std::unique_lock lock(mutex_);
    wait(lock);
}

void Worker::work() {
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [this] { return ended_ || job_; });
        if (ended_) return;
        lock.unlock();
        std::exception_ptr error;
        try {
            job_();
        } catch (...) {
            error = std::current_exception();
        }
        lock.lock();
        job_ = nullptr;
        error_ = error;
        changed_.notify_all();
    }
}

}  // namespace ember
