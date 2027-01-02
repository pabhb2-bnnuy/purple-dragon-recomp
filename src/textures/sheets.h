#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "formats/texture.h"

namespace purple {

// Many pictures of different sizes, in few sheets of the same size. Those that do not fit are cut in pieces, which
// share `overlap` pixels with the next one.
struct Sheets {
    std::uint32_t width, height, overlap;
};
struct Piece {
    std::size_t picture = 0;
    std::uint32_t from_x = 0, from_y = 0, width = 0, height = 0;  // in the picture
    std::size_t sheet = 0;
    std::uint32_t x = 0, y = 0;  // in the sheet
};
struct PictureSize {
    std::uint32_t width, height;
};
// Those of the first sheet go first, and so on.
std::vector<Piece> lay_out(std::span<const PictureSize> pictures, const Sheets& sheets);

void put_in_sheet(const Image& picture, const Piece& piece, Image& sheet);
// The other way round, when the sheet, and the picture, are some times larger. Where two pieces share pixels, each
// gives those that are nearer to it.
void take_from_sheet(const Image& sheet, const Piece& piece, std::uint32_t overlap, std::uint32_t times, Image& picture);

}  // namespace purple
