#include "formats/ciso.h"

#include <algorithm>
#include <array>

#include "formats/endian.h"

namespace purple {
namespace {

constexpr std::size_t kHeaderSize = 0x8000;
constexpr std::size_t kMapOffset = 8;
constexpr std::array<std::uint8_t, 4> kMagic{'C', 'I', 'S', 'O'};

}  // namespace

bool is_ciso(const ByteSource& source) {
    if (source.size() < kHeaderSize) {
        return false;
    }
    const auto magic = source.read(0, kMagic.size());
    return std::equal(kMagic.begin(), kMagic.end(), magic.begin());
}

CisoSource::CisoSource(SourcePtr file) : file_(std::move(file)) {
    if (!is_ciso(*file_)) {
        throw FormatError("not a CISO image");
    }
    const auto header = file_->read(0, kHeaderSize);
    block_size_ = load_le32(header, 4);
    if (block_size_ == 0) {
        throw FormatError("CISO header has a block size of zero");
    }

    std::int32_t stored = 0;
    std::size_t used = 0;
    block_position_.assign(kHeaderSize - kMapOffset, -1);
    for (std::size_t i = 0; i < block_position_.size(); ++i) {
        const std::uint8_t flag = header[kMapOffset + i];
        if (flag > 1) {
            throw FormatError("CISO block map is damaged");
        }
        if (flag == 1) {
            block_position_[i] = stored++;
            used = i + 1;
        }
    }
    block_position_.resize(used);
    size_ = used * block_size_;
}

void CisoSource::read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const {
    while (!out.empty()) {
        const auto block = static_cast<std::size_t>(offset / block_size_);
        const std::uint64_t inside = offset % block_size_;
        const auto count =
            static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), block_size_ - inside));
        const auto part = out.first(count);
        if (const std::int32_t position = block_position_[block]; position >= 0) {
            file_->read(kHeaderSize + static_cast<std::uint64_t>(position) * block_size_ + inside,
                        part);
        } else {
            std::fill(part.begin(), part.end(), std::uint8_t{0});
        }
        out = out.subspan(count);
        offset += count;
    }
}

SourcePtr open_disc_image(const std::filesystem::path& path) {
    auto file = std::make_shared<FileSource>(path);
    if (is_ciso(*file)) {
        return std::make_shared<CisoSource>(std::move(file));
    }
    return file;
}

}  // namespace purple
