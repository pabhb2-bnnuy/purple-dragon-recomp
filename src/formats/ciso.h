#pragma once

#include "formats/byte_source.h"

namespace purple {

// Opens a disc image and hides how it is stored: plain (.iso, .gcm) or CISO.
SourcePtr open_disc_image(const std::filesystem::path& path);

[[nodiscard]] bool is_ciso(const ByteSource& source);

// CISO stores only the blocks of the disc that are in use; the rest read as zeros.
class CisoSource final : public ByteSource {
public:
    explicit CisoSource(SourcePtr file);
    [[nodiscard]] std::uint64_t size() const override { return size_; }

protected:
    void read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    SourcePtr file_;
    std::uint64_t block_size_ = 0;
    std::uint64_t size_ = 0;
    std::vector<std::int32_t> block_position_;  // -1: not stored
};

}  // namespace purple
