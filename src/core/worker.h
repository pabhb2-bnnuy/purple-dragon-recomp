#pragma once

#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>

namespace ember {

// Does one thing at a time in another thread.
class Worker {
public:
    Worker();
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    // Waits for the job before to end. Both throw if that one did.
    void start(std::function<void()> job);
    void finish();

private:
    void work();
    void wait(std::unique_lock<std::mutex>& lock);

    std::mutex mutex_;
    std::condition_variable changed_;
    std::function<void()> job_;  // empty when there is nothing to do
    std::exception_ptr error_;
    bool ended_ = false;
    std::thread thread_;  // the last one, so that it starts when the rest is ready
};

}  // namespace ember
