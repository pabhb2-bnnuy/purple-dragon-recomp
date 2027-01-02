#include "game/wing_trails.h"

#include <algorithm>
#include <array>
#include <utility>

namespace purple {
namespace {

constexpr std::uint32_t kSpyro = 0x10;                     // offset in his state
constexpr std::uint32_t kEffects = 0x264;                  // in Spyro
constexpr std::array<std::uint32_t, 2> kTrails{0xC8, 0xCC};  // in his effects

using Colour = std::array<float, 3>;
constexpr Colour kViolet{0.5f, 0.12f, 1}, kNotViolet{0.45f, 0.9f, 0};

Function g_update = nullptr, g_exit = nullptr;
std::uint32_t g_begin = 0, g_end = 0, g_is_active = 0;
Function g_draw = nullptr, g_start_shape = nullptr;
bool g_drawing = false;
std::array<std::uint32_t, 2> g_violet{};  // those that have something of ours in the air
bool g_keep = false, g_on = false;  // whether the trails that there are now are ours

std::array<std::uint32_t, 2> find_trails(Cpu* c, std::uint32_t state) {
    const std::uint32_t effects = load32(c, load32(c, state + kSpyro) + kEffects);
    return {load32(c, effects + kTrails[0]), load32(c, effects + kTrails[1])};
}

void begin_trails(Cpu* c, std::uint32_t state) {
    const std::uint32_t stack = c->r[1], colour = (stack - 0x20) & ~0xFu;
    for (std::uint32_t i = 0; i < 4; ++i) storef(c, colour + i * 4, i < 3 ? kViolet[i] : 1);
    c->r[1] = colour - 0x20;
    for (const std::uint32_t trail : find_trails(c, state)) {
        if (Machine::call(*c, g_is_active, {trail}) & 0xFF) continue;
        Machine::call(*c, g_begin, {trail, colour});
    }
    c->r[1] = stack;
    g_on = true;
    g_violet = find_trails(c, state);
}

void end_trails(Cpu* c, std::uint32_t state) {
    if (!g_on) return;
    g_on = false;
    for (const std::uint32_t trail : find_trails(c, state)) Machine::call(*c, g_end, {trail});
}

// In each frame of the glide.
void update_glide(Cpu* c) {
    const std::uint32_t state = c->r[3];
    g_update(c);
    g_keep ? begin_trails(c, state) : end_trails(c, state);
}

void exit_glide(Cpu* c) {
    const std::uint32_t state = c->r[3];
    g_exit(c);
    end_trails(c, state);
}

// The game adds the light of its ribbons to the picture, and before a pale sky that is white. So ours are drawn twice:
// first they take away from what is behind the colours that violet does not have.
std::uint32_t read_mix(Cpu* c) { return load32(c, load32(c, Machine::current().symbol("__GXData")) + 0x1D0); }

void set_mix(Cpu* c, std::uint32_t mix) {
    constexpr std::uint32_t kQueue = 0xCC008000;  // where the chip gets its commands from
    store8(c, kQueue, 0x61);
    store32(c, kQueue, mix);
}

// The game sets its own mix just before this, for the first shape of a material.
void start_shape(Cpu* c) {
    constexpr std::uint32_t kFactors = 0x7E0, kTakeAway = 3 << 5;  // nothing, and what the colour leaves
    if (g_drawing) set_mix(c, (read_mix(c) & ~kFactors) | kTakeAway);
    g_start_shape(c);
}

// The colour of each of its ribbons. The fourth number is how much there is left of it. Says whether there are any.
bool paint(Cpu* c, std::uint32_t trail, const Colour& colour) {
    constexpr std::uint32_t kRibbons = 0x58, kColour = 8;
    bool any = false;
    for (std::uint32_t i = 0; i < 6; ++i) {
        const std::uint32_t ribbon = load32(c, trail + kRibbons + i * 4);
        if (ribbon == 0) continue;
        any = true;
        const double left = loadf(c, ribbon + kColour + 12);
        for (std::uint32_t n = 0; n < 3; ++n) storef(c, ribbon + kColour + n * 4, colour[n] * left);
    }
    return any;
}

void draw_trail(Cpu* c) {
    const std::uint32_t trail = c->r[3];
    const auto which = static_cast<std::size_t>(std::ranges::find(g_violet, trail) - g_violet.begin());
    if (which < g_violet.size()) {
        if (!paint(c, trail, kNotViolet) && !g_on) g_violet[which] = 0;
        g_drawing = true;
        g_draw(c);
        g_drawing = false;
        set_mix(c, read_mix(c));
        paint(c, trail, kViolet);
        c->r[3] = trail;
    }
    g_draw(c);
}

}  // namespace

void keep_wing_trails(bool keep) { g_keep = keep; }

void install_wing_trails(Machine& machine) {
    constexpr const char* kUpdate = "GlideUpdate__14SpyroFallStateFv";
    constexpr const char* kExit = "GlideExit__14SpyroFallStateFv";
    g_update = machine.original(kUpdate);
    g_exit = machine.original(kExit);
    machine.replace(kUpdate, update_glide);
    machine.replace(kExit, exit_glide);
    constexpr const char* kDraw = "Draw__16LineSegmentTrailFv";
    constexpr const char* kStartShape = "MKMaterial_RenderVerticesBegin__Fi";
    g_draw = machine.original(kDraw);
    g_start_shape = machine.original(kStartShape);
    machine.replace(kDraw, draw_trail);
    machine.replace(kStartShape, start_shape);
    g_begin = machine.symbol("BeginTrail__16LineSegmentTrailFRC9MKVector4");
    g_end = machine.symbol("EndTrail__16LineSegmentTrailFv");
    g_is_active = machine.symbol("TrailActive__16LineSegmentTrailFv");
}

}  // namespace purple
