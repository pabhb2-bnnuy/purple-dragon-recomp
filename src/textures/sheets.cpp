#include "textures/sheets.h"

#include <algorithm>
#include <cstring>

namespace purple {
namespace {

// Where the pieces of one side begin, and how long they are.
struct Cuts {
    std::uint32_t size, overlap, count, step;
    Cuts(std::uint32_t whole, std::uint32_t limit, std::uint32_t shared)
        : size(whole), overlap(shared), count(1), step(whole) {
        if (whole <= limit) return;
        count = (whole - shared + limit - shared - 1) / (limit - shared);
        step = (whole - shared + count - 1) / count;
    }
    [[nodiscard]] std::uint32_t from(std::uint32_t i) const { return i * step; }
    [[nodiscard]] std::uint32_t length(std::uint32_t i) const {
        return count == 1 ? size : std::min(step + overlap, size - from(i));
    }
};

// A row of pieces. All are as high as the first one, or less.
struct Shelf {
    std::size_t sheet;
    std::uint32_t y, height, used;
};

void copy(const Image& from, std::uint32_t from_x, std::uint32_t from_y, Image& to, std::uint32_t x, std::uint32_t y,
          std::uint32_t width, std::uint32_t height) {
    for (std::uint32_t row = 0; row < height; ++row) {
        std::memcpy(&to.rgba[(std::size_t{y + row} * to.width + x) * 4],
                    &from.rgba[(std::size_t{from_y + row} * from.width + from_x) * 4], std::size_t{width} * 4);
    }
}

}  // namespace

std::vector<Piece> lay_out(std::span<const PictureSize> pictures, const Sheets& sheets) {
    std::vector<Piece> pieces;
    for (std::size_t i = 0; i < pictures.size(); ++i) {
        const Cuts across(pictures[i].width, sheets.width, sheets.overlap);
        const Cuts down(pictures[i].height, sheets.height, sheets.overlap);
        for (std::uint32_t row = 0; row < down.count; ++row) {
            for (std::uint32_t column = 0; column < across.count; ++column) {
                pieces.push_back({i, across.from(column), down.from(row), across.length(column), down.length(row)});
            }
        }
    }
    // The large ones first, and each where there is room for it.
    std::ranges::stable_sort(pieces, std::ranges::greater{},
                             [](const Piece& piece) { return std::pair(piece.height, piece.width); });
    std::vector<Shelf> shelves;
    std::vector<std::uint32_t> used;  // of each sheet, from top to bottom
    for (Piece& piece : pieces) {
        auto shelf = std::ranges::find_if(shelves, [&](const Shelf& one) {
            return one.height >= piece.height && one.used + piece.width <= sheets.width;
        });
        if (shelf == shelves.end()) {
            auto sheet = std::ranges::find_if(
                used, [&](std::uint32_t height) { return height + piece.height <= sheets.height; });
            if (sheet == used.end()) sheet = used.insert(sheet, 0);
            shelf = shelves.insert(shelf, {static_cast<std::size_t>(sheet - used.begin()), *sheet, piece.height, 0});
            *sheet += piece.height;
        }
        piece.sheet = shelf->sheet;
        piece.x = shelf->used;
        piece.y = shelf->y;
        shelf->used += piece.width;
    }
    std::ranges::stable_sort(pieces, {}, &Piece::sheet);
    return pieces;
}

void put_in_sheet(const Image& picture, const Piece& piece, Image& sheet) {
    copy(picture, piece.from_x, piece.from_y, sheet, piece.x, piece.y, piece.width, piece.height);
}

void take_from_sheet(const Image& sheet, const Piece& piece, std::uint32_t overlap, std::uint32_t times, Image& picture) {
    const std::uint32_t left = piece.from_x > 0 ? overlap / 2 : 0, top = piece.from_y > 0 ? overlap / 2 : 0;
    const bool is_last_across = (piece.from_x + piece.width) * times == picture.width;
    const bool is_last_down = (piece.from_y + piece.height) * times == picture.height;
    const std::uint32_t right = is_last_across ? 0 : overlap - overlap / 2;
    const std::uint32_t bottom = is_last_down ? 0 : overlap - overlap / 2;
    copy(sheet, (piece.x + left) * times, (piece.y + top) * times, picture, (piece.from_x + left) * times,
         (piece.from_y + top) * times, (piece.width - left - right) * times, (piece.height - top - bottom) * times);
}

}  // namespace purple
