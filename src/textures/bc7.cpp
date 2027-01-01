#include "textures/bc7.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace purple {
namespace {

using Colour = std::array<float, 4>;
using Block = std::array<Colour, 16>;

constexpr std::array<int, 16> kWeights{0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

// One end of the line: 7 bits for each channel, and one more that all four share.
struct End {
    std::array<int, 4> value{};
    int shared = 0;
    [[nodiscard]] int full(std::size_t channel) const { return value[channel] << 1 | shared; }
};

End nearest_end(const Colour& colour, bool opaque) {
    End best;
    float least = 1e30f;
    for (int shared = opaque ? 1 : 0; shared < 2; ++shared) {
        End end;
        end.shared = shared;
        float error = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const float wanted = (colour[i] - static_cast<float>(shared)) / 2;
            end.value[i] = std::clamp(static_cast<int>(std::lround(wanted)), 0, 127);
            const float off = static_cast<float>(end.full(i)) - colour[i];
            error += off * off;
        }
        if (error < least) {
            least = error;
            best = end;
        }
    }
    return best;
}

struct Packed {
    End first, last;
    std::array<int, 16> steps{};
    float error = 0;
};

Packed choose_steps(const Block& block, const End& first, const End& last) {
    Packed packed{first, last, {}, 0};
    std::array<Colour, 16> line;
    for (std::size_t s = 0; s < 16; ++s) {
        for (std::size_t i = 0; i < 4; ++i) {
            line[s][i] = static_cast<float>((first.full(i) * (64 - kWeights[s]) + last.full(i) * kWeights[s] + 32) >> 6);
        }
    }
    Colour along;
    float length = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        along[i] = line[15][i] - line[0][i];
        length += along[i] * along[i];
    }
    for (std::size_t p = 0; p < 16; ++p) {
        float at = 0;
        for (std::size_t i = 0; i < 4; ++i) at += (block[p][i] - line[0][i]) * along[i];
        const int guess = length > 0 ? std::clamp(static_cast<int>(std::lround(at / length * 15)), 0, 15) : 0;
        float least = 1e30f;
        for (int s = std::max(guess - 1, 0); s <= std::min(guess + 1, 15); ++s) {
            float error = 0;
            for (std::size_t i = 0; i < 4; ++i) {
                const float off = block[p][i] - line[static_cast<std::size_t>(s)][i];
                error += off * off;
            }
            if (error < least) {
                least = error;
                packed.steps[p] = s;
            }
        }
        packed.error += least;
    }
    return packed;
}

// The line that goes best through the colours, by where they spread the most.
std::array<Colour, 2> find_line(const Block& block) {
    Colour middle{};
    for (const Colour& c : block) {
        for (std::size_t i = 0; i < 4; ++i) middle[i] += c[i] / 16;
    }
    std::array<Colour, 4> spread{};
    for (const Colour& c : block) {
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t j = 0; j < 4; ++j) spread[i][j] += (c[i] - middle[i]) * (c[j] - middle[j]);
        }
    }
    std::size_t widest = 0;
    for (std::size_t i = 1; i < 4; ++i) {
        if (spread[i][i] > spread[widest][widest]) widest = i;
    }
    Colour way = spread[widest];
    for (int turn = 0; turn < 6; ++turn) {
        Colour next{};
        float length = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t j = 0; j < 4; ++j) next[i] += spread[i][j] * way[j];
            length += next[i] * next[i];
        }
        if (length <= 0) return {middle, middle};
        for (std::size_t i = 0; i < 4; ++i) way[i] = next[i] / std::sqrt(length);
    }
    float low = 1e30f, high = -1e30f;
    for (const Colour& c : block) {
        float at = 0;
        for (std::size_t i = 0; i < 4; ++i) at += (c[i] - middle[i]) * way[i];
        low = std::min(low, at);
        high = std::max(high, at);
    }
    std::array<Colour, 2> ends;
    for (std::size_t i = 0; i < 4; ++i) {
        ends[0][i] = std::clamp(middle[i] + way[i] * low, 0.0f, 255.0f);
        ends[1][i] = std::clamp(middle[i] + way[i] * high, 0.0f, 255.0f);
    }
    return ends;
}

