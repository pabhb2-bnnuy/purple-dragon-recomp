#include "game/far_view.h"

namespace purple {
namespace {

constexpr double kThings = 3, kFog = 2;  // times farther

Function g_apply_view = nullptr, g_find_visible = nullptr;
std::uint32_t g_scene = 0;  // where the address of the scene manager is
bool g_wanted = false;

// Multiplies a number of the game, and leaves it as it was at the end.
class Larger {
public:
    Larger(Cpu* c, std::uint32_t at, double times) : c_(c), at_(at), before_(load32(c, at)) {
        storef(c, at, loadf(c, at) * times);
    }
    ~Larger() { store32(c_, at_, before_); }
    Larger(const Larger&) = delete;
    Larger& operator=(const Larger&) = delete;

private:
    Cpu* c_;
    std::uint32_t at_, before_;
};

// Tells whoever draws where the level's fog starts and ends. Only the end changes, so that what is near
// has less of it and keeps some.
void apply_view(Cpu* c) {
    if (!g_wanted) return g_apply_view(c);
    constexpr std::uint32_t kFogEnd = 0xB4;
    const Larger fog(c, c->r[3] + kFogEnd, kFog);
    g_apply_view(c);
}

// Each thing says from how far it is seen, and the scene has a number for all of them and a least
// distance. With the same two the game decides what moves and which enemies wake up, which has to stay
// as it was: so they only change while it looks for what to draw.
void find_visible(Cpu* c) {
    const std::uint32_t scene = g_wanted ? load32(c, g_scene) : 0;
    if (scene == 0) return g_find_visible(c);
    constexpr std::uint32_t kScale = 4, kLeast = 8;
    const Larger scale(c, scene + kScale, kThings), least(c, scene + kLeast, kThings);
    g_find_visible(c);
}

}  // namespace

void install_far_view(Machine& machine) {
    constexpr const char* kApply = "ApplyViewParameters__5LevelFv";
    constexpr const char* kFind = "CalculateVisibility__20MKDistanceLevelChunkFb";
    g_scene = machine.symbol("gMK");
    g_apply_view = machine.original(kApply);
    g_find_visible = machine.original(kFind);
    machine.replace(kApply, apply_view);
    machine.replace(kFind, find_visible);
}

void see_farther(bool wanted) { g_wanted = wanted; }

}  // namespace purple
