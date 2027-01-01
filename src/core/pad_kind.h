#pragma once

#include <cstdint>
#include <string>

namespace purple {

// Controllers, by what is written on their buttons.
enum class PadKind : std::uint8_t { GameCube, Xbox, PlayStation, Switch };

// Some texts of the game call GameCube's buttons by their names: Start, and the C Stick. This puts the names that they
// have on another controller. It never makes the text longer, so that it still fits where it was.
std::string with_buttons_of(PadKind kind, std::string text);

}  // namespace purple
