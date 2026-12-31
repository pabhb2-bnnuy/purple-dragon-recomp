#include "app/speaker.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace purple {
namespace {

// How far behind the game the sound is. Less, and a slow frame would leave a gap.
constexpr double kWaiting = 0.045;
constexpr int kChannels = 2;
constexpr int kFrame = kChannels * sizeof(std::int16_t);

}  // namespace

void Speaker::open() {
    const SDL_AudioSpec spec{SDL_AUDIO_S16, kChannels, 32000};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        std::printf("no sound: %s\n", SDL_GetError());
        return;
    }
    rate_ = spec.freq;
    SDL_ResumeAudioStreamDevice(stream_);
}

void Speaker::record(const std::string& path) {
    file_ = std::fopen(path.c_str(), "wb");
    if (!file_) throw std::runtime_error("cannot write " + path);
    write_header();
}

Speaker::~Speaker() {
    SDL_DestroyAudioStream(stream_);
    if (file_) {
        std::rewind(file_);
        write_header();
        std::fclose(file_);
    }
}

void Speaker::play(std::span<const std::int16_t> samples, int rate) {
    if (file_) {
        rate_ = rate;
        written_ += static_cast<std::uint32_t>(std::fwrite(samples.data(), 2, samples.size(), file_) * 2);
    }
    if (!stream_) return;
    if (rate != rate_) {
        rate_ = rate;
        const SDL_AudioSpec spec{SDL_AUDIO_S16, kChannels, rate};
        SDL_SetAudioStreamFormat(stream_, &spec, nullptr);
    }
    const double now = static_cast<double>(SDL_GetAudioStreamQueued(stream_)) / kFrame / rate;
    if (now > 0.25) {
        // The computer's sound stopped for a while. Being late from now on would be worse.
        SDL_ClearAudioStream(stream_);
    } else if (now == 0) {
        const std::vector<std::int16_t> silence(static_cast<std::size_t>(kWaiting * rate) * kChannels);
        SDL_PutAudioStreamData(stream_, silence.data(), static_cast<int>(silence.size() * 2));
        waiting_ = kWaiting;
        ++gaps_;
    }
    // After a pause, such as when the game loads, the sound may be late. Nobody misses some silence.
    const bool silent = std::ranges::all_of(samples, [](std::int16_t s) { return s >= -4 && s <= 4; });
    if (silent && now > kWaiting * 1.5) {
        waiting_ = std::min(waiting_, now);
        return;
    }
    SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(samples.size_bytes()));
    // The game's clock and the sound card's are never exactly equal. Following it by less than one
    // part in two hundred keeps them together, and nobody can hear it. When it is quite late, a
    // quarter of a semitone for a few seconds is better than sound that does not match the picture.
    waiting_ += (now - waiting_) * 0.01;
    const double late = waiting_ - kWaiting;
    const double follow = late > 0.03 ? 0.015 : std::clamp(late * 0.1, -0.004, 0.004);
    SDL_SetAudioStreamFrequencyRatio(stream_, static_cast<float>(1 + follow));
}

void Speaker::write_header() {
    std::vector<std::uint8_t> header;
    const auto text = [&](const char* t) { header.insert(header.end(), t, t + 4); };
    const auto number = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) header.push_back(static_cast<std::uint8_t>(value >> i * 8));
    };
    const auto rate = static_cast<std::uint32_t>(rate_);
    text("RIFF"), number(36 + written_, 4), text("WAVE");
    text("fmt "), number(16, 4), number(1, 2), number(kChannels, 2);
    number(rate, 4), number(rate * kFrame, 4), number(kFrame, 2), number(16, 2);
    text("data"), number(written_, 4);
    std::fwrite(header.data(), 1, header.size(), file_);
}

}  // namespace purple
