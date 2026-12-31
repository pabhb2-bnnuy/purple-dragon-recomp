#include "runtime/console.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <stdexcept>

#include "core/precise_sleep.h"
#include "formats/ciso.h"

namespace purple {
namespace {

constexpr std::uint64_t kRetraceTicks = Console::kTicksPerSecond * 1001 / 60000;  // 59.94 per second
constexpr std::uint32_t kInterruptStack = 0x817FF000;
constexpr std::uint32_t kReserved = 0x817F0000;  // what lies above is ours

// What a thread waits for in `sleep_until`. Any number does if the game does not use it.
constexpr std::uint32_t kMoment = 1;

Console* g_console = nullptr;

struct Stopped {};

std::uint64_t host_nanoseconds() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

// By the clock on the wall, like the console's: the game writes it in saved games.
std::int64_t seconds_since_2000() {
    using namespace std::chrono;
    const auto now = floor<std::chrono::seconds>(system_clock::now());
    const auto local = current_zone()->to_local(now).time_since_epoch();
    return (local - local_days{year{2000} / 1 / 1}.time_since_epoch()).count();
}

std::vector<std::uint8_t> read_program(const GameCubeDisc& disc) {
    if (disc.game_id() != "G6SE7D") {
        throw FormatError("this is \"" + disc.title() + "\" (" + disc.game_id() +
                          "). Purple Dragon Recomp needs the USA GameCube version, G6SE7D");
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

    install_os(*this);
    install_disc(*this);
    install_video(*this);
    install_graphics(*this);
    install_sound(*this);
    mixer_ = std::make_unique<Mixer>(std::span(machine_->memory(), MEMORY_SIZE), sound_memory);
    install_cards(*this);
    install_pads(*this);
    install_replacements(*this);

    threads_->interrupts = [this] { check_interrupts(); };
    machine_->waiting = [this] { threads_->check(); };
    threads_->idle = [this] { wait_for_interrupt(); };
    interrupt_cpu_ = cpu;
}

Console::~Console() { g_console = nullptr; }

std::uint64_t Console::ticks() const {
    // A microsecond more each time, for loops that wait for a moment to come.
    if (even) return start_ticks_ + (even_ticks_ += kTicksPerSecond / 1'000'000);
    const std::uint64_t ns = (host_nanoseconds() - start_) * static_cast<std::uint64_t>(speed);
    return start_ticks_ + ns / 1000 * 81 / 2 + ns % 1000 * 81 / 2000;  // 40.5 in a microsecond
}

double Console::seconds() const {
    // Those who ask only to tell the time must not change it, or tests would not repeat.
    const std::uint64_t time = even ? even_ticks_ : ticks() - start_ticks_;
    return static_cast<double>(time) / static_cast<double>(kTicksPerSecond);
}

std::uint64_t Console::nanoseconds() const { return (ticks() - start_ticks_) * 2000 / 81; }

void Console::sleep_until(std::uint64_t nanoseconds) {
    wake_at_ = start_ticks_ + (nanoseconds * 81 + 1999) / 2000;
    while (wake_at_ != kNever) threads_->sleep(kMoment);
}

void Console::run() {
    start_ = host_nanoseconds();
    // The game's luck depends on the date, so in tests it is always the same: 2 January 2026.
    const std::int64_t date = even ? 820'600'000 : seconds_since_2000();
    start_ticks_ = static_cast<std::uint64_t>(date) * kTicksPerSecond;
    next_retrace_ = ticks() + kRetraceTicks;
    next_sound_ = ticks();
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

void Console::wait_for_interrupt() const {
    // Everything happens in this thread, so nothing can wake the game before then.
    const std::uint64_t event = sound.playing ? std::min(next_retrace_, next_sound_) : next_retrace_;
    const std::uint64_t next = std::min(event, wake_at_);
    if (even) even_ticks_ = std::max(even_ticks_, next - start_ticks_);
    const std::uint64_t from = host_nanoseconds();
    for (std::uint64_t now = ticks(); now < next; now = ticks()) {
        precise_sleep((next - now) * 2000 / 81 / static_cast<std::uint64_t>(speed) + 1);
    }
    idle_time += static_cast<double>(host_nanoseconds() - from) / 1e9;
}

void Console::call_interrupt(std::uint32_t function, std::span<const std::uint32_t> arguments) {
    Cpu cpu = interrupt_cpu_;
    for (std::size_t i = 0; i < arguments.size(); ++i) cpu.r[3 + i] = arguments[i];
    call_address(&cpu, function);
}

void Console::call_pending() {
    while (!pending_.empty()) {
        const Pending next = std::move(pending_.front());
        pending_.erase(pending_.begin());
        call_interrupt(next.function, next.arguments);
    }
}

void Console::play_sound() {
    const std::uint8_t* from = machine_->bytes(sound.address, sound.size).data();
    const std::uint32_t count = from ? sound.size / 4 : 160;
    samples_.assign(std::size_t{count} * 2, 0);
    for (std::size_t i = 0; from && i < count; ++i, from += 4) {
        samples_[i * 2] = static_cast<std::int16_t>(from[2] << 8 | from[3]);
        samples_[i * 2 + 1] = static_cast<std::int16_t>(from[0] << 8 | from[1]);  // the right one
    }
    if (on_sound) on_sound(samples_, sound.rate);
    next_sound_ += kTicksPerSecond * std::max(count, 1u) / static_cast<std::uint32_t>(sound.rate);
    if (sound.next_wanted) call_interrupt(sound.next_wanted, {});
}

void Console::check_interrupts() {
    call_pending();
    const std::uint64_t now = ticks();
    if (sound.playing) {
        // After a long pause, carry on from now instead of catching up.
        if (now > next_sound_ + kTicksPerSecond / 5) next_sound_ = now;
        while (sound.playing && now >= next_sound_) {
            play_sound();
            call_pending();
        }
    } else {
        next_sound_ = now;
    }
    if (now >= next_retrace_) {
        next_retrace_ = std::max(next_retrace_ + kRetraceTicks, now);
        ++retraces_;
        if (on_retrace) on_retrace();
        const std::array<std::uint32_t, 1> argument{retraces_};
        if (video.before_retrace) call_interrupt(video.before_retrace, argument);
        if (video.after_retrace) call_interrupt(video.after_retrace, argument);
        threads_->wake(machine_->symbol("retraceQueue"));
    }
    if (now >= wake_at_) {
        wake_at_ = kNever;
        threads_->wake(kMoment);
    }
}

}  // namespace purple
