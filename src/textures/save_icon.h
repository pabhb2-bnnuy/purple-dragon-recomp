#pragma once

#include "formats/texture.h"

namespace purple {

constexpr std::uint32_t kSaveIconSize = 64;  // of the game's texture, on each side

// What is seen while the game saves by itself: a floppy disk in Spyro's colours. The game's own is a memory card. It is
// kLarger times larger than that.
Image draw_save_icon();

}  // namespace purple
