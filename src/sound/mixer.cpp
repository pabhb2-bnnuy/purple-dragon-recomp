#include "sound/mixer.h"

#include <algorithm>
#include <stdexcept>

namespace purple {
namespace {

std::uint16_t get16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] << 8 | p[1]); }
void put16(std::uint8_t* p, std::int32_t value) {
    p[0] = static_cast<std::uint8_t>(value >> 8);
    p[1] = static_cast<std::uint8_t>(value);
}
std::int32_t clamp16(std::int64_t value) {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(value, -32768, 32767));
}

// Where the sound library keeps each thing about a voice, counted in 16-bit words.
namespace field {
enum : std::size_t {
    kNext = 0,       // address of the next voice
    kSourceType = 4,  // how to change its speed, see `Resampling`
    kRouting = 6,     // which buses it goes to
    kPlaying = 7,
    kStreamed = 8,
    kVolumes = 9,  // nine pairs: volume, and its change with every sample
    kDelay = 27,   // on, address, left, right, left target, right target
    kUpdates = 34,  // changes to make in each of the 5 ms, then the address of the changes
    kLast = 41,     // the last sample given to each bus, to avoid clicks when it stops
    kEnvelope = 50,  // volume and its change
    kLoops = 55,
    kFormat = 56,
    kLoopAt = 57,
    kEndAt = 59,
    kCurrent = 61,
    kCoefficients = 63,
    kPredictor = 80,
    kHistory = 81,  // two samples
    kSpeed = 83,    // 16.16
    kFraction = 85,
    kRecent = 86,  // four samples
    kLoopPredictor = 90,
    kLoopHistory = 91,
    kLowPass = 93,  // on, last output, two factors
    kWords = 97,
};
}

enum Resampling { kSmooth = 0, kLinear = 1, kNone = 2 };
enum Format { kAdpcm = 0x00, kPcm16 = 0x0A, kPcm8 = 0x19 };

constexpr std::size_t kSamplesPerMs = 32;

// One voice's sound: reads it from the console's sound memory as it plays.
class Source {
public:
    Source(std::uint8_t* voice, std::span<const std::uint8_t> sounds)
        : voice_(voice), sounds_(sounds) {
        format_ = word(field::kFormat);
        current_ = pair(field::kCurrent);
        end_ = pair(field::kEndAt);
        predictor_ = word(field::kPredictor);
        previous_ = {signed_word(field::kHistory), signed_word(field::kHistory + 1)};
    }
    ~Source() {
        put16(voice_ + field::kCurrent * 2, static_cast<std::int32_t>(current_ >> 16));
        put16(voice_ + field::kCurrent * 2 + 2, static_cast<std::int32_t>(current_));
        put16(voice_ + field::kPredictor * 2, predictor_);
        put16(voice_ + field::kHistory * 2, previous_[0]);
        put16(voice_ + field::kHistory * 2 + 2, previous_[1]);
        if (ended_) put16(voice_ + field::kPlaying * 2, 0);
    }
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;

    std::int32_t next() {
        if (ended_) return 0;
        std::int32_t sample = 0;
        switch (format_) {
            case kPcm16:
                sample = static_cast<std::int16_t>(byte(current_ * 2) << 8 | byte(current_ * 2 + 1));
                break;
            case kPcm8: sample = static_cast<std::int8_t>(byte(current_)) * 256; break;
            default: sample = next_adpcm(); break;
        }
        // The end can also be the header of a block of ADPCM, which is never played.
        const bool in_header = format_ == kAdpcm && (end_ & 15) < 2;
        if (current_ == end_ || (++current_ == end_ && in_header)) finish();
        return sample;
    }

private:
    [[nodiscard]] std::uint16_t word(std::size_t i) const { return get16(voice_ + i * 2); }
    [[nodiscard]] std::int32_t signed_word(std::size_t i) const {
        return static_cast<std::int16_t>(word(i));
    }
    [[nodiscard]] std::uint32_t pair(std::size_t i) const {
        return static_cast<std::uint32_t>(word(i)) << 16 | word(i + 1);
    }
    [[nodiscard]] std::uint8_t byte(std::uint32_t address) const {
        return address < sounds_.size() ? sounds_[address] : 0;
    }

