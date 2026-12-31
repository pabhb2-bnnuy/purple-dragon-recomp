#include "formats/gamecube_disc.h"

#include "formats/endian.h"
#include "formats/text.h"

namespace purple {
namespace {

constexpr std::size_t kHeaderSize = 0x440;
constexpr std::uint32_t kMagic = 0xC2339F3D;
constexpr std::size_t kEntrySize = 12;

}  // namespace

GameCubeDisc::GameCubeDisc(SourcePtr image) : image_(std::move(image)) {
    if (image_->size() < kHeaderSize) {
        throw FormatError("too small to be a GameCube disc image");
    }
    const auto header = image_->read(0, kHeaderSize);
    if (load_be32(header, 0x1C) != kMagic) {
        throw FormatError("not a GameCube disc image");
    }
    game_id_.assign(header.begin(), header.begin() + 6);
    revision_ = header[7];
    title_ = read_c_string(header, 0x20);
    read_file_table();
}

void GameCubeDisc::read_file_table() {
    const auto location = image_->read(0x424, 8);
    const auto table = image_->read(load_be32(location, 0), load_be32(location, 4));
    if (table.size() < kEntrySize) {
        throw FormatError("the disc has no file table");
    }
    const std::size_t count = load_be32(table, 8);
    if (count == 0 || count > table.size() / kEntrySize) {
        throw FormatError("the disc's file table is damaged");
    }
    const auto names = std::span(table).subspan(count * kEntrySize);

    // Entries are a flattened tree: a directory holds the index just past its last child.
    struct OpenDirectory {
        std::size_t end;
        std::string prefix;
    };
    std::vector<OpenDirectory> open{{count, ""}};

    for (std::size_t i = 1; i < count; ++i) {
        while (i >= open.back().end) {
            open.pop_back();
        }
        const std::size_t at = i * kEntrySize;
        const std::uint32_t type_and_name = load_be32(table, at);
        const std::uint32_t second = load_be32(table, at + 4);
        const std::uint32_t third = load_be32(table, at + 8);
        std::string path = open.back().prefix + read_c_string(names, type_and_name & 0xFFFFFF);

        if ((type_and_name >> 24) != 0) {
            if (third <= i || third > open.back().end) {
                throw FormatError("the disc's directory tree is damaged");
            }
            open.push_back({third, path + "/"});
        } else {
            files_.push_back({std::move(path), second, third});
        }
    }
}

const DiscFile* GameCubeDisc::find(std::string_view path) const {
    for (const DiscFile& file : files_) {
        if (equals_ignore_case(file.path, path)) {
            return &file;
        }
    }
    return nullptr;
}

SourcePtr GameCubeDisc::open(const DiscFile& file) const {
    return std::make_shared<SliceSource>(image_, file.offset, file.size);
}

}  // namespace purple
