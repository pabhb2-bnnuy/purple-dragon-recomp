#include "runtime/threads.h"

#include <stdexcept>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace purple {
namespace {

constexpr std::size_t kHostStack = 8 * 1024 * 1024;  // reserved; only what is used takes memory
constexpr std::uint32_t kMainId = 0x817FFC00;        // above what the game is told it can use
constexpr int kMainPriority = 16;

}  // namespace

struct Threads::Thread {
    std::uint32_t id = 0;
    int priority = 0;  // lower is more important
    int suspended = 0;
    std::uint32_t waiting_for = 0;  // the queue it sleeps in
    bool ended = false;
    bool interrupts = true;
    std::uint64_t last_turn = 0;
    Cpu cpu{};
    std::function<void(Cpu&)> body;
    void* fiber = nullptr;
    Threads* owner = nullptr;

    [[nodiscard]] bool ready() const { return !ended && suspended <= 0 && waiting_for == 0; }
    ~Thread() {
        if (fiber) DeleteFiber(fiber);
    }
};

Threads::Threads(Machine& machine) : machine_(machine) {}
Threads::~Threads() = default;

void __stdcall Threads::enter(void* parameter) {
    auto& thread = *static_cast<Thread*>(parameter);
    Threads& owner = *thread.owner;
    // An exception cannot cross fibers, so it is carried to run_main.
    try {
        thread.body(thread.cpu);
    } catch (...) {
        owner.error_ = std::current_exception();
    }
    thread.ended = true;
    if (owner.error_ || thread.id == kMainId) {
        SwitchToFiber(owner.host_);
    }
    try {
        owner.reschedule(true);
    } catch (...) {
        owner.error_ = std::current_exception();
        SwitchToFiber(owner.host_);
    }
}

void Threads::run_main(std::function<void(Cpu&)> body) {
    host_ = ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    if (!host_) throw std::runtime_error("could not start the game's threads");
    auto main = std::make_unique<Thread>();
    main->id = kMainId;
    main->priority = kMainPriority;
    main->cpu = machine_.make_cpu(machine_.symbol("_stack_addr"));
    main->body = std::move(body);
    main->owner = this;
    main->fiber = CreateFiberEx(0, kHostStack, FIBER_FLAG_FLOAT_SWITCH, enter, main.get());
    if (!main->fiber) throw std::runtime_error("could not start the game's threads");
    current_ = main.get();
    threads_[kMainId] = std::move(main);
    SwitchToFiber(current_->fiber);

    current_ = nullptr;
    threads_.clear();
    ConvertFiberToThread();
    if (error_) std::rethrow_exception(error_);
}

Threads::Thread* Threads::find(std::uint32_t id) {
    const auto it = threads_.find(id);
    return it == threads_.end() ? nullptr : it->second.get();
}

std::uint32_t Threads::current_id() const { return current_->id; }

std::string Threads::describe() const {
    std::string text;
    for (const auto& [id, thread] : threads_) {
        text += thread.get() == current_ ? "* " : "  ";
        text += "thread, priority " + std::to_string(thread->priority);
        if (thread->ended) text += ", ended";
        if (thread->suspended > 0) text += ", suspended";
        if (thread->waiting_for) text += ", waiting for " + machine_.describe_data(thread->waiting_for);
        text += "\n      " + machine_.describe(thread->cpu.lr) + "\n";
        // Each function keeps a link to its caller's part of the stack, and where to return to.
        Cpu cpu = thread->cpu;
        std::uint32_t frame = cpu.r[1];
        for (int depth = 0; depth < 24 && IN_MEMORY(frame, 8); ++depth) {
            const std::uint32_t next = load32(&cpu, frame);
            if (next <= frame || !IN_MEMORY(next, 8)) break;
            text += "      " + machine_.describe(load32(&cpu, next + 4)) + "\n";
            frame = next;
        }
    }
    return text;
}

void Threads::create(std::uint32_t id, std::uint32_t function, std::uint32_t argument,
                     std::uint32_t stack_top, int priority) {
    auto thread = std::make_unique<Thread>();
    thread->id = id;
    thread->priority = priority;
    thread->suspended = 1;
    thread->cpu = machine_.make_cpu(stack_top);
    thread->body = [=](Cpu& cpu) { Machine::call(cpu, function, {argument}); };
    thread->owner = this;
    thread->fiber = CreateFiberEx(0, kHostStack, FIBER_FLAG_FLOAT_SWITCH, enter, thread.get());
    if (!thread->fiber) throw std::runtime_error("could not start one of the game's threads");
    threads_[id] = std::move(thread);
}

// The most important thread that can run; among equals, the one that has waited longest.
Threads::Thread* Threads::best_ready(bool skip_current) {
    Thread* best = nullptr;
    for (const auto& [id, thread] : threads_) {
        if (!thread->ready() || (skip_current && thread.get() == current_)) continue;
        if (!best || thread->priority < best->priority ||
            (thread->priority == best->priority && thread->last_turn < best->last_turn)) {
            best = thread.get();
        }
    }
    return best;
}

void Threads::switch_to(Thread& next) {
    next.last_turn = ++turn_;
    if (&next == current_) return;
    current_ = &next;
    SwitchToFiber(next.fiber);
}

// While it lasts no other thread runs, like on the console.
void Threads::run_interrupts() {
    if (interrupted_) return;
    interrupted_ = true;
    interrupts();
    interrupted_ = false;
}

void Threads::check() {
    if (!current_ || !current_->interrupts || interrupted_) return;
    run_interrupts();
    reschedule(false);
}

bool Threads::enable_interrupts(bool enable) {
    if (!current_) return true;  // a function called directly, by a test
    const bool before = current_->interrupts;
    current_->interrupts = enable;
    return before;
}

void Threads::reschedule(bool give_way) {
    if (interrupted_) return;
    Thread* const self = current_;
    while (true) {
        if (Thread* other = best_ready(true)) {
            const bool must = !self->ready();
            if (must || other->priority < self->priority ||
                (give_way && other->priority == self->priority)) {
                switch_to(*other);
                return;
            }
        }
        if (self->ready()) return;
        idle();
        run_interrupts();
    }
}

void Threads::resume(std::uint32_t id) {
    if (Thread* thread = find(id)) {
        if (thread->suspended > 0) --thread->suspended;
        reschedule(false);
    }
}

void Threads::suspend(std::uint32_t id) {
    if (Thread* thread = find(id)) {
        ++thread->suspended;
        reschedule(false);
    }
}

void Threads::cancel(std::uint32_t id) {
    if (Thread* thread = find(id)) {
        thread->ended = true;
        if (thread == current_) {
            reschedule(true);
        } else {
            threads_.erase(id);
        }
    }
}

void Threads::yield() { reschedule(true); }

void Threads::sleep(std::uint32_t queue) {
    current_->waiting_for = queue;
    reschedule(true);
}

void Threads::wake(std::uint32_t queue) {
    for (const auto& [id, thread] : threads_) {
        if (thread->waiting_for == queue) thread->waiting_for = 0;
    }
    reschedule(false);
}

}  // namespace purple
