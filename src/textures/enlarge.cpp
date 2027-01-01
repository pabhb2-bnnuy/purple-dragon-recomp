#include "textures/enlarge.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace purple {
namespace {

constexpr int kMargin = 16;

int wrap(int at, int size) { return (at % size + size) % size; }
int mirror(int at, int size) {
    const int twice = wrap(at, size * 2);
    return twice < size ? twice : size * 2 - 1 - twice;
}

// What there is beyond the edges: the other side if the drawing goes on there, or the same side again.
struct Beyond {
    int width, height;
    bool goes_on_across = false, goes_on_down = false;

    [[nodiscard]] std::size_t at(int x, int y) const {
        const int column = goes_on_across ? wrap(x, width) : mirror(x, width);
        const int row = goes_on_down ? wrap(y, height) : mirror(y, height);
        return static_cast<std::size_t>(row) * static_cast<std::size_t>(width) + static_cast<std::size_t>(column);
    }
};

// Nothing in the file says which textures are repeated, but it is seen: one edge looks like the next line of the other.
Beyond look_beyond(const Image& image) {
    Beyond beyond{static_cast<int>(image.width), static_cast<int>(image.height)};
    const auto jump = [&](int x1, int y1, int x2, int y2) {
        const Beyond plain{beyond.width, beyond.height};
        const std::uint8_t* a = &image.rgba[plain.at(x1, y1) * 4];
        const std::uint8_t* b = &image.rgba[plain.at(x2, y2) * 4];
        int sum = std::abs(a[3] - b[3]) * 3;
        if (a[3] != 0 || b[3] != 0) sum += std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]);
        return sum;
    };
    const auto goes_on = [&](int size, int other, const auto& jump_to_next) {
        double edge = 0, inside = 0;
        for (int i = 0; i < other; ++i) {
            edge += jump_to_next(size - 1, i);
            for (int k = 0; k + 1 < size; ++k) inside += jump_to_next(k, i);
        }
        return edge <= 2 * inside / std::max(size - 1, 1) + 6 * other;
    };
    beyond.goes_on_across = goes_on(beyond.width, beyond.height, [&](int k, int i) {
        return jump(k, i, wrap(k + 1, beyond.width), i);
    });
    beyond.goes_on_down = goes_on(beyond.height, beyond.width, [&](int k, int i) {
        return jump(i, k, i, wrap(k + 1, beyond.height));
    });
    return beyond;
}

// Gives what is not seen the colour of what is next to it, or there would be a dark line around what is.
void fill_what_is_not_seen(Image& image) {
    const std::size_t count = std::size_t{image.width} * image.height;
    std::vector<char> known(count);
    std::size_t left = 0;
    for (std::size_t i = 0; i < count; ++i) {
        known[i] = image.rgba[i * 4 + 3] > 8;
        if (!known[i]) ++left;
    }
    if (left == count) return;
    const Beyond beyond{static_cast<int>(image.width), static_cast<int>(image.height)};
    while (left > 0) {
        std::vector<char> next = known;
        for (int y = 0; y < beyond.height; ++y) {
            for (int x = 0; x < beyond.width; ++x) {
                const std::size_t to = beyond.at(x, y);
                if (known[to]) continue;
                std::array<int, 3> sum{};
                int near = 0;
                for (int k = 0; k < 9; ++k) {
                    const std::size_t from = beyond.at(x + k % 3 - 1, y + k / 3 - 1);
                    if (!known[from]) continue;
                    ++near;
                    for (std::size_t i = 0; i < 3; ++i) sum[i] += image.rgba[from * 4 + i];
                }
                if (near == 0) continue;
                for (std::size_t i = 0; i < 3; ++i) image.rgba[to * 4 + i] = static_cast<std::uint8_t>(sum[i] / near);
                next[to] = 1;
                --left;
            }
        }
        known = std::move(next);
    }
}

enum class Alpha { None, YesOrNo, Many };

Alpha alpha_of(const Image& image) {
    Alpha found = Alpha::None;
    for (std::size_t i = 3; i < image.rgba.size(); i += 4) {
        if (image.rgba[i] == 255) continue;
        if (image.rgba[i] != 0) return Alpha::Many;
        found = Alpha::YesOrNo;
    }
    return found;
}

Image with_margin(const Image& image, const Beyond& beyond, bool of_alpha) {
    Image out{image.width + 2 * kMargin, image.height + 2 * kMargin, {}};
    out.rgba.reserve(std::size_t{out.width} * out.height * 4);
    for (int y = -kMargin; y < beyond.height + kMargin; ++y) {
        for (int x = -kMargin; x < beyond.width + kMargin; ++x) {
            const std::uint8_t* from = &image.rgba[beyond.at(x, y) * 4];
            for (std::size_t i = 0; i < 3; ++i) out.rgba.push_back(from[of_alpha ? 3 : i]);
            out.rgba.push_back(255);
        }
    }
    return out;
}

