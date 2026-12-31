#include "formats/rkv.h"

#include <algorithm>
#include <array>

#include "formats/endian.h"
#include "formats/text.h"

namespace purple {
namespace {

constexpr std::size_t kHeaderSize = 0x80;
constexpr std::size_t kEntrySize = 20;
constexpr std::array<std::uint8_t, 4> kMagic{'R', 'K', 'V', '2'};

}  // namespace

RkvArchive::RkvArchive(SourcePtr source) : source_(std::move(source)) {
    if (source_->size() < kHeaderSize) {
        throw FormatError("too small to be an RKV archive");
    }
    const auto header = source_->read(0, kHeaderSize);
    if (!std::equal(kMagic.begin(), kMagic.end(), header.begin())) {
        throw FormatError("not an RKV2 archive");
    }
    const std::uint64_t count = load_le32(header, 0x04);
    const std::uint64_t names_size = load_le32(header, 0x08);
    const std::uint64_t table_offset = load_le32(header, 0x14);

    // 32-bit inputs, so none of these 64-bit sums can overflow.
    const auto table = source_->read(table_offset, static_cast<std::size_t>(count * kEntrySize));
    const auto names =
        source_->read(table_offset + count * kEntrySize, static_cast<std::size_t>(names_size));

    entries_.reserve(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t at = i * kEntrySize;
        RkvEntry entry;
        entry.name = read_c_string(names, load_le32(table, at));
        entry.size = load_le32(table, at + 8);
        entry.offset = load_le32(table, at + 12);
        entry.crc32 = load_le32(table, at + 16);
        if (std::uint64_t{entry.offset} + entry.size > source_->size()) {
            throw FormatError("archive entry '" + entry.name + "' extends past the end");
        }
        entries_.push_back(std::move(entry));
    }
}

const RkvEntry* RkvArchive::find(std::string_view name) const {
    const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const RkvEntry& entry) {
        return equals_ignore_case(entry.name, name);
    });
    return it == entries_.end() ? nullptr : &*it;
}

std::vector<std::uint8_t> RkvArchive::read(const RkvEntry& entry) const {
    return source_->read(entry.offset, entry.size);
}

}  // namespace purple
