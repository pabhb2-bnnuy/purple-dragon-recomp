#include "game/ground_marks.h"

namespace purple {
namespace {

// What a part of the level leaves for the end is a list of kinds of things, and each kind has a list
// of the things to draw.
constexpr std::uint32_t kFirstKind = 0x2D48;                // offset in the part of the level
constexpr std::uint32_t kNextKind = 0x48, kThings = 0x54;  // offsets in a kind
constexpr std::uint32_t kKind = 0, kFunctions = 0x44;      // offsets in a thing

// Offsets in the kind of the footprints: what the steps raise from wood, earth and snow.
constexpr std::uint32_t kRaised[] = {0x60, 0x64, 0x68};

Function g_draw_last = nullptr;
std::uint32_t g_footprints = 0;

std::uint32_t find_footprints(Cpu* c, std::uint32_t first) {
    for (std::uint32_t kind = load32(c, first); kind != 0; kind = load32(c, kind + kNextKind)) {
        const std::uint32_t thing = load32(c, kind + kThings);
        if (thing != 0 && load32(c, thing + kFunctions) == g_footprints) return kind;
    }
    return 0;
}

// Only if it is in the list: what cannot be seen is not.
void move_to_front(Cpu* c, std::uint32_t first, std::uint32_t wanted) {
    // `link` is where the address of `kind` is.
    for (std::uint32_t link = first, kind; (kind = load32(c, link)) != 0; link = kind + kNextKind) {
        if (kind != wanted) continue;
        store32(c, link, load32(c, kind + kNextKind));
        store32(c, kind + kNextKind, load32(c, first));
        store32(c, first, kind);
        return;
    }
}

void draw_last(Cpu* c) {
    const std::uint32_t first = c->r[3] + kFirstKind;
    if (const std::uint32_t footprints = find_footprints(c, first)) {
        for (const std::uint32_t offset : kRaised) {
            const std::uint32_t raised = load32(c, footprints + offset);
            if (raised != 0) move_to_front(c, first, load32(c, raised + kKind));
        }
        move_to_front(c, first, footprints);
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
