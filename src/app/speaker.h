#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <cstdio>
#include <span>
#include <string>

namespace purple {

// Plays the game's sound on the PC, or writes it to a .wav file.
class Speaker {
public:
    // Without a device the game carries on in silence.
    void open();
    void record(const std::string& path);
    ~Speaker();

    // Left and right in turns.
    void play(std::span<const std::int16_t> samples, int rate);

    // How far behind the game the sound is, in seconds, and how many times it ran out.
    [[nodiscard]] double delay() const { return waiting_; }
    [[nodiscard]] int gaps() const { return gaps_; }

private:
    void write_header();

    SDL_AudioStream* stream_ = nullptr;
    std::FILE* file_ = nullptr;
    std::uint32_t written_ = 0;
    int rate_ = 0;
    int gaps_ = -1;  // it always starts with nothing to play
    double waiting_ = 0;
};

}  // namespace purple
