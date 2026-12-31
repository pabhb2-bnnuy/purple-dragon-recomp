#pragma once

#include <cstdint>
#include <span>

namespace purple {

// Standard CRC-32 (zlib). Pass the previous result as `crc` to continue a stream.
std::uint32_t crc32(std::span<const std::uint8_t> data, std::uint32_t crc = 0);

}  // namespace purple