    // Blocks of 8 bytes: one says how to predict each sample from the last two, and the other
    // seven hold 14 corrections of four bits.
    std::int32_t next_adpcm() {
        if ((current_ & 15) == 0) {
            predictor_ = byte(current_ >> 1);
            current_ += 2;
        }
        const std::uint8_t both = byte(current_ >> 1);
        const std::int32_t correction = static_cast<std::int8_t>(current_ & 1 ? both << 4 : both) >> 4;
        const std::size_t factors = field::kCoefficients + static_cast<std::size_t>(predictor_ >> 4 & 7) * 2;
        const std::int64_t predicted = std::int64_t{signed_word(factors)} * previous_[0] +
                                       std::int64_t{signed_word(factors + 1)} * previous_[1];
        const std::int64_t scaled = std::int64_t{correction} << (predictor_ & 15);
        const std::int32_t sample = clamp16(scaled + ((1024 + predicted) >> 11));
        previous_ = {sample, previous_[0]};
        return sample;
    }

    void finish() {
        if (word(field::kLoops) == 0) {
            ended_ = true;
            return;
        }
        current_ = pair(field::kLoopAt);
        predictor_ = word(field::kLoopPredictor);
        // Streamed sound goes on with new sound instead of going back to the old one.
        if (word(field::kStreamed) == 0) {
            previous_ = {signed_word(field::kLoopHistory), signed_word(field::kLoopHistory + 1)};
        }
    }

    std::uint8_t* voice_;
    std::span<const std::uint8_t> sounds_;
    std::uint32_t current_ = 0, end_ = 0;
    std::array<std::int32_t, 2> previous_{};
    int format_ = 0;
    std::uint16_t predictor_ = 0;
    bool ended_ = false;
};

// The curve through four samples, between the two in the middle.
std::int32_t smooth(const std::array<std::int32_t, 4>& s, std::uint32_t fraction) {
    const float t = static_cast<float>(fraction) / 65536;
    const auto a = static_cast<float>(s[0]), b = static_cast<float>(s[1]);
    const auto c = static_cast<float>(s[2]), d = static_cast<float>(s[3]);
    const float value = b + t / 2 * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
    return clamp16(static_cast<std::int64_t>(value));
}

}  // namespace

std::uint8_t* Mixer::at(std::uint32_t address, std::size_t size) {
    address &= 0x3FFFFFFF;
    if (address > memory_.size() || size > memory_.size() - address) {
        throw std::runtime_error("the game's sound uses an address that does not exist");
    }
    return memory_.data() + address;
}

void Mixer::read(std::uint32_t address, Buffer& out) {
    const std::uint8_t* from = at(address, sizeof(Buffer));
    for (std::size_t i = 0; i < kSamples; ++i) {
        out[i] = static_cast<std::int32_t>(static_cast<std::uint32_t>(get16(from + i * 4)) << 16 |
                                           get16(from + i * 4 + 2));
    }
}

void Mixer::write(std::uint32_t address, const Buffer& in) {
    std::uint8_t* to = at(address, sizeof(Buffer));
    for (std::size_t i = 0; i < kSamples; ++i) {
        put16(to + i * 4, in[i] >> 16);
        put16(to + i * 4 + 2, in[i]);
    }
}

void Mixer::run(std::uint32_t command_list) {
    std::uint32_t position = command_list, voices = 0;
    const auto next = [&] {
        const std::uint16_t value = get16(at(position, 2));
        position += 2;
        return value;
    };
    const auto next_address = [&] {
        const std::uint32_t high = next();
        return high << 16 | next();
    };
    voices_ = 0;
    for (;;) {
        switch (const std::uint16_t command = next()) {
            case 0x00: start(next_address()); break;
            case 0x02: voices = next_address(); break;
            case 0x03: play_voices(voices); break;
            case 0x04:
            case 0x05: {
                const std::uint32_t send = next_address();
                use_effect(command == 0x04 ? kAuxA : kAuxB, send, next_address());
                break;
            }
            case 0x07:    // surround sound from the last 5 ms, for two speakers
            case 0x11: {  // the same, but in the way that a surround decoder recognises
                Buffer surround;
                read(next_address(), surround);
                for (std::size_t i = 0; i < kSamples; ++i) {
                    buses_[0][i] += command == 0x07 ? surround[i] : -surround[i];
                    buses_[1][i] += surround[i];
                }
                break;
            }
            case 0x12: position += 8; break;  // lowers the volume when it is too loud
            case 0x0E: {
                const std::uint32_t surround = next_address();
                output(surround, next_address());
                break;
            }
            case 0x0F: return;
            default: {
                throw std::runtime_error("the game gave the sound chip an unknown command, " +
                                         std::to_string(command));
            }
        }
    }
}

