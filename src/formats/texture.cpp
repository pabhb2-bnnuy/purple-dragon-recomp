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

struct Layout {
    std::uint32_t tile_width, tile_height, tile_bytes;
};

Layout layout_of(PixelFormat format) {
    switch (format) {
    case PixelFormat::I4:
    case PixelFormat::C4:
    case PixelFormat::Cmpr:
        return {8, 8, 32};
    case PixelFormat::I8:
    case PixelFormat::Ia4:
    case PixelFormat::C8:
        return {8, 4, 32};
    case PixelFormat::Ia8:
    case PixelFormat::Rgb565:
    case PixelFormat::Rgb5a3:
    case PixelFormat::C14:
        return {4, 4, 32};
    case PixelFormat::Rgba8:
        return {4, 4, 64};
    }
    throw FormatError("unknown pixel format");
}

Rgba decode_ia8(unsigned c) {
    const auto i = static_cast<std::uint8_t>(c);
    return {i, i, i, static_cast<std::uint8_t>(c >> 8)};
}

}  // namespace

std::size_t pixels_size(PixelFormat format, std::uint32_t width, std::uint32_t height) {
    const Layout layout = layout_of(format);
    return tiles(width, layout.tile_width) * tiles(height, layout.tile_height) * layout.tile_bytes;
}

Image decode_pixels(PixelFormat format, std::uint32_t width, std::uint32_t height,
                    std::span<const std::uint8_t> pixels, std::span<const std::uint8_t> palette,
                    PaletteFormat palette_format) {
    if (width == 0 || height == 0 || width > kLargestSide || height > kLargestSide) {
        throw FormatError("texture has an impossible size");
    }
    if (pixels.size() < pixels_size(format, width, height)) {
        throw FormatError("texture is cut short");
    }
    const auto colour = [&](std::size_t index) -> Rgba {
        if (index * 2 + 2 > palette.size()) return {};
        const unsigned c = unsigned{palette[index * 2]} << 8 | palette[index * 2 + 1];
        switch (palette_format) {
        case PaletteFormat::Ia8: return decode_ia8(c);
        case PaletteFormat::Rgb565: return decode_rgb565(c);
        case PaletteFormat::Rgb5a3: return decode_rgb5a3(c);
        }
        return {};
    };

    const Layout layout = layout_of(format);
    Image image{width, height, {}};
    image.rgba.resize(std::size_t{width} * height * 4);
    Writer out(image);
    std::size_t at = 0;
    for (std::uint32_t y = 0; y < height; y += layout.tile_height) {
        for (std::uint32_t x = 0; x < width; x += layout.tile_width, at += layout.tile_bytes) {
            const auto tile = pixels.subspan(at, layout.tile_bytes);
            if (format == PixelFormat::Cmpr) {
                for (std::uint32_t i = 0; i < 4; ++i) {
                    decode_cmpr_block(tile.subspan(i * 8, 8), x + i % 2 * 4, y + i / 2 * 4, out);
                }
                continue;
            }
            for (std::uint32_t i = 0; i < layout.tile_width * layout.tile_height; ++i) {
                const auto half = [&] { return unsigned{tile[i * 2]} << 8 | tile[i * 2 + 1]; };
                const auto nibble = [&] { return tile[i / 2] >> (i % 2 ? 0 : 4) & 15u; };
                Rgba c{};
                switch (format) {
                case PixelFormat::I4: c.fill(expand(nibble(), 4)); break;
                case PixelFormat::I8: c.fill(tile[i]); break;
                case PixelFormat::Ia4:
                    c.fill(expand(tile[i] & 15u, 4));
                    c[3] = expand(tile[i] >> 4u, 4);
                    break;
                case PixelFormat::Ia8: c = decode_ia8(half()); break;
                case PixelFormat::Rgb565: c = decode_rgb565(half()); break;
                case PixelFormat::Rgb5a3: c = decode_rgb5a3(half()); break;
                case PixelFormat::Rgba8:  // alpha and red first, then green and blue
                    c = {tile[i * 2 + 1], tile[32 + i * 2], tile[33 + i * 2], tile[i * 2]};
                    break;
                case PixelFormat::C4: c = colour(nibble()); break;
                case PixelFormat::C8: c = colour(tile[i]); break;
                case PixelFormat::C14: c = colour(half() & 0x3FFF); break;
                case PixelFormat::Cmpr: break;
                }
                out.set(x + i % layout.tile_width, y + i / layout.tile_width, c);
            }
        }
    }
    return image;
}

Image decode_texture(std::span<const std::uint8_t> file) {
    if (file.size() < kHeaderSize) {
        throw FormatError("texture is too small");
    }
    const std::uint32_t format = load_be32(file, 0);
    if (format != 0 && format != 2) {
        throw FormatError("unknown texture format");
    }
    return decode_pixels(format == 2 ? PixelFormat::Cmpr : PixelFormat::Rgb5a3, load_be32(file, 4),
                         load_be32(file, 8), file.subspan(kHeaderSize));
}

}  // namespace ember
