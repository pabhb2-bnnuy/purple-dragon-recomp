#include "game/ground_marks.h"

namespace purple {
namespace {

// What a part of the level leaves for the end is a list of kinds of things, and each kind has a list
// of the things to draw.
constexpr std::uint32_t kFirstKind = 0x2D48;                // offset in the part of the level
constexpr std::uint32_t kNextKind = 0x48, kThings = 0x54;  // offsets in a kind
constexpr std::uint32_t kFunctions = 0x44;                  // offset in a thing: what it is

Function g_draw_last = nullptr;
std::uint32_t g_footprints = 0;

bool are_footprints(Cpu* c, std::uint32_t kind) {
    const std::uint32_t thing = load32(c, kind + kThings);
    return thing != 0 && load32(c, thing + kFunctions) == g_footprints;
}

void draw_last(Cpu* c) {
    const std::uint32_t first = c->r[3] + kFirstKind;
    // `link` is where the address of `kind` is.
    for (std::uint32_t link = first, kind; (kind = load32(c, link)) != 0; link = kind + kNextKind) {
        if (!are_footprints(c, kind)) continue;
        store32(c, link, load32(c, kind + kNextKind));
        store32(c, kind + kNextKind, load32(c, first));
        store32(c, first, kind);
        break;
    }
    g_draw_last(c);
}

}  // namespace

void install_ground_marks(Machine& machine) {
    constexpr const char* kDrawLast = "DL_Draw_DrawLastLayer__20MKDistanceLevelChunkFv";
    g_footprints = machine.symbol("__vt__10FootStepFX");
    g_draw_last = machine.original(kDrawLast);
    machine.replace(kDrawLast, draw_last);
}

}  // namespace purple
