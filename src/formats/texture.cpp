#include "formats/texture.h"

#include <algorithm>
#include <array>

#include "formats/byte_source.h"
#include "formats/endian.h"

namespace ember {
namespace {

using Rgba = std::array<std::uint8_t, 4>;

constexpr std::size_t kHeaderSize = 0x20;
constexpr std::uint32_t kLargestSide = 1024;  // the GameCube's own limit

enum class TextureFormat : std::uint32_t { Rgb5a3 = 0, Cmpr = 2 };

std::uint8_t expand(unsigned value, unsigned bits) {
    // Repeats the high bits in the low ones, as the hardware does.
    const unsigned wide = value << (8 - bits);
    return static_cast<std::uint8_t>(wide | wide >> bits | (bits < 4 ? wide >> (2 * bits) : 0));
}

Rgba decode_rgb565(unsigned c) {
    return {expand(c >> 11, 5), expand(c >> 5 & 0x3F, 6), expand(c & 0x1F, 5), 255};
}

Rgba decode_rgb5a3(unsigned c) {
    if (c & 0x8000) {
        return {expand(c >> 10 & 0x1F, 5), expand(c >> 5 & 0x1F, 5), expand(c & 0x1F, 5), 255};
    }
    return {expand(c >> 8 & 0xF, 4), expand(c >> 4 & 0xF, 4), expand(c & 0xF, 4),
            expand(c >> 12 & 7, 3)};
}

class Writer {
public:
    explicit Writer(Image& image) : image_(image) {}

    // Tiles may stick out of the image when its size is not a multiple of theirs.
    void set(std::uint32_t x, std::uint32_t y, const Rgba& colour) {
        if (x < image_.width && y < image_.height) {
            const std::size_t at = (std::size_t{y} * image_.width + x) * 4;
            std::copy(colour.begin(), colour.end(),
                      image_.rgba.begin() + static_cast<std::ptrdiff_t>(at));
        }
    }

private:
    Image& image_;
};

// Like DXT1, but with mixes of 3/8 and 5/8 instead of thirds, and a visible colour under
// transparent pixels so that filtering does not darken the edges.
void decode_cmpr_block(std::span<const std::uint8_t> block, std::uint32_t x, std::uint32_t y,
                       Writer& out) {
    const unsigned first = unsigned{block[0]} << 8 | block[1];
    const unsigned second = unsigned{block[2]} << 8 | block[3];
    std::array<Rgba, 4> palette{decode_rgb565(first), decode_rgb565(second), {}, {}};
    for (std::size_t c = 0; c < 3; ++c) {
        const unsigned a = palette[0][c], b = palette[1][c];
        if (first > second) {
            palette[2][c] = static_cast<std::uint8_t>((a * 5 + b * 3) >> 3);
            palette[3][c] = static_cast<std::uint8_t>((a * 3 + b * 5) >> 3);
        } else {
            palette[2][c] = palette[3][c] = static_cast<std::uint8_t>((a + b) / 2);
        }
    }
    palette[2][3] = 255;
    palette[3][3] = first > second ? 255 : 0;
    for (std::uint32_t row = 0; row < 4; ++row) {
        for (std::uint32_t column = 0; column < 4; ++column) {
            out.set(x + column, y + row, palette[block[4 + row] >> (6 - 2 * column) & 3]);
        }
    }
}

std::size_t tiles(std::uint32_t pixels, std::uint32_t tile) { return (pixels + tile - 1) / tile; }

}  // namespace

Image decode_texture(std::span<const std::uint8_t> file) {
    if (file.size() < kHeaderSize) {
        throw FormatError("texture is too small");
    }
    const auto format = static_cast<TextureFormat>(load_be32(file, 0));
    Image image;
    image.width = load_be32(file, 4);
    image.height = load_be32(file, 8);
    if (image.width == 0 || image.height == 0 || image.width > kLargestSide ||
        image.height > kLargestSide) {
        throw FormatError("texture has an impossible size");
    }
    if (format != TextureFormat::Cmpr && format != TextureFormat::Rgb5a3) {
        throw FormatError("unknown texture format");
    }

    // Both formats use 32-byte tiles: 8x8 pixels for CMPR, 4x4 for RGB5A3.
    const std::uint32_t side = format == TextureFormat::Cmpr ? 8 : 4;
    const auto pixels = file.subspan(kHeaderSize);
    if (pixels.size() < tiles(image.width, side) * tiles(image.height, side) * 32) {
        throw FormatError("texture is cut short");
    }

    image.rgba.resize(std::size_t{image.width} * image.height * 4);
    Writer out(image);
    std::size_t at = 0;
    for (std::uint32_t y = 0; y < image.height; y += side) {
        for (std::uint32_t x = 0; x < image.width; x += side, at += 32) {
            const auto tile = pixels.subspan(at, 32);
            if (format == TextureFormat::Cmpr) {
                for (std::uint32_t i = 0; i < 4; ++i) {
                    decode_cmpr_block(tile.subspan(i * 8, 8), x + i % 2 * 4, y + i / 2 * 4, out);
                }
            } else {
                for (std::uint32_t i = 0; i < 16; ++i) {
                    out.set(x + i % 4, y + i / 4,
                            decode_rgb5a3(unsigned{tile[i * 2]} << 8 | tile[i * 2 + 1]));
                }
            }
        }
    }
    return image;
}

}  // namespace ember
