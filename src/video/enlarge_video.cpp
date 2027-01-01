#include "video/enlarge_video.h"

#include <algorithm>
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

}  // namespace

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
