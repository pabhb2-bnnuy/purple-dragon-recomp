#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace purple {

// The game's texts by their number in its files of translations, with \n written as it is there: a bar and an n.
using GameTexts = std::map<std::uint32_t, std::string>;

// What the game says about memory cards, said as on a PC, where saved games are just files. It keeps what the game says
// besides, and leaves out the slots and the warnings about taking the card out. Gives only the texts that change. The
// language is the game's: EN, FR, DE, ES, IT or NL. None is longer than it was, for there is no room for more.
GameTexts without_memory_cards(const GameTexts& texts, std::string_view language);

}  // namespace purple
