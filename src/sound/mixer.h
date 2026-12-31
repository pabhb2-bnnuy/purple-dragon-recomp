#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace purple {

// Stands in for the console's sound chip. Every 5 ms the console's sound library leaves a list of
// commands in memory: which voices are playing, what to do with their sound and where to put the
// result. This runs that list.
class Mixer {
public:
    static constexpr std::size_t kSamples = 160;  // in 5 ms, at 32000 a second

    // The console's main memory, and the separate one where it keeps its sounds.
    Mixer(std::span<std::uint8_t> memory, std::span<const std::uint8_t> sounds)
        : memory_(memory), sounds_(sounds) {}

    void run(std::uint32_t command_list);

    // Voices that sounded in the last 5 ms.
    [[nodiscard]] int voices() const { return voices_; }

private:
    using Buffer = std::array<std::int32_t, kSamples>;
    // The voices are added up in three groups, each with its own left, right and surround. The
    // game puts its effects (echo and so on) on the last two.
    enum Bus { kMain = 0, kAuxA = 3, kAuxB = 6, kBusCount = 9 };

    std::uint8_t* at(std::uint32_t address, std::size_t size);
    void read(std::uint32_t address, Buffer& out);
    void write(std::uint32_t address, const Buffer& in);

    void start(std::uint32_t studio);
    void play_voices(std::uint32_t first);
    void play_voice(std::uint8_t* voice, std::size_t from, std::size_t count);
    void use_effect(Bus bus, std::uint32_t send, std::uint32_t receive);
    void output(std::uint32_t surround, std::uint32_t stereo);

    std::span<std::uint8_t> memory_;
    std::span<const std::uint8_t> sounds_;
    std::array<Buffer, kBusCount> buses_{};
    int voices_ = 0;
};

}  // namespace purple
