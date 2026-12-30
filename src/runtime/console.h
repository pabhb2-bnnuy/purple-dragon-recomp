#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "formats/gamecube_disc.h"
#include "runtime/machine.h"
#include "runtime/threads.h"

namespace ember {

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
    explicit Console(const std::filesystem::path& disc_image);
    ~Console();

    // Plays until the game ends, or until `stop` is called.
    void run();
    // Ends the game from one of the callbacks below.
    void stop();

    // Called about 60 times a second, whatever the game is doing.
    std::function<void()> on_retrace;
    std::function<PadState(int)> read_pad;
    // The game's own messages for its developers.
    std::function<void(const std::string&)> on_message;

    [[nodiscard]] Machine& machine() { return *machine_; }
    [[nodiscard]] Threads& threads() { return *threads_; }
    [[nodiscard]] const GameCubeDisc& disc() const { return disc_; }
    [[nodiscard]] std::uint64_t ticks() const;  // the console's clock
    [[nodiscard]] double seconds() const;       // since `run`, by that clock
    // Makes that clock faster, to test without waiting. Set it before `run`.
    int speed = 1;
    [[nodiscard]] std::uint32_t retraces() const { return retraces_; }

    // Runs a function of the game as an interrupt, soon.
    void interrupt(std::uint32_t function, std::initializer_list<std::uint32_t> arguments);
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
    } graphics;
    std::vector<std::uint8_t> sound_memory;

private:
    void check_interrupts();
    void wait_for_retrace() const;

    GameCubeDisc disc_;
    std::unique_ptr<Machine> machine_;
    std::unique_ptr<Threads> threads_;
    std::uint64_t start_ = 0;
    std::uint64_t next_retrace_ = 0;
    std::uint32_t retraces_ = 0;
    struct Pending {
        std::uint32_t function;
        std::vector<std::uint32_t> arguments;
    };
    std::vector<Pending> pending_;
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

inline void nothing(Cpu*) {}
inline void return_zero(Cpu* c) { c->r[3] = 0; }

}  // namespace ember
