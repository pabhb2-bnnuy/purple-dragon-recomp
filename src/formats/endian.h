#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace purple {

// The disc is big-endian (PowerPC); CISO and RKV headers are little-endian.
inline std::uint32_t load_le32(std::span<const std::uint8_t> b, std::size_t at) {
    const auto p = b.subspan(at, 4);
    return std::uint32_t{p[0]} | std::uint32_t{p[1]} << 8 | std::uint32_t{p[2]} << 16 |
           std::uint32_t{p[3]} << 24;
}

inline std::uint32_t load_be32(std::span<const std::uint8_t> b, std::size_t at) {
    const auto p = b.subspan(at, 4);
    return std::uint32_t{p[0]} << 24 | std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 |
           std::uint32_t{p[3]};
}

}  // namespace purple
