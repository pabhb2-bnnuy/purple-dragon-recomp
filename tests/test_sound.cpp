// The stand-in for the console's sound chip, fed by hand like the console's library would.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <vector>

#include "check.h"
#include "sound/mixer.h"

using namespace purple;

namespace {

constexpr std::uint32_t kList = 0x100, kStudio = 0x200, kVoice = 0x400, kSurround = 0x1000,
                        kStereo = 0x2000, kEffect = 0x3000;

struct Chip {
    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x8000);
    std::vector<std::uint8_t> sounds = std::vector<std::uint8_t>(0x1000);
    Mixer mixer{memory, sounds};

    void put(std::uint32_t at, std::uint32_t value) {
        memory[at] = static_cast<std::uint8_t>(value >> 8);
        memory[at + 1] = static_cast<std::uint8_t>(value);
    }
    [[nodiscard]] int get(std::uint32_t at) const {
        return static_cast<std::int16_t>(memory[at] << 8 | memory[at + 1]);
    }
    void voice(std::uint32_t word, std::uint32_t value) { put(kVoice + word * 2, value); }
    [[nodiscard]] int voice(std::uint32_t word) const { return get(kVoice + word * 2); }
    void sample(std::uint32_t index, int value) {
        sounds[index * 2] = static_cast<std::uint8_t>(value >> 8);
        sounds[index * 2 + 1] = static_cast<std::uint8_t>(value);
    }
    [[nodiscard]] int left(std::uint32_t i) const { return get(kStereo + i * 4 + 2); }
    [[nodiscard]] int right(std::uint32_t i) const { return get(kStereo + i * 4); }

    // A voice at full volume on the left, and half on the right, that plays 16-bit samples.
    Chip() {
        voice(4, 2);        // as it is, without changing its speed
        voice(6, 0x3);      // left and right
        voice(7, 1);        // playing
        voice(9, 0x8000);   // left
        voice(11, 0x4000);  // right
        voice(50, 0x8000);  // envelope
        voice(56, 0x0A);
        voice(60, 0x7FF);
    }
    void play(std::initializer_list<std::uint32_t> before_output = {}) {
        std::uint32_t at = kList;
        const auto add = [&](std::initializer_list<std::uint32_t> words) {
            for (const std::uint32_t word : words) put(at, word), at += 2;
        };
        add({0, 0, kStudio, 2, 0x8000, kVoice, 3});
        add(before_output);
        add({0xE, 0, kSurround, 0, kStereo, 0xF});
        mixer.run(0x80000000 | kList);
    }
};

void plays_a_voice() {
    Chip chip;
    for (std::uint32_t i = 0; i < 0x800; ++i) chip.sample(i, static_cast<int>(i) * 10);
    chip.play();
    CHECK(chip.left(0) == 0 && chip.left(100) == 1000 && chip.left(159) == 1590);
    CHECK(chip.right(100) == 500);
    CHECK(chip.voice(62) == 160);   // where it goes on
    CHECK(chip.voice(41) == 1590);  // the last sample, to fade from if it stops
    CHECK(chip.mixer.voices() == 1);
    chip.play();
    CHECK(chip.left(0) == 1600);
}

void stops_or_repeats_at_the_end() {
    Chip chip;
    for (std::uint32_t i = 0; i < 100; ++i) chip.sample(i, 100 + static_cast<int>(i));
    chip.voice(60, 9);
    chip.play();
    CHECK(chip.left(9) == 109 && chip.left(10) == 0);  // the last sample is part of the sound
    CHECK(chip.voice(7) == 0);

    chip.voice(7, 1);
    chip.voice(55, 1);  // now it goes back to the sixth sample
    chip.voice(58, 5);
    chip.voice(62, 0);
    chip.play();
    CHECK(chip.left(9) == 109 && chip.left(10) == 105 && chip.left(15) == 105);
    CHECK(chip.voice(7) == 1);
}

void changes_speed_and_volume() {
    Chip chip;
    for (std::uint32_t i = 0; i < 0x800; ++i) chip.sample(i, static_cast<int>(i) * 8);
    chip.voice(4, 1);
    chip.voice(83, 1);  // one and a half samples at a time
    chip.voice(84, 0x8000);
    chip.play();
    CHECK(chip.left(101) - chip.left(100) == 12);
    chip.voice(4, 0);  // the smooth way follows a straight line too
    chip.play();
    CHECK(std::abs(chip.left(101) - chip.left(100) - 12) <= 1);

    Chip fading;
    for (std::uint32_t i = 0; i < 0x800; ++i) fading.sample(i, 16384);
    fading.voice(6, 0xB);
    fading.voice(10, 0xFF38);  // -200 each sample
    fading.play();
    CHECK(fading.left(0) == 16384 && fading.left(1) == 16284);
    CHECK((fading.voice(9) & 0xFFFF) == 0x8000 - 160 * 200);
}

void decodes_adpcm() {
    Chip chip;
    chip.voice(56, 0);
    chip.voice(62, 2);
    chip.voice(60, 0xFFF);
    chip.voice(65, 2048);  // the second pair of factors: the same as the last sample
    // Two blocks: +1 at a scale of 16 each time, and then +2 at a scale of 1.
    chip.sounds[0] = 0x14;
    std::fill_n(chip.sounds.begin() + 1, 7, std::uint8_t{0x11});
    chip.sounds[8] = 0x10;
    std::fill_n(chip.sounds.begin() + 9, 7, std::uint8_t{0x22});
    chip.voice(80, 0x14);
    chip.play();
    CHECK(chip.left(0) == 16 && chip.left(13) == 14 * 16);
    CHECK(chip.left(14) == 14 * 16 + 2 && chip.left(27) == 14 * 16 + 28);
}

void fades_what_stopped() {
    Chip chip;
    chip.voice(7, 0);
    chip.put(kStudio + 2, 1600);
    chip.put(kStudio + 4, 0xFFF6);  // -10 each sample
    chip.play();
    CHECK(chip.left(0) == 1600 && chip.left(159) == 10 && chip.right(0) == 0);
    CHECK(chip.mixer.voices() == 0);
}

void sends_to_effects() {
    Chip chip;
    for (std::uint32_t i = 0; i < 0x800; ++i) chip.sample(i, 1000);
    chip.voice(6, 0x10);  // only to the first effect
    chip.voice(13, 0x8000);
    chip.put(kEffect + 0x780 + 2, 77);  // what the effect gives back
    chip.play({4, 0, kEffect, 0, kEffect + 0x780});
    CHECK(chip.get(kEffect + 2) == 1000);
    CHECK(chip.left(0) == 77 && chip.left(1) == 0);
}

void changes_a_voice_midway() {
    Chip chip;
    for (std::uint32_t i = 0; i < 0x800; ++i) chip.sample(i, 1000);
    chip.voice(34 + 2, 1);  // one change in the third millisecond: stop
    chip.voice(40, 0x4000);
    chip.put(0x4000, 7);
    chip.put(0x4002, 0);
    chip.play();
    CHECK(chip.left(63) == 1000 && chip.left(64) == 0);
}

void refuses_nonsense() {
    Chip chip;
    chip.put(kList, 0x77);
    CHECK_THROWS(chip.mixer.run(kList), std::runtime_error);
    CHECK_THROWS(chip.mixer.run(0x7FFF), std::runtime_error);
}

}  // namespace

int main() {
    plays_a_voice();
    stops_or_repeats_at_the_end();
    changes_speed_and_volume();
    decodes_adpcm();
    fades_what_stopped();
    sends_to_effects();
    changes_a_voice_midway();
    refuses_nonsense();
    return check::finish();
}
