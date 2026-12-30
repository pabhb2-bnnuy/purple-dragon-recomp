#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace ember {

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;  // 8 bits per channel, top row first
};

// Decodes the full-size image of a .tex file. See docs/formats/tex.md.
Image decode_texture(std::span<const std::uint8_t> file);

}  // namespace ember
