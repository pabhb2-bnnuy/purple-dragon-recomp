#pragma once

#include <vector>

#include "core/pad_kind.h"
#include "formats/texture.h"

namespace purple {

// Where the icon of a button is, in a picture of kIconsWidth x kIconsHeight. The game writes its buttons as letters of
// a font, font_buttons: "Press )" is "Press A".
struct ButtonIcon {
    char letter;
    float x, y, width;
};
constexpr std::uint32_t kIconsWidth = 256, kIconsHeight = 128;  // those of the game's texture
constexpr float kIconHeight = 33;                               // all have the same

struct ButtonIcons {
    std::vector<ButtonIcon> places;
    Image picture;  // kLarger times larger
};

// Draws the buttons of a controller, in the style of those of the game. There are none for GameCube: the game has them.
// Each letter shows what has to be pressed for the GameCube's button, as Input has it.
ButtonIcons draw_button_icons(PadKind kind);

}  // namespace purple
