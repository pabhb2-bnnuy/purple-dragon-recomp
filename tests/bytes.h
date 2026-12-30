#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <string>
#include <vector>

// Helpers to build made-up files in memory.
using Bytes = std::vector<std::uint8_t>;

inline Bytes bytes(const std::string& s) { return {s.begin(), s.end()}; }

inline void put_le(Bytes& b, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) b.at(at + i) = static_cast<std::uint8_t>(v >> (8 * i));
}

inline void put_be(Bytes& b, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) b.at(at + i) = static_cast<std::uint8_t>(v >> (24 - 8 * i));
}

inline void put_be16(Bytes& b, std::size_t at, unsigned v) {
    b.at(at) = static_cast<std::uint8_t>(v >> 8);
    b.at(at + 1) = static_cast<std::uint8_t>(v);
}

inline void put_be_float(Bytes& b, std::size_t at, float v) {
    put_be(b, at, std::bit_cast<std::uint32_t>(v));
}

inline void put(Bytes& b, std::size_t at, const std::string& s) {
    std::copy(s.begin(), s.end(), b.begin() + static_cast<std::ptrdiff_t>(at));
}
