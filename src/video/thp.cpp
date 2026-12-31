#include "video/thp.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>
#include <stdexcept>
#include <string>

namespace purple {
namespace {

constexpr std::array<std::uint8_t, 64> kZigZag{
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

[[noreturn]] void fail(const char* what) {
    throw std::runtime_error(std::string("video that cannot be read: ") + what);
}

// Codes of 1 to 16 bits. Most are short, so a table answers those at once.
class Codes {
public:
    static constexpr int kQuick = 9;

    void read(std::span<const std::uint8_t> counts, std::span<const std::uint8_t> symbols) {
        std::memcpy(symbols_.data(), symbols.data(), symbols.size());
        quick_.fill({0, 0});
        std::uint32_t code = 0, index = 0;
        for (int length = 1; length <= 16; ++length) {
            const std::uint32_t count = counts[static_cast<std::size_t>(length - 1)];
            first_index_[static_cast<std::size_t>(length)] = static_cast<std::int32_t>(index) -
                                                             static_cast<std::int32_t>(code);
            for (std::uint32_t i = 0; i < count; ++i, ++code, ++index) {
                if (length > kQuick) continue;
                const std::uint32_t repeat = 1u << (kQuick - length);
                for (std::uint32_t j = 0; j < repeat; ++j) {
                    const std::uint32_t at = (code << (kQuick - length)) + j;
                    if (at >= quick_.size()) fail("bad code table");
                    quick_[at] = {symbols_[index], static_cast<std::uint8_t>(length)};
                }
            }
            // The first 16 bits that no code of this length or less starts with.
            limit_[static_cast<std::size_t>(length)] = code << (16 - length);
            code <<= 1;
        }
    }

    // Given the next 16 bits. A length of 0 means that there is no such code.
    struct Symbol {
        std::uint8_t value, length;
    };
    [[nodiscard]] Symbol find(std::uint32_t bits) const {
        const Symbol quick = quick_[bits >> (16 - kQuick)];
        if (quick.length != 0) return quick;
        for (std::size_t length = kQuick + 1; length <= 16; ++length) {
            if (bits >= limit_[length]) continue;
            const std::int32_t index = static_cast<std::int32_t>(bits >> (16 - length)) + first_index_[length];
            return {symbols_[static_cast<std::size_t>(index) & 255], static_cast<std::uint8_t>(length)};
        }
        return {0, 0};
    }

private:
    std::array<Symbol, 1 << kQuick> quick_{};
    std::array<std::uint8_t, 256> symbols_{};
    std::array<std::int32_t, 17> first_index_{};
    std::array<std::uint32_t, 17> limit_{};
};

class Bits {
public:
    explicit Bits(std::span<const std::uint8_t> data) : data_(data) {}

    std::uint32_t peek16() {
        while (ready_ < 16) {
            // Past the end there are only zeros, so a damaged video cannot take us elsewhere.
            held_ = held_ << 8 | (at_ < data_.size() ? data_[at_] : 0u);
            ++at_;
            ready_ += 8;
        }
        return static_cast<std::uint32_t>(held_ >> (ready_ - 16)) & 0xFFFF;
    }
    void skip(int count) { ready_ -= count; }

    std::uint8_t symbol(const Codes& codes) {
        const Codes::Symbol symbol = codes.find(peek16());
        if (symbol.length == 0) fail("unknown code");
        skip(symbol.length);
        return symbol.value;
    }
    // Numbers of `size` bits; the ones that start with 0 are negative.
    std::int32_t number(int size) {
        if (size == 0) return 0;
        const auto value = static_cast<std::int32_t>(peek16() >> (16 - size));
        skip(size);
        return value < 1 << (size - 1) ? value - (1 << size) + 1 : value;
    }
    void next_byte() { skip(ready_ % 8); }

private:
    std::span<const std::uint8_t> data_;
    std::size_t at_ = 0;
    std::uint64_t held_ = 0;
    int ready_ = 0;
};

using Block = std::array<float, 64>;
using Factors = std::array<float, 64>;

// Turns frequencies back into brightness, by the method of Arai, Agui and Nakajima. It needs few
// multiplications because the others are already in the factors.
template <std::size_t kStep, std::size_t kNext, bool kWithMistake = false>
void transform(Block& b) {
    constexpr float kRoot2 = std::numbers::sqrt2_v<float>;
    for (std::size_t i = 0; i < 8; ++i) {
        float* const p = b.data() + i * kNext;
        const float even0 = p[0] + p[4 * kStep], even1 = p[0] - p[4 * kStep];
        const float even3 = p[2 * kStep] + p[6 * kStep];
        const float even2 = (p[2 * kStep] - p[6 * kStep]) * kRoot2 - even3;
        const float a0 = even0 + even3, a3 = even0 - even3, a1 = even1 + even2, a2 = even1 - even2;

        const float z13 = p[5 * kStep] + p[3 * kStep], z10 = p[5 * kStep] - p[3 * kStep];
        const float z11 = p[1 * kStep] + p[7 * kStep], z12 = p[1 * kStep] - p[7 * kStep];
        const float b7 = z11 + z13;
        const float z5 = (z10 + z12) * 1.847759065f;
        const float b6 = z5 - 2.613125930f * z10 - b7;
        const float b5 = (z11 - z13) * kRoot2 - b6;
        float b4 = z5 - 1.082392200f * z12 - b5;
        if constexpr (kWithMistake) {
            if (std::all_of(p + 2, p + 8, [](float value) { return value == 0; })) b4 = -b4;
        }

        p[0] = a0 + b7, p[7 * kStep] = a0 - b7;
        p[1 * kStep] = a1 + b6, p[6 * kStep] = a1 - b6;
        p[2 * kStep] = a2 + b5, p[5 * kStep] = a2 - b5;
        p[3 * kStep] = a3 + b4, p[4 * kStep] = a3 - b4;
    }
}

class Picture {
public:
    explicit Picture(std::span<const std::uint8_t> data) : data_(data) {}

    // Everything before the picture itself.
    void read_header(bool only_size) {
        if (word() != 0xFFD8) fail("not a picture");
        for (;;) {
            std::uint32_t marker = byte();
            if (marker != 0xFF) fail("bad header");
            while ((marker = byte()) == 0xFF) {
            }
            const std::size_t length = word();
            if (length < 2 || length - 2 > data_.size() - at_) fail("cut short");
            const std::size_t end = at_ + length - 2;
            switch (marker) {
                case 0xC0: read_size(); break;
                case 0xC4: while (at_ < end) read_codes(); break;
                case 0xDB: while (at_ < end) read_factors(); break;
                case 0xDD: interval_ = word(); break;
                case 0xDA:
                    if (width == 0) fail("no size");
                    at_ = end;
                    return;
                default:
                    if ((marker < 0xE0 || marker > 0xEF) && marker != 0xFE) fail("unknown part");
            }
            if (only_size && width != 0) return;
            at_ = end;
        }
    }

    void decode(std::span<std::uint8_t> y, std::span<std::uint8_t> u, std::span<std::uint8_t> v) {
        const std::size_t size = std::size_t{width} * height;
        if (y.size() < size || u.size() < size / 4 || v.size() < size / 4) fail("too large");
        Bits bits(data_.subspan(at_));
        std::array<std::int32_t, 3> last{};
        std::uint32_t left = interval_;
        for (std::uint32_t row = 0; row < height; row += 16) {
            for (std::uint32_t column = 0; column < width; column += 16) {
                if (interval_ != 0 && left-- == 0) {
                    bits.next_byte();
                    bits.peek16(), bits.skip(16);  // a mark
                    last = {};
                    left = interval_ - 1;
                }
                for (std::uint32_t i = 0; i < 4; ++i) {
                    read_block(bits, 0, last[0]);
                    place(y.data(), width, column + (i & 1) * 8, row + (i >> 1) * 8);
                }
                read_block(bits, 1, last[1]);
                place(u.data(), width / 2, column / 2, row / 2);
                read_block(bits, 2, last[2]);
                place(v.data(), width / 2, column / 2, row / 2);
            }
        }
    }

    std::uint32_t width = 0, height = 0;
    ThpMistake mistake = ThpMistake::kFix;

private:
    std::uint32_t byte() {
        if (at_ >= data_.size()) fail("cut short");
        return data_[at_++];
    }
    std::uint32_t word() {
        const std::uint32_t high = byte();
        return high << 8 | byte();
    }

    void read_size() {
        if (byte() != 8) fail("unknown precision");
        height = word(), width = word();
        if (width == 0 || height == 0 || width % 16 != 0 || height % 16 != 0) fail("odd size");
        if (byte() != 3) fail("not three parts");
        for (std::size_t i = 0; i < 3; ++i) {
            byte();
            // Colours have half the size, always.
            if (byte() != (i == 0 ? 0x22u : 0x11u)) fail("unknown colour size");
            factors_of_[i] = byte();
            if (factors_of_[i] > 3) fail("bad factors");
        }
    }

    void read_factors() {
        const std::uint32_t which = byte();
        if (which > 3) fail("bad factors");
        std::array<float, 8> scale;
        for (std::size_t i = 0; i < 8; ++i) {
            scale[i] = i == 0 ? 1.0f
                              : std::cos(static_cast<float>(i) * std::numbers::pi_v<float> / 16) *
                                    std::numbers::sqrt2_v<float>;
        }
        for (const std::uint8_t at : kZigZag) {
            factors_[which][at] = static_cast<float>(byte()) * scale[at / 8u] * scale[at % 8u] / 8;
        }
    }

    void read_codes() {
        const std::uint32_t which = byte();
        if ((which & ~0x11u) != 0) fail("bad code table");
        if (at_ + 16 > data_.size()) fail("cut short");
        const auto counts = data_.subspan(at_, 16);
        at_ += 16;
        std::size_t total = 0;
        for (const std::uint8_t count : counts) total += count;
        if (total > 256 || total > data_.size() - at_) fail("bad code table");
        codes_[(which >> 4) * 2 + (which & 1)].read(counts, data_.subspan(at_, total));
        at_ += total;
    }

    void read_block(Bits& bits, std::size_t part, std::int32_t& last) {
        const std::size_t kind = part == 0 ? 0 : 1;
        const Factors& factors = factors_[factors_of_[part]];
        const int size = bits.symbol(codes_[kind]);
        if (size > 11) fail("bad number");
        last += bits.number(size);
        block_.fill(0);
        block_[0] = static_cast<float>(last) * factors[0];
        flat_ = true;
        const Codes& codes = codes_[2 + kind];
        for (std::size_t i = 1; i < 64; ++i) {
            const std::uint8_t symbol = bits.symbol(codes);
            const int length = symbol & 15;
            if (length == 0) {
                if (symbol != 0xF0) break;
                i += 15;
                continue;
            }
            i += symbol >> 4;
            const std::int32_t value = bits.number(length);
            if (i >= 64) fail("too many numbers");
            const std::size_t at = kZigZag[i];
            block_[at] = static_cast<float>(value) * factors[at];
            flat_ = false;
        }
    }

    // Puts the block in two tiles, one above the other.
    void place(std::uint8_t* to, std::uint32_t row_size, std::uint32_t x, std::uint32_t y) {
        const auto pixel = [](float value) {
            // By truncating, like the console.
            value += 128;
            return static_cast<std::uint8_t>(value <= 0 ? 0 : value >= 255 ? 255 : static_cast<int>(value));
        };
        std::array<std::uint8_t, 64> pixels;
        if (flat_) {
            pixels.fill(pixel(block_[0]));
        } else {
            if (mistake == ThpMistake::kFix) {
                transform<1, 8>(block_);
            } else {
                transform<1, 8, true>(block_);
            }
            transform<8, 1>(block_);
            for (std::size_t i = 0; i < 64; ++i) pixels[i] = pixel(block_[i]);
        }
        std::uint8_t* const upper = to + std::size_t{y} * row_size + std::size_t{x} * 4;
        std::memcpy(upper, pixels.data(), 32);
        std::memcpy(upper + std::size_t{row_size} * 4, pixels.data() + 32, 32);
    }

    std::span<const std::uint8_t> data_;
    std::size_t at_ = 0;
    std::uint32_t interval_ = 0;
    std::array<std::uint32_t, 3> factors_of_{};
    std::array<Factors, 4> factors_{};
    std::array<Codes, 4> codes_{};
    Block block_{};
    bool flat_ = false;
};

}  // namespace

ThpPicture read_thp_size(std::span<const std::uint8_t> data) {
    Picture picture(data);
    picture.read_header(true);
    return {picture.width, picture.height};
}

ThpPicture decode_thp(std::span<const std::uint8_t> data, std::span<std::uint8_t> y,
                      std::span<std::uint8_t> u, std::span<std::uint8_t> v, ThpMistake mistake) {
    Picture picture(data);
    picture.mistake = mistake;
    picture.read_header(false);
    picture.decode(y, u, v);
    return {picture.width, picture.height};
}

}  // namespace purple
