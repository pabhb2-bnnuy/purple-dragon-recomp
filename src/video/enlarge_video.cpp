#include "video/enlarge_video.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include "video/thp.h"

namespace purple {
namespace {

std::uint8_t to_byte(float value) { return static_cast<std::uint8_t>(std::clamp(value + 0.5f, 0.0f, 255.0f)); }

// The console keeps them in tiles of 8x4.
std::vector<float> in_rows(std::span<const std::uint8_t> tiles, std::uint32_t w, std::uint32_t h) {
    std::vector<float> rows(std::size_t{w} * h);
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            rows[std::size_t{y} * w + x] = tiles[std::size_t{y / 4} * w * 4 + std::size_t{x / 8} * 32 + y % 4 * 8 + x % 8];
        }
    }
    return rows;
}

// Twice as wide and tall, and smooth.
std::vector<float> twice(const std::vector<float>& from, std::uint32_t w, std::uint32_t h) {
    std::vector<float> to(from.size() * 4);
    const auto place = [](std::uint32_t at, std::uint32_t size, std::uint32_t& first, std::uint32_t& second) {
        // Each new pixel is a quarter away from the nearest old one, on one side or the other.
        first = at / 2;
        second = at % 2 ? std::min(first + 1, size - 1) : first - (first > 0 ? 1 : 0);
    };
    for (std::uint32_t y = 0; y < h * 2; ++y) {
        std::uint32_t y0 = 0, y1 = 0;
        place(y, h, y0, y1);
        for (std::uint32_t x = 0; x < w * 2; ++x) {
            std::uint32_t x0 = 0, x1 = 0;
            place(x, w, x0, x1);
            const auto across = [&](std::uint32_t row) {
                return from[std::size_t{row} * w + x0] * 0.75f + from[std::size_t{row} * w + x1] * 0.25f;
            };
            to[std::size_t{y} * w * 2 + x] = across(y0) * 0.75f + across(y1) * 0.25f;
        }
    }
    return to;
}

// What each new pixel takes of the old ones, in one direction: those near it, with a smooth curve (Catmull-Rom).
struct Mix {
    std::uint32_t first;
    std::vector<float> parts;
};
std::vector<Mix> mixes(std::uint32_t from, std::uint32_t to) {
    const auto curve = [](float x) {
        x = std::abs(x);
        return x < 1 ? (1.5f * x - 2.5f) * x * x + 1 : x < 2 ? ((-0.5f * x + 2.5f) * x - 4) * x + 2 : 0.0f;
    };
    const float scale = static_cast<float>(from) / static_cast<float>(to);
    std::vector<Mix> all(to);
    for (std::uint32_t i = 0; i < to; ++i) {
        const float middle = (static_cast<float>(i) + 0.5f) * scale - 0.5f;
        const float last = std::min(std::floor(middle + 2 * scale), static_cast<float>(from - 1));
        all[i].first = static_cast<std::uint32_t>(std::max(std::ceil(middle - 2 * scale), 0.0f));
        float sum = 0;
        for (std::uint32_t at = all[i].first; at <= static_cast<std::uint32_t>(last); ++at) {
            all[i].parts.push_back(curve((static_cast<float>(at) - middle) / scale));
            sum += all[i].parts.back();
        }
        for (float& part : all[i].parts) part /= sum;
    }
    return all;
}

}  // namespace

Image make_smaller(const Image& image) {
    const std::uint32_t w = image.width * 5 / 8 / 2 * 2, h = image.height * 5 / 8 / 2 * 2;
    if (w == 0 || h == 0) throw std::runtime_error("a picture of a video is too small");
    const std::vector<Mix> across = mixes(image.width, w), down = mixes(image.height, h);
    Image small{w, h, std::vector<std::uint8_t>(std::size_t{w} * h * 4)};
    std::vector<float> row(std::size_t{image.width} * 4);
    for (std::uint32_t y = 0; y < h; ++y) {
        std::ranges::fill(row, 0.0f);
        for (std::size_t k = 0; k < down[y].parts.size(); ++k) {
            const std::uint8_t* const from = &image.rgba[(down[y].first + k) * row.size()];
            const float part = down[y].parts[k];
            for (std::size_t i = 0; i < row.size(); ++i) row[i] += part * static_cast<float>(from[i]);
        }
        for (std::uint32_t x = 0; x < w; ++x) {
            for (std::size_t c = 0; c < 4; ++c) {
                float sum = 0;
                for (std::size_t k = 0; k < across[x].parts.size(); ++k) {
                    sum += across[x].parts[k] * row[(across[x].first + k) * 4 + c];
                }
                small.rgba[(std::size_t{y} * w + x) * 4 + c] = to_byte(sum);
            }
        }
    }
    return small;
}

Image picture_of_thp(std::span<const std::uint8_t> data) {
    const auto [w, h] = read_thp_size(data);
    const std::size_t size = std::size_t{w} * h;
    std::vector<std::uint8_t> y_tiles(size), u_tiles(size / 4), v_tiles(size / 4);
    decode_thp(data, y_tiles, u_tiles, v_tiles);
    const std::vector<float> y = in_rows(y_tiles, w, h), u = twice(in_rows(u_tiles, w / 2, h / 2), w / 2, h / 2),
                             v = twice(in_rows(v_tiles, w / 2, h / 2), w / 2, h / 2);
    Image image{w, h, std::vector<std::uint8_t>(size * 4)};
    for (std::size_t i = 0; i < size; ++i) {
        const float blue = u[i] - 128, red = v[i] - 128;
        image.rgba[i * 4] = to_byte(y[i] + 1.402f * red);
        image.rgba[i * 4 + 1] = to_byte(y[i] - 0.344136f * blue - 0.714136f * red);
        image.rgba[i * 4 + 2] = to_byte(y[i] + 1.772f * blue);
        image.rgba[i * 4 + 3] = 255;
    }
    return image;
}

VideoPicture video_picture_of(const Image& image) {
    const std::size_t w = image.width, h = image.height;
    if (w % 2 || h % 2 || image.rgba.size() != w * h * 4) throw std::runtime_error("a picture of a video has another size");
    VideoPicture picture{image.width, image.height, std::vector<std::uint8_t>(w * h), std::vector<std::uint8_t>(w * h / 4),
                         std::vector<std::uint8_t>(w * h / 4)};
    for (std::size_t i = 0; i < w * h; ++i) {
        const std::uint8_t* const p = &image.rgba[i * 4];
        picture.y[i] = to_byte(0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]);
    }
    for (std::size_t y = 0; y < h / 2; ++y) {
        for (std::size_t x = 0; x < w / 2; ++x) {
            const std::uint8_t *const top = &image.rgba[(y * 2 * w + x * 2) * 4], *const bottom = top + w * 4;
            const auto mean = [&](std::size_t c) {
                return static_cast<float>(top[c] + top[c + 4] + bottom[c] + bottom[c + 4]) / 4;
            };
            const float r = mean(0), g = mean(1), b = mean(2);
            picture.u[y * w / 2 + x] = to_byte(128 - 0.168736f * r - 0.331264f * g + 0.5f * b);
            picture.v[y * w / 2 + x] = to_byte(128 + 0.5f * r - 0.418688f * g - 0.081312f * b);
        }
    }
    return picture;
}

}  // namespace purple