// Reads a small grid between its points, without corners.
float smooth_at(const std::vector<float>& grid, const Beyond& beyond, int big_x, int big_y) {
    const auto weights = [](float t) {
        const float s = 1 - t;
        return std::array<float, 4>{s * s * s / 6, (4 - 6 * t * t + 3 * t * t * t) / 6,
                                    (4 - 6 * s * s + 3 * s * s * s) / 6, t * t * t / 6};
    };
    const float u = (static_cast<float>(big_x) + 0.5f) / kLarger - 0.5f, v = (static_cast<float>(big_y) + 0.5f) / kLarger - 0.5f;
    const int x = static_cast<int>(std::floor(u)), y = static_cast<int>(std::floor(v));
    const auto across = weights(u - static_cast<float>(x)), down = weights(v - static_cast<float>(y));
    float sum = 0;
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 4; ++i) {
            sum += across[static_cast<std::size_t>(i)] * down[static_cast<std::size_t>(j)] * grid[beyond.at(x + i - 1, y + j - 1)];
        }
    }
    return sum;
}

// Takes one channel of what the model made, and corrects it where, seen from afar, it is not like the small one.
void take_channel(const Image& texture, const Image& made, std::size_t from, std::size_t to, const Beyond& beyond, Image& out) {
    constexpr int kScale = static_cast<int>(kLarger);
    const auto made_at = [&](int x, int y) {
        const std::size_t row = static_cast<std::size_t>(y + kMargin * kScale) * made.width;
        return static_cast<float>(made.rgba[(row + static_cast<std::size_t>(x + kMargin * kScale)) * 4 + from]);
    };
    const std::size_t count = std::size_t{texture.width} * texture.height;
    std::vector<float> off(count), smooth(count);
    for (int y = 0; y < beyond.height; ++y) {
        for (int x = 0; x < beyond.width; ++x) {
            float sum = 0;
            for (int k = 0; k < kScale * kScale; ++k) sum += made_at(x * kScale + k % kScale, y * kScale + k / kScale);
            const std::size_t at = beyond.at(x, y);
            off[at] = static_cast<float>(texture.rgba[at * 4 + to]) - sum / (kScale * kScale);
        }
    }
    // Not point by point: that would bring back the little squares that the model takes away.
    for (int y = 0; y < beyond.height; ++y) {
        for (int x = 0; x < beyond.width; ++x) {
            float sum = 0;
            for (int k = 0; k < 25; ++k) sum += off[beyond.at(x + k % 5 - 2, y + k / 5 - 2)];
            smooth[beyond.at(x, y)] = sum / 25;
        }
    }
    for (int y = 0; y < beyond.height * kScale; ++y) {
        for (int x = 0; x < beyond.width * kScale; ++x) {
            const float value = made_at(x, y) + smooth_at(smooth, beyond, x, y);
            out.rgba[(static_cast<std::size_t>(y) * out.width + static_cast<std::size_t>(x)) * 4 + to] =
                static_cast<std::uint8_t>(std::clamp(value + 0.5f, 0.0f, 255.0f));
        }
    }
}

}  // namespace

ToEnlarge prepare_to_enlarge(const Image& texture) {
    Image filled = texture;
    fill_what_is_not_seen(filled);
    const Beyond beyond = look_beyond(texture);
    ToEnlarge out{with_margin(filled, beyond, false), std::nullopt};
    if (alpha_of(texture) == Alpha::Many) out.alpha = with_margin(texture, beyond, true);
    return out;
}

Image finish_enlarging(const Image& texture, const Image& colours, const Image* alpha) {
    const auto fits = [&](const Image& image) {
        return image.width == (texture.width + 2 * kMargin) * kLarger &&
               image.height == (texture.height + 2 * kMargin) * kLarger &&
               image.rgba.size() == std::size_t{image.width} * image.height * 4;
    };
    const Alpha kind = alpha_of(texture);
    if (!fits(colours) || (kind == Alpha::Many && (!alpha || !fits(*alpha)))) {
        throw std::runtime_error("the large picture is not of the right size");
    }
    Image filled = texture;
    fill_what_is_not_seen(filled);
    const Beyond beyond = look_beyond(texture);
    Image out{texture.width * kLarger, texture.height * kLarger, {}};
    out.rgba.assign(std::size_t{out.width} * out.height * 4, 255);
    for (std::size_t i = 0; i < 3; ++i) take_channel(filled, colours, i, i, beyond, out);
    if (kind == Alpha::Many) {
        take_channel(filled, *alpha, 0, 3, beyond, out);
    } else if (kind == Alpha::YesOrNo) {
        // The model would keep the steps of leaves and grass. This makes curves of them, with an edge almost as hard.
        std::vector<float> grid(std::size_t{texture.width} * texture.height);
        for (std::size_t i = 0; i < grid.size(); ++i) grid[i] = texture.rgba[i * 4 + 3];
        for (std::size_t i = 0; i < std::size_t{out.width} * out.height; ++i) {
            const float value = smooth_at(grid, beyond, static_cast<int>(i % out.width), static_cast<int>(i / out.width));
            out.rgba[i * 4 + 3] = static_cast<std::uint8_t>(std::clamp((value - 127.5f) * 3 + 128, 0.0f, 255.0f));
        }
    }
    return out;
}

}  // namespace purple
