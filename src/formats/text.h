#pragma once

#include <algorithm>
#include <string>
#include <string_view>

#include "formats/byte_source.h"

namespace purple {

inline char ascii_lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

inline bool equals_ignore_case(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return ascii_lower(x) == ascii_lower(y); });
}

// Reads a NUL-terminated string from a string table, never past its end.
inline std::string read_c_string(std::span<const std::uint8_t> table, std::size_t at) {
    if (at >= table.size()) {
        throw FormatError("a file name lies outside its table");
    }
    const auto from = table.subspan(at);
    const auto end = std::find(from.begin(), from.end(), std::uint8_t{0});
    if (end == from.end()) {
        throw FormatError("a file name has no end");
    }
    return {from.begin(), end};
}

}  // namespace purple
