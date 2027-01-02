#pragma once

#include <string>
#include <string_view>

namespace purple {

// A text of ours, in UTF-8, for the game. Its font has the letters of Windows-1252, which for the ones that we use are
// those of Unicode.
inline std::string to_game_text(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if (byte < 0x80 || i + 1 == text.size()) {
            out += text[i];
        } else {
            out += static_cast<char>((byte & 3) << 6 | (static_cast<unsigned char>(text[++i]) & 0x3F));
        }
    }
    return out;
}

}  // namespace purple
