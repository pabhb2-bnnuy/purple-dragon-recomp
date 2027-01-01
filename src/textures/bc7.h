#pragma once

#include <cstdint>
#include <vector>

#include "formats/texture.h"

namespace purple {

// How many copies, each half as large, a texture can have in squares of 4x4: the smallest side stays at 4 or more.
std::uint32_t bc7_levels(std::uint32_t width, std::uint32_t height);
// Bytes of one of them.
std::size_t bc7_size(std::uint32_t width, std::uint32_t height);

// Packs a picture and its smaller copies in BC7, one after another: a byte for each pixel, in squares of 4x4 that
// graphics cards read as they are. Of the eight ways that BC7 has, it only uses the one with a single line of
// colours, with alpha, in 16 steps: that is the best for pictures that are smooth, as these are. Sizes must be
// multiples of 4.
std::vector<std::uint8_t> pack_bc7(const Image& image);

}  // namespace purple
