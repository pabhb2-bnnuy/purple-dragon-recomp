#pragma once

#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <vector>

#include "formats/gamecube_disc.h"
#include "runtime/machine.h"
#include "runtime/threads.h"
#include "saves/memory_card.h"
#include "sound/mixer.h"

namespace purple {

struct PadState {
    bool connected = false;
    std::uint16_t buttons = 0;  // the console's own bits, see pad.cpp
    std::int8_t stick_x = 0, stick_y = 0, camera_x = 0, camera_y = 0;
    std::uint8_t left = 0, right = 0;
};

// Stands in for the GameCube's own libraries: threads, time, disc, video, sound memory, memory
// cards and controllers. The game's code calls these functions by name and never notices.
class Console {
public:
    static constexpr std::uint64_t kTicksPerSecond = 162'000'000 / 4;

    explicit Console(const std::filesystem::path& disc_image);
    ~Console();

    // Plays until the game ends, or until `stop` is called.
    void run();
    // Ends the game from one of the callbacks below.
    void stop();

    // Called about 60 times a second, whatever the game is doing.
    std::function<void()> on_retrace;
    std::function<PadState(int)> read_pad;
    // Called every 5 ms with the sound for the next 5: left and right in turns, and how many of
    // each go in a second.
    std::function<void(std::span<const std::int16_t>, int)> on_sound;
    // The game's own messages for its developers.
    std::function<void(const std::string&)> on_message;

    [[nodiscard]] Machine& machine() { return *machine_; }
    [[nodiscard]] Threads& threads() { return *threads_; }
    [[nodiscard]] Mixer& mixer() { return *mixer_; }
    [[nodiscard]] const GameCubeDisc& disc() const { return disc_; }
    [[nodiscard]] std::uint64_t ticks() const;  // the console's clock, which starts in 2000
    // Both since `run`, by that clock.
    [[nodiscard]] double seconds() const;
    [[nodiscard]] std::uint64_t nanoseconds() const;
    // For the thread of the game that is running. Others run meanwhile, and at least for a moment
    // even if it is already that time.
    void sleep_until(std::uint64_t nanoseconds);
    // Makes that clock faster, to test without waiting. Set it before `run`.
    int speed = 1;
    // Only lets it go on while the game waits, so that every frame takes the same however slow or
    // fast the PC is. Also for tests, and to set before `run`.
    bool even = false;
    // Seconds on the wall that the game has spent with nothing to do.
    mutable double idle_time = 0;
    // Time that the game must not notice, such as when a test has stopped it.
    void skip(std::chrono::nanoseconds time) { start_ += static_cast<std::uint64_t>(time.count()); }
    [[nodiscard]] std::uint32_t retraces() const { return retraces_; }

    // Runs a function of the game as an interrupt, soon.
    void interrupt(std::uint32_t function, std::initializer_list<std::uint32_t> arguments);
    // To call functions of the game from the callbacks above.
    [[nodiscard]] Cpu interrupt_cpu() const { return interrupt_cpu_; }
    void message(const std::string& text);

    static Console& current();

    // State behind the functions, by library.
    struct {
        std::uint32_t arena_low = 0, arena_high = 0;
    } os;
    struct {
        std::uint32_t before_retrace = 0, after_retrace = 0;  // the game's callbacks
        bool black = true;
    } video;
    struct {
        std::uint32_t draw_done = 0, draw_sync = 0;  // the game's callbacks
        std::function<void()> finish;  // waits until everything has been drawn
    } graphics;
    struct {
        std::uint32_t address = 0, size = 0;  // what to play next
        std::uint32_t next_wanted = 0;        // the game's callback
        int rate = 32000;
        bool playing = false;
    } sound;
    std::vector<std::uint8_t> sound_memory;
    // What is in the first slot, if anything. The second one is always empty.
    std::unique_ptr<MemoryCard> card;
    std::array<std::uint32_t, 2> card_results{};

private:
    static constexpr std::uint64_t kNever = ~std::uint64_t{0};
    void check_interrupts();
    void call_interrupt(std::uint32_t function, std::span<const std::uint32_t> arguments);
    void call_pending();
    void play_sound();
    void wait_for_interrupt() const;

    GameCubeDisc disc_;
    std::unique_ptr<Machine> machine_;
    std::unique_ptr<Threads> threads_;
    std::unique_ptr<Mixer> mixer_;
    std::uint64_t start_ = 0, start_ticks_ = 0;
    mutable std::uint64_t even_ticks_ = 0;
    std::uint64_t next_retrace_ = 0, next_sound_ = 0;
    std::uint64_t wake_at_ = kNever;
    std::uint32_t retraces_ = 0;
    struct Pending {
        std::uint32_t function;
        std::vector<std::uint32_t> arguments;
    };
    std::vector<Pending> pending_;
    std::vector<std::int16_t> samples_;
    Cpu interrupt_cpu_{};
};

// Each installs our version of one or more of the console's libraries.
void install_os(Console& console);
void install_disc(Console& console);
void install_video(Console& console);
void install_graphics(Console& console);
void install_sound(Console& console);
void install_cards(Console& console);
void install_pads(Console& console);
// Functions of the game that we have written again, faster or better.
void install_replacements(Console& console);

inline void nothing(Cpu*) {}
inline void return_zero(Cpu* c) { c->r[3] = 0; }

}  // namespace purple
