#include "runtime/console.h"

#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <thread>

#include "formats/ciso.h"

namespace ember {
namespace {

constexpr std::uint64_t kTicksPerSecond = 162'000'000 / 4;
constexpr std::uint64_t kRetraceTicks = kTicksPerSecond * 1001 / 60000;  // 59.94 per second
constexpr std::uint32_t kInterruptStack = 0x817FF000;
constexpr std::uint32_t kReserved = 0x817F0000;  // what lies above is ours

Console* g_console = nullptr;

struct Stopped {};

std::uint64_t host_nanoseconds() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

std::vector<std::uint8_t> read_program(const GameCubeDisc& disc) {
    if (disc.game_id() != "G6SE7D") {
        throw FormatError("this is \"" + disc.title() + "\" (" + disc.game_id() +
                          "). Emberwing needs the USA GameCube version, G6SE7D");
    }
    const DiscFile* file = disc.find("spyro06.elf");
    if (!file) throw FormatError("the disc image has no spyro06.elf");
    return disc.open(*file)->read(0, static_cast<std::size_t>(file->size));
}

}  // namespace

Console& Console::current() { return *g_console; }

Console::Console(const std::filesystem::path& disc_image)
    : disc_(open_disc_image(disc_image)),
      machine_(std::make_unique<Machine>(read_program(disc_))),
      threads_(std::make_unique<Threads>(*machine_)) {
    g_console = this;
    os.arena_low = machine_->symbol("__ArenaLo");
    os.arena_high = kReserved;

    // What the console's start-up leaves in low memory for games to read.
    Cpu cpu = machine_->make_cpu(kInterruptStack);
    disc_.open({"", 0, 32})->read(0, machine_->bytes(0x80000000, 32));
    store32(&cpu, 0x80000028, MEMORY_SIZE);
    store32(&cpu, 0x800000F0, MEMORY_SIZE);
    store32(&cpu, 0x800000F8, 162'000'000);  // bus speed
    store32(&cpu, 0x800000FC, 486'000'000);  // processor speed

    machine_->graphics_queue = [](std::uint32_t, std::uint32_t) {};
    install_os(*this);
    install_disc(*this);
    install_video(*this);
    install_graphics(*this);
    install_sound(*this);
    install_cards(*this);
    install_pads(*this);

    threads_->interrupts = [this] { check_interrupts(); };
    threads_->idle = [this] { wait_for_retrace(); };
    interrupt_cpu_ = cpu;
}

Console::~Console() { g_console = nullptr; }

std::uint64_t Console::ticks() const {
    // Started some time ago, so that nothing in the game sees a clock at zero.
    const std::uint64_t ns = (host_nanoseconds() - start_) * static_cast<std::uint64_t>(speed) + 10'000'000'000;
    return ns / 1000 * 81 / 2 + ns % 1000 * 81 / 2000;  // 40.5 ticks per microsecond
}

double Console::seconds() const { return static_cast<double>(ticks()) / kTicksPerSecond - 10; }

void Console::run() {
    start_ = host_nanoseconds();
    next_retrace_ = ticks() + kRetraceTicks;
    try {
        threads_->run_main([this](Cpu& cpu) {
            Machine::call(cpu, machine_->symbol("__init_cpp"));
            Machine::call(cpu, machine_->symbol("main"), {0, 0});
        });
    } catch (const Stopped&) {
    }
}

void Console::stop() { throw Stopped{}; }

void Console::interrupt(std::uint32_t function, std::initializer_list<std::uint32_t> arguments) {
    if (function != 0) pending_.push_back({function, arguments});
}

void Console::message(const std::string& text) {
    if (on_message) on_message(text);
}

void Console::wait_for_retrace() const {
    // Everything happens in this thread, so nothing can wake the game before then. Windows may
    // wake us more than a millisecond late, so the end of the wait is spent looking at the clock.
    using namespace std::chrono_literals;
    for (std::uint64_t now = ticks(); now < next_retrace_; now = ticks()) {
        const std::chrono::duration<double> left(static_cast<double>(next_retrace_ - now) /
                                                 (static_cast<double>(kTicksPerSecond) * speed));
        if (left > 2ms) {
            std::this_thread::sleep_for(1ms);
        } else {
            std::this_thread::yield();
        }
    }
}

void Console::check_interrupts() {
    const auto call = [this](std::uint32_t function, std::span<const std::uint32_t> arguments) {
        Cpu cpu = interrupt_cpu_;
        for (std::size_t i = 0; i < arguments.size(); ++i) cpu.r[3 + i] = arguments[i];
        call_address(&cpu, function);
    };
    while (!pending_.empty()) {
        const Pending next = std::move(pending_.front());
        pending_.erase(pending_.begin());
        call(next.function, next.arguments);
    }
    if (const std::uint64_t now = ticks(); now >= next_retrace_) {
        // After a long pause, carry on from now instead of catching up.
        next_retrace_ = std::max(next_retrace_ + kRetraceTicks, now);
        ++retraces_;
        if (on_retrace) on_retrace();
        const std::array<std::uint32_t, 1> argument{retraces_};
        if (video.before_retrace) call(video.before_retrace, argument);
        if (video.after_retrace) call(video.after_retrace, argument);
        threads_->wake(machine_->symbol("retraceQueue"));
    }
}

}  // namespace ember
