#include "game/shade_casters.h"

#include <cstdint>

namespace purple {
namespace {

constexpr float kLongestShade = 4000;  // in the game's units

Function g_can_be_seen = nullptr;
bool g_wanted = false;
int g_fixed_things = 0;  // not 0 while the game looks for what never moves
std::array<float, 3> g_to_sun{};

// Whether the shade of a box may be in the picture: that is the same box, stretched away from the sun.
bool gives_shade(Cpu* c, std::uint32_t box) {
    const std::uint32_t matrix = Machine::call(*c, Machine::current().symbol("MKView_GetWorldToScreenMatrix__Fv"), {});
    std::array<std::array<float, 4>, 4> m{};
    for (std::uint32_t i = 0; i < 16; ++i) m[i / 4][i % 4] = static_cast<float>(loadf(c, matrix + i * 4));
    std::array<float, 3> corner{}, size{};
    for (std::uint32_t i = 0; i < 3; ++i) {
        corner[i] = static_cast<float>(loadf(c, box + i * 4));
        size[i] = static_cast<float>(loadf(c, box + 0x10 + i * 4));
    }
    unsigned outside = 31;  // of which sides of the picture all of it is
    for (unsigned n = 0; n < 16; ++n) {
        std::array<float, 4> seen = m[3];
        for (std::size_t i = 0; i < 3; ++i) {
            const float place = corner[i] + (n >> i & 1 ? size[i] : 0) - (n & 8 ? g_to_sun[i] * kLongestShade : 0);
            for (std::size_t k = 0; k < 4; ++k) seen[k] += m[i][k] * place;
        }
        const float away = seen[3];
        unsigned sides = 0;
        if (away < 0) sides |= 1;
        if (seen[0] < -away) sides |= 2;
        if (seen[0] > away) sides |= 4;
        if (seen[1] < -away) sides |= 8;
        if (seen[1] > away) sides |= 16;
        outside &= sides;
        if (outside == 0) return true;
    }
    return false;
}

// Says 0 if it cannot be seen, 1 if it is all in the picture, and -1 if it may be.
void can_be_seen(Cpu* c) {
    const std::uint32_t box = c->r[3];
    g_can_be_seen(c);
    if (!g_wanted || g_fixed_things == 0 || c->r[3] != 0 || g_to_sun == std::array<float, 3>{}) return;
    c->r[3] = gives_shade(c, box) ? 0xFFFFFFFF : 0;
}

// Only for what never moves: with the others, the game also decides who wakes up.
template <int kNumber>
struct Fixed {
    static inline Function original = nullptr;

    static void run(Cpu* c) {
        ++g_fixed_things;
        original(c);
        --g_fixed_things;
    }

    static void install(Machine& machine, const char* name) {
        original = machine.original(name);
        machine.replace(name, run);
    }
};

}  // namespace

void install_shade_casters(Machine& machine) {
    constexpr const char* kCanBeSeen = "MKView_VisibilityTest__FRC14BoundingVolumeRC6Matrix";
    g_can_be_seen = machine.original(kCanBeSeen);
    machine.replace(kCanBeSeen, can_be_seen);
    Fixed<0>::install(machine, "CalcStaticPropVis__20MKDistanceLevelChunkFv");
    Fixed<1>::install(machine, "DrawTerrain__20MKDistanceLevelChunkFi");
}

void keep_shade_casters(bool wanted) { g_wanted = wanted; }

void set_shade_direction(const std::array<float, 3>& to_sun) { g_to_sun = to_sun; }

}  // namespace purple
