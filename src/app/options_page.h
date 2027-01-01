#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include "core/settings.h"
#include "game/pc_menu.h"

namespace purple {

// What our page needs to know, and how it changes the settings.
struct OptionsPage {
    std::function<const Settings&()> settings;
    std::function<void(const std::function<void(Settings&)>&)> change;
    std::vector<Resolution> resolutions;  // those that the screen can have
    Resolution screen;                    // the one it has
    int refresh_rate = 60;
    bool has_fsr = false;  // there is no FSR without its library
    bool has_hd_textures = false;  // nor these without the program that makes them, unless they are made
};

// Our pages of the Options menu, in one of the game's languages: that of the PC, and that of what we add to how
// the game looks.
std::vector<MenuPage> make_options_pages(const OptionsPage& page, std::string_view language);

}  // namespace purple