// The ends that go best with the steps already chosen.
std::array<Colour, 2> better_ends(const Block& block, const Packed& packed) {
    float aa = 0, ab = 0, bb = 0;
    Colour at{}, bt{};
    for (std::size_t p = 0; p < 16; ++p) {
        const float b = static_cast<float>(kWeights[static_cast<std::size_t>(packed.steps[p])]) / 64, a = 1 - b;
        aa += a * a;
        ab += a * b;
        bb += b * b;
        for (std::size_t i = 0; i < 4; ++i) {
            at[i] += a * block[p][i];
            bt[i] += b * block[p][i];
        }
    }
    const float whole = aa * bb - ab * ab;
    std::array<Colour, 2> ends;
    for (std::size_t i = 0; i < 4; ++i) {
        if (std::abs(whole) < 1e-4f) {
            ends[0][i] = static_cast<float>(packed.first.full(i));
            ends[1][i] = static_cast<float>(packed.last.full(i));
        } else {
            ends[0][i] = std::clamp((at[i] * bb - bt[i] * ab) / whole, 0.0f, 255.0f);
            ends[1][i] = std::clamp((bt[i] * aa - at[i] * ab) / whole, 0.0f, 255.0f);
        }
    }
    return ends;
}

class Bits {
public:
    explicit Bits(std::uint8_t* to) : to_(to) { std::memset(to, 0, 16); }
    void add(int value, int count) {
        for (int i = 0; i < count; ++i, ++at_) {
            if (value >> i & 1) to_[at_ / 8] = static_cast<std::uint8_t>(to_[at_ / 8] | 1 << at_ % 8);
        }
    }

private:
    std::uint8_t* to_;
    int at_ = 0;
};

void pack_block(const Block& block, std::uint8_t* to) {
    bool opaque = true;
    for (const Colour& c : block) opaque = opaque && c[3] >= 255;
    const std::array<Colour, 2> line = find_line(block);
    Packed packed = choose_steps(block, nearest_end(line[0], opaque), nearest_end(line[1], opaque));
    for (int turn = 0; turn < 2 && packed.error > 0; ++turn) {
        const std::array<Colour, 2> ends = better_ends(block, packed);
        const Packed other = choose_steps(block, nearest_end(ends[0], opaque), nearest_end(ends[1], opaque));
        if (other.error >= packed.error) break;
        packed = other;
    }
    // The highest bit of the first step is not written: it is always 0.
    if (packed.steps[0] > 7) {
        std::swap(packed.first, packed.last);
        for (int& step : packed.steps) step = 15 - step;
    }
    Bits bits(to);
    bits.add(1 << 6, 7);
    for (std::size_t i = 0; i < 4; ++i) {
        bits.add(packed.first.value[i], 7);
        bits.add(packed.last.value[i], 7);
    }
    bits.add(packed.first.shared, 1);
    bits.add(packed.last.shared, 1);
    for (std::size_t p = 0; p < 16; ++p) bits.add(packed.steps[p], p == 0 ? 3 : 4);
}

Image half(const Image& image) {
    Image small{image.width / 2, image.height / 2, {}};
    small.rgba.resize(std::size_t{small.width} * small.height * 4);
    const std::size_t row = std::size_t{image.width} * 4;
    for (std::size_t y = 0; y < small.height; ++y) {
        for (std::size_t x = 0; x < small.width; ++x) {
            const std::uint8_t* from = &image.rgba[y * 2 * row + x * 8];
            for (std::size_t i = 0; i < 4; ++i) {
                small.rgba[(y * small.width + x) * 4 + i] =
                    static_cast<std::uint8_t>((from[i] + from[i + 4] + from[row + i] + from[row + i + 4] + 2) / 4);
            }
        }
    }
    return small;
}

}  // namespace

std::uint32_t bc7_levels(std::uint32_t width, std::uint32_t height) {
    std::uint32_t levels = 1;
    while ((width >> levels) >= 4 && (height >> levels) >= 4 && (width >> levels) % 4 == 0 &&
           (height >> levels) % 4 == 0) {
        ++levels;
    }
    return levels;
}

std::size_t bc7_size(std::uint32_t width, std::uint32_t height) { return std::size_t{width} * height; }

std::vector<std::uint8_t> pack_bc7(const Image& image) {
    std::vector<std::uint8_t> out;
    const std::uint32_t levels = bc7_levels(image.width, image.height);
    Image smaller;
    const Image* now = &image;
    for (std::uint32_t level = 0; level < levels; ++level) {
        if (level > 0) {
            smaller = half(*now);
            now = &smaller;
        }
        std::size_t at = out.size();
        out.resize(at + bc7_size(now->width, now->height));
        for (std::size_t y = 0; y < now->height; y += 4) {
            for (std::size_t x = 0; x < now->width; x += 4, at += 16) {
                Block block;
                for (std::size_t p = 0; p < 16; ++p) {
                    const std::uint8_t* from = &now->rgba[((y + p / 4) * now->width + x + p % 4) * 4];
                    for (std::size_t i = 0; i < 4; ++i) block[p][i] = from[i];
                }
                pack_block(block, &out[at]);
            }
        }
    }
    return out;
}

}  // namespace purple
