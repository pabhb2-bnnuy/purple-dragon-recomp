#include "formats/texture.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

#include "formats/byte_source.h"
#include "formats/endian.h"

namespace purple {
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

// Like DXT1, but with mixes of 3/8 and 5/8 instead of thirds, and a visible colour under
// transparent pixels so that filtering does not darken the edges. Writes 4 rows of 4. Most of the
// game's textures are like this, and a level has dozens of them in its first picture.
void decode_cmpr_block(const std::uint8_t* block, Rgba* out, std::size_t stride) {
    const unsigned first = unsigned{block[0]} << 8 | block[1];
    const unsigned second = unsigned{block[2]} << 8 | block[3];
    // Red and blue in one number and green in another, with room for the sums.
    const auto split = [](unsigned c) {
        const std::uint32_t red = c >> 11, green = c >> 5 & 0x3F, blue = c & 0x1F;
        return std::array<std::uint32_t, 2>{(red << 3 | red >> 2) | (blue << 3 | blue >> 2) << 16,
                                            green << 2 | green >> 4};
    };
    const auto pack = [](std::uint32_t red_blue, std::uint32_t green, std::uint32_t alpha) {
        return red_blue | green << 8 | alpha << 24;
    };
    const auto a = split(first), b = split(second);
    std::array<std::uint32_t, 4> palette{pack(a[0], a[1], 255), pack(b[0], b[1], 255)};
    if (first > second) {
        const auto mix = [&](std::uint32_t x, std::uint32_t y) {
            return pack((a[0] * x + b[0] * y) >> 3 & 0xFF00FF, (a[1] * x + b[1] * y) >> 3, 255);
        };
        palette[2] = mix(5, 3);
        palette[3] = mix(3, 5);
    } else {
        palette[2] = pack((a[0] + b[0]) >> 1 & 0xFF00FF, (a[1] + b[1]) >> 1, 255);
        palette[3] = palette[2] & 0xFFFFFF;
    }
    for (std::size_t row = 0; row < 4; ++row, out += stride) {
        const unsigned choices = block[4 + row];
        const std::array<std::uint32_t, 4> four{palette[choices >> 6], palette[choices >> 4 & 3],
                                                palette[choices >> 2 & 3], palette[choices & 3]};
        std::memcpy(out, four.data(), sizeof four);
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

    // One tile of the image, row after row.
    std::array<Rgba, 64> out{};
    const auto fill = [&](std::size_t count, const auto& each) {
        for (std::size_t i = 0; i < count; ++i) out[i] = each(i);
    };
    const auto decode_tile = [&](std::span<const std::uint8_t> tile) {
        const auto half = [&](std::size_t i) { return unsigned{tile[i * 2]} << 8 | tile[i * 2 + 1]; };
        const auto nibble = [&](std::size_t i) { return tile[i / 2] >> (i % 2 ? 0 : 4) & 15u; };
        const auto grey = [](std::uint8_t v) { return std::bit_cast<Rgba>(v * 0x01010101u); };
        switch (format) {
        case PixelFormat::I4: return fill(64, [&](std::size_t i) { return grey(expand(nibble(i), 4)); });
        case PixelFormat::I8: return fill(32, [&](std::size_t i) { return grey(tile[i]); });
        case PixelFormat::Ia4:
            return fill(32, [&](std::size_t i) {
                Rgba c = grey(expand(tile[i] & 15u, 4));
                c[3] = expand(tile[i] >> 4u, 4);
                return c;
            });
        case PixelFormat::Ia8: return fill(16, [&](std::size_t i) { return decode_ia8(half(i)); });
        case PixelFormat::Rgb565: return fill(16, [&](std::size_t i) { return decode_rgb565(half(i)); });
        case PixelFormat::Rgb5a3: return fill(16, [&](std::size_t i) { return decode_rgb5a3(half(i)); });
        case PixelFormat::Rgba8:  // alpha and red first, then green and blue
            return fill(16, [&](std::size_t i) {
                return Rgba{tile[i * 2 + 1], tile[32 + i * 2], tile[33 + i * 2], tile[i * 2]};
            });
        case PixelFormat::C4: return fill(64, [&](std::size_t i) { return colour(nibble(i)); });
        case PixelFormat::C8: return fill(32, [&](std::size_t i) { return colour(tile[i]); });
        case PixelFormat::C14: return fill(16, [&](std::size_t i) { return colour(half(i) & 0x3FFF); });
        case PixelFormat::Cmpr:
            for (std::size_t i = 0; i < 4; ++i) {
                decode_cmpr_block(&tile[i * 8], &out[i / 2 * 32 + i % 2 * 4], 8);
            }
            return;
        }
    };

    const Layout layout = layout_of(format);
    Image image{width, height, {}};
    image.rgba.resize(std::size_t{width} * height * 4);
    std::size_t at = 0;
    if (format == PixelFormat::Cmpr && width % 8 == 0 && height % 8 == 0) {  // straight to its place
        auto* const to = reinterpret_cast<Rgba*>(image.rgba.data());
        for (std::size_t y = 0; y < height; y += 8) {
            for (std::size_t x = 0; x < width; x += 8, at += 32) {
                for (std::size_t i = 0; i < 4; ++i) {
                    decode_cmpr_block(&pixels[at + i * 8], to + (y + i / 2 * 4) * width + x + i % 2 * 4, width);
                }
            }
        }
        return image;
    }
    for (std::uint32_t y = 0; y < height; y += layout.tile_height) {
        for (std::uint32_t x = 0; x < width; x += layout.tile_width, at += layout.tile_bytes) {
            decode_tile(pixels.subspan(at, layout.tile_bytes));
            // Tiles may stick out of the image when its size is not a multiple of theirs.
            const std::uint32_t columns = std::min(layout.tile_width, width - x);
            const std::uint32_t rows = std::min(layout.tile_height, height - y);
            for (std::uint32_t row = 0; row < rows; ++row) {
                std::memcpy(&image.rgba[(std::size_t{y + row} * width + x) * 4], &out[row * layout.tile_width],
                            columns * sizeof(Rgba));
            }
        }
    }
    return image;
}

TextureFile read_texture(std::span<const std::uint8_t> file) {
    if (file.size() < kHeaderSize) {
        throw FormatError("texture is too small");
    }
    const std::uint32_t format = load_be32(file, 0);
    if (format != 0 && format != 2) {
        throw FormatError("unknown texture format");
    }
    TextureFile texture{format == 2 ? PixelFormat::Cmpr : PixelFormat::Rgb5a3, load_be32(file, 4), load_be32(file, 8), {}};
    const std::size_t size = pixels_size(texture.format, texture.width, texture.height);
    if (size > file.size() - kHeaderSize) throw FormatError("texture is cut short");
    texture.pixels = file.subspan(kHeaderSize, size);
    return texture;
}

Image decode_texture(std::span<const std::uint8_t> file) {
    const TextureFile texture = read_texture(file);
    return decode_pixels(texture.format, texture.width, texture.height, texture.pixels);
}

}  // namespace purple
