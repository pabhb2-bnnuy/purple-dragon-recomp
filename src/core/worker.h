#pragma once

#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>

namespace purple {

// Does things in another thread, one after another.
class Worker {
public:
    Worker();
    ~Worker() { stop(); }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void add(std::function<void()> job);
    // Waits for the job it is doing and forgets the others. There can be no more after this.
    void stop();
    // Waits until there is nothing left to do. Throws what the first job that failed threw.
    void finish();

private:
    void work();

    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::function<void()>> jobs_;  // the first one is being done
    std::exception_ptr error_;
    bool ended_ = false;
    std::thread thread_;  // the last one, so that it starts when the rest is ready
};

}  // namespace purple
