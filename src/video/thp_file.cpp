#include "video/thp_file.h"

#include <algorithm>
#include <array>

namespace purple {
namespace {

std::uint32_t number_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<std::uint32_t>(bytes[at]) << 24 | static_cast<std::uint32_t>(bytes[at + 1]) << 16 |
           static_cast<std::uint32_t>(bytes[at + 2]) << 8 | bytes[at + 3];
}

}  // namespace

// Each block has a picture and its sound, and says how large the next one is.
ThpFile::ThpFile(SourcePtr file) : file_(std::move(file)) {
    constexpr std::size_t kCount = 0x14, kFirstSize = 0x18, kParts = 0x20, kFirst = 0x28;
    const std::vector<std::uint8_t> head = file_->read(0, 0x30);
    if (!std::ranges::equal(std::span(head).first(4), std::array<std::uint8_t, 4>{'T', 'H', 'P', 0})) {
        throw FormatError("not a .thp video");
    }
    const std::uint32_t parts = number_at(file_->read(number_at(head, kParts), 4), 0);
    if (parts == 0 || parts > 16) throw FormatError("damaged .thp video");
    const std::uint32_t header = 8 + 4 * parts;  // next size, size before, and the size of each part
    std::uint64_t at = number_at(head, kFirst);
    std::uint32_t size = number_at(head, kFirstSize);
    for (std::uint32_t left = number_at(head, kCount); left > 0; --left) {
        const std::vector<std::uint8_t> start = file_->read(at, header);
        const std::uint32_t picture = number_at(start, 8);
        if (size < header || picture > size - header) throw FormatError("damaged .thp video");
        pictures_.push_back({at + header, picture});
        at += size;
        size = number_at(start, 0);
    }
}

std::vector<std::uint8_t> ThpFile::read(std::uint32_t number) const {
    const Place& place = pictures_.at(number);
    return file_->read(place.offset, place.size);
}

}  // namespace purple