// Each bus starts with what is left of voices that stopped suddenly, fading to silence.
void Mixer::start(std::uint32_t studio) {
    const std::uint8_t* from = at(studio, kBusCount * 6);
    for (Buffer& bus : buses_) {
        auto value = static_cast<std::int32_t>(static_cast<std::uint32_t>(get16(from)) << 16 | get16(from + 2));
        const std::int32_t step = static_cast<std::int16_t>(get16(from + 4));
        for (std::int32_t& sample : bus) {
            sample = value;
            if (value != 0) value += step;
        }
        from += 6;
    }
}

void Mixer::play_voices(std::uint32_t first) {
    for (std::uint32_t address = first, count = 0; address != 0 && count < 256; ++count) {
        std::uint8_t* voice = at(address, field::kWords * 2);
        const std::uint8_t* updates = nullptr;
        bool sounded = false;
        for (std::size_t ms = 0; ms < kSamples / kSamplesPerMs; ++ms) {
            const std::size_t changes = get16(voice + (field::kUpdates + ms) * 2);
            if (changes != 0) {
                if (!updates) {
                    const std::uint8_t* where = voice + (field::kUpdates + 5) * 2;
                    updates = at(static_cast<std::uint32_t>(get16(where)) << 16 | get16(where + 2), 256);
                }
                for (std::size_t i = 0; i < std::min<std::size_t>(changes, 64); ++i, updates += 4) {
                    const std::size_t index = get16(updates);
                    if (index < field::kWords) put16(voice + index * 2, get16(updates + 2));
                }
            }
            if (get16(voice + field::kPlaying * 2) != 1) continue;
            play_voice(voice, ms * kSamplesPerMs, kSamplesPerMs);
            sounded = true;
        }
        voices_ += sounded;
        address = static_cast<std::uint32_t>(get16(voice + field::kNext * 2)) << 16 |
                  get16(voice + field::kNext * 2 + 2);
    }
}

