#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "runtime/machine.h"

namespace purple {

// Runs the game's threads. As on the console, which has one processor, only one runs at a time and
// it keeps running until it waits or wakes up a more important one. So there are no data races.
class Threads {
public:
    explicit Threads(Machine& machine);
    ~Threads();
    Threads(const Threads&) = delete;
    Threads& operator=(const Threads&) = delete;

    // Runs `body` as the game's main thread. Returns when it ends, and throws what it throws.
    void run_main(std::function<void(Cpu&)> body);

    // What the console's OS functions need. Threads are known by the address of their OSThread.
    void create(std::uint32_t id, std::uint32_t function, std::uint32_t argument,
                std::uint32_t stack_top, int priority);
    void resume(std::uint32_t id);
    void suspend(std::uint32_t id);
    void cancel(std::uint32_t id);
    void yield();
    void sleep(std::uint32_t queue);
    void wake(std::uint32_t queue);
    [[nodiscard]] std::uint32_t current_id() const;

    // What each thread is doing, for finding out why the game stopped.
    [[nodiscard]] std::string describe() const;

    // The console interrupts the game to tell it things, such as that a picture was shown. Here
    // that happens when the game calls `check`, unless it has turned interrupts off.
    std::function<void()> interrupts;
    void check();
    // Returns how it was before.
    bool enable_interrupts(bool enable);
    // Called when every thread is waiting. Should sleep until something may have changed.
    std::function<void()> idle;

private:
    struct Thread;
    static void __stdcall enter(void* parameter);
    void switch_to(Thread& next);
    void run_interrupts();
    void reschedule(bool give_way);
    Thread* find(std::uint32_t id);
    Thread* best_ready(bool skip_current);

    Machine& machine_;
    std::map<std::uint32_t, std::unique_ptr<Thread>> threads_;
    Thread* current_ = nullptr;
    void* host_ = nullptr;
    std::uint64_t turn_ = 0;
    std::exception_ptr error_;
    bool interrupted_ = false;
};

}  // namespace purple
