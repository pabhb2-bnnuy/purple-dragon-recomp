#include "core/pad_kind.h"

#include <array>
#include <string_view>

namespace purple {

std::string with_buttons_of(PadKind kind, std::string text) {
    if (kind == PadKind::GameCube) return text;
    const std::string_view menu = kind == PadKind::Xbox ? "MENU" : kind == PadKind::PlayStation ? "OPTIONS" : "+";
    for (const std::string_view start : {"START/PAUSE", "START"}) {
        if (const std::size_t at = text.find(start); at != text.npos) {
            return text.replace(at, start.size(), menu);
        }
    }
    struct Stick {
        std::string_view name;
        std::size_t letter;
    };
    for (const Stick& stick : std::array{Stick{"C Stick", 0}, Stick{"C-Stick", 0}, Stick{"Stick C", 6}}) {
        if (const std::size_t at = text.find(stick.name); at != text.npos) {
            text[at + stick.letter] = 'R';
            break;
        }
    }
    return text;
}

}  // namespace purple
