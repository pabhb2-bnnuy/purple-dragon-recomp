#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace purple {

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;  // 8 bits per channel, top row first
};

// The console's own pixel formats, with the numbers its graphics chip uses.
enum class PixelFormat : std::uint8_t {
    I4 = 0, I8 = 1, Ia4 = 2, Ia8 = 3, Rgb565 = 4, Rgb5a3 = 5, Rgba8 = 6, C4 = 8, C8 = 9, C14 = 10,
    Cmpr = 14
};
enum class PaletteFormat : std::uint8_t { Ia8 = 0, Rgb565 = 1, Rgb5a3 = 2 };

[[nodiscard]] std::size_t pixels_size(PixelFormat format, std::uint32_t width,
                                      std::uint32_t height);
// Only the C formats use a palette.
Image decode_pixels(PixelFormat format, std::uint32_t width, std::uint32_t height,
                    std::span<const std::uint8_t> pixels,
                    std::span<const std::uint8_t> palette = {},
                    PaletteFormat palette_format = PaletteFormat::Ia8);

// What there is in a .tex file: see docs/formats/tex.md. The pixels are those of the full-size image, as the console
// has them in memory.
struct TextureFile {
    PixelFormat format = PixelFormat::Cmpr;
    std::uint32_t width = 0, height = 0;
    std::span<const std::uint8_t> pixels;
};
TextureFile read_texture(std::span<const std::uint8_t> file);

// Decodes that image.
Image decode_texture(std::span<const std::uint8_t> file);

}  // namespace purple
