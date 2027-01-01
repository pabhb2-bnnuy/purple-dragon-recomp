#include "game/polish.h"

#include <algorithm>
#include <array>

namespace purple {
namespace {

struct Known {
    std::string_view name;  // or how it starts
    Polish polish;
};

// The game does not say which surfaces are polished: its materials only have names and textures. These are the
// ones that look like ice, water, crystal, metal or a floor that someone keeps clean.
constexpr std::array kKnown{
    // Dante's Freezer, and the ice of the flying level
    Known{"aice_0015", {95, false}},
    Known{"aice_0020", {60, false}},
    Known{"aice_0021", {95, false}},
    Known{"aice_0060", {65, false}},
    Known{"m_iceriver", {95, false}},
    // The caves and the fortress of the electric levels
    Known{"glow_pools", {95, true}},
    Known{"r_elec_0004", {60, false}},
    Known{"r_elec_0005", {60, false}},
    Known{"r_elec_0007", {60, false}},
    Known{"r_elec_0010", {50, false}},
    Known{"r_elec_0014", {60, false}},
    Known{"r_elec_0015", {60, false}},
    Known{"r_elec_0016", {95, false}},
    Known{"r_elec_0019", {60, false}},
    Known{"r_elec_0020", {95, false}},
    Known{"g501_crystal", {60, false}},
    Known{"p5025_crystalelec", {60, false}},
    // Munitions Forge
    Known{"rfire_0015", {25, false}},
    Known{"crystalmetal", {60, false}},
    // The swamp, and Convexity
    Known{"rswamp_0033", {75, true}},
    Known{"slavecampwater", {95, true}},
    Known{"econvex_0001", {65, false}},
    // Lava
    Known{"rfire_0005", {100, false, true}},
    Known{"rfire_0006", {100, false, true}},
    Known{"rfire_sw0006", {100, false, true}},
    Known{"cm_lava", {100, false, true}},
    Known{"rfire_lavatower", {100, false, true}},
    Known{"p0002_lavaball", {100, false, true}},
    Known{"p9009_lavabubble", {100, false, true}},
};

char to_lower(char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + 32) : letter; }

}  // namespace

Polish find_polish(std::string_view material) {
    for (const Known& known : kKnown) {
        if (material.size() >= known.name.size() &&
            std::ranges::equal(material.substr(0, known.name.size()), known.name, {}, to_lower)) {
            return known.polish;
        }
    }
    return {};
}

}  // namespace purple