void Mixer::play_voice(std::uint8_t* voice, std::size_t from, std::size_t count) {
    const auto word = [&](std::size_t i) { return get16(voice + i * 2); };
    const auto signed_word = [&](std::size_t i) { return static_cast<std::int16_t>(word(i)); };
    const auto set = [&](std::size_t i, std::int32_t value) { put16(voice + i * 2, value); };

    // The first part is the end of the previous millisecond, for the voices that need a delay.
    std::array<std::int32_t, kSamplesPerMs * 2> sound{};
    const std::span<std::int32_t> now = std::span(sound).subspan(kSamplesPerMs, count);
    {
        Source source(voice, sounds_);
        std::array<std::int32_t, 4> recent;
        for (std::size_t i = 0; i < 4; ++i) recent[i] = signed_word(field::kRecent + i);
        const auto advance = [&] {
            recent = {recent[1], recent[2], recent[3], source.next()};
        };
        const int type = word(field::kSourceType);
        if (type == kNone) {
            for (std::int32_t& sample : now) {
                advance();
                sample = recent[3];
            }
        } else {
            const std::uint32_t speed =
                static_cast<std::uint32_t>(word(field::kSpeed)) << 16 | word(field::kSpeed + 1);
            std::uint32_t fraction = word(field::kFraction);
            for (std::int32_t& sample : now) {
                for (fraction += speed; fraction >= 0x10000; fraction -= 0x10000) advance();
                const auto part = static_cast<std::int32_t>(fraction >> 1);
                sample = type == kLinear ? recent[2] + ((recent[3] - recent[2]) * part >> 15)
                                         : smooth(recent, fraction);
            }
            set(field::kFraction, static_cast<std::int32_t>(fraction));
        }
        for (std::size_t i = 0; i < 4; ++i) set(field::kRecent + i, recent[i]);
    }

    std::int32_t envelope = word(field::kEnvelope);
    const std::int32_t envelope_step = signed_word(field::kEnvelope + 1);
    for (std::int32_t& sample : now) {
        sample = clamp16(std::int64_t{sample} * envelope >> 15);
        envelope = std::clamp(envelope + envelope_step, 0, 0xFFFF);
    }
    set(field::kEnvelope, envelope);

    if (word(field::kLowPass) != 0) {
        std::int32_t last = signed_word(field::kLowPass + 1);
        const std::int32_t keep = signed_word(field::kLowPass + 2);
        const std::int32_t feed = signed_word(field::kLowPass + 3);
        for (std::int32_t& sample : now) {
            last = clamp16((std::int64_t{sample} * keep + std::int64_t{last} * feed) >> 15);
            sample = last;
        }
        set(field::kLowPass + 1, last);
    }

    // A sound to one side reaches the farther ear a little later.
    std::array<std::size_t, 3> delay{};
    if (word(field::kDelay) != 0) {
        const std::uint32_t address =
            static_cast<std::uint32_t>(word(field::kDelay + 1)) << 16 | word(field::kDelay + 2);
        std::uint8_t* before = at(address, kSamplesPerMs * 2);
        for (std::size_t i = 0; i < kSamplesPerMs; ++i) {
            sound[i] = static_cast<std::int16_t>(get16(before + i * 2));
            put16(before + i * 2, now[i]);
        }
        for (std::size_t side = 0; side < 2; ++side) {
            std::int32_t shift = word(field::kDelay + 3 + side);
            const std::int32_t target = word(field::kDelay + 5 + side);
            shift += (target > shift) - (target < shift);
            set(field::kDelay + 3 + side, shift);
            delay[side] = std::min<std::size_t>(static_cast<std::size_t>(shift), kSamplesPerMs);
        }
    }

    // For each bus: where its volume is, the bits that turn it on and make its volume change, and
    // where its last sample goes.
    struct Route {
        std::size_t volume;
        std::uint16_t on, ramp;
        std::size_t last;
    };
    static constexpr std::array<Route, kBusCount> kRoutes{{
        {0, 0x0001, 0x0008, 0}, {1, 0x0002, 0x0008, 3}, {7, 0x0004, 0x0008, 6},
        {2, 0x0010, 0x0040, 1}, {3, 0x0020, 0x0040, 4}, {8, 0x0080, 0x0100, 7},
        {4, 0x0200, 0x0800, 2}, {5, 0x0400, 0x0800, 5}, {6, 0x1000, 0x2000, 8},
    }};
    const std::uint16_t routing = word(field::kRouting);
    for (std::size_t bus = 0; bus < kBusCount; ++bus) {
        const Route& route = kRoutes[bus];
        std::int32_t last = 0;
        if (routing & route.on) {
            const std::size_t where = field::kVolumes + route.volume * 2;
            std::uint16_t volume = word(where);
            const std::uint16_t step = routing & route.ramp ? word(where + 1) : std::uint16_t{0};
            const std::int32_t* in = sound.data() + kSamplesPerMs - delay[bus % 3];
            for (std::size_t i = 0; i < count; ++i) {
                last = clamp16(std::int64_t{in[i]} * volume >> 15);
                buses_[bus][from + i] += last;
                volume = static_cast<std::uint16_t>(volume + step);
            }
            set(where, volume);
        }
        set(field::kLast + route.last, last);
    }
}

// The game's effects run outside the chip: it gives them a bus and gets the result later.
void Mixer::use_effect(Bus bus, std::uint32_t send, std::uint32_t receive) {
    constexpr std::uint32_t kSize = sizeof(Buffer);
    for (std::uint32_t side = 0; side < 3; ++side) {
        if (send != 0) write(send + side * kSize, buses_[bus + side]);
        if (receive != 0) {
            Buffer result;
            read(receive + side * kSize, result);
            for (std::size_t i = 0; i < kSamples; ++i) buses_[kMain + side][i] += result[i];
        }
    }
}

void Mixer::output(std::uint32_t surround, std::uint32_t stereo) {
    write(surround, buses_[2]);
    std::uint8_t* to = at(stereo, kSamples * 4);
    for (std::size_t i = 0; i < kSamples; ++i) {
        put16(to + i * 4, clamp16(buses_[1][i]));  // the console wants the right one first
        put16(to + i * 4 + 2, clamp16(buses_[0][i]));
    }
}

}  // namespace purple
