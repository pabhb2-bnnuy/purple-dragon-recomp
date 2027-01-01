#include "game/spyro_speed.h"

#include <utility>

#include "runtime/frame_steps.h"

namespace purple {
namespace {

constexpr std::uint32_t kSpeed = 0x338, kKept = 0x388;  // offsets in Spyro

// The most that a speed may change in a second when the game wants it to change at once. In one of
// the original's frames that was more than it ever needed, but in a short one it can be too little:
// Spyro would go past the ledge that he grabs, come back, and go past it again.
constexpr double kAtOnce = 540000;

Function g_set_speed = nullptr;
bool g_every_frame = false;  // whether what is asking for a speed does it in every frame

// The game goes (1 - kept) of the way. This brings the wanted speed closer to the one he has, so
// that after a 30th of a second he has gone as far as in one of the original's frames.
void set_speed(Cpu* c) {
    const std::uint32_t spyro = c->r[3], wanted = c->r[4], stack = c->r[1];
    if (c->f[1][0] >= kAtOnce && g_frame_length < 1) {
        c->f[1][0] = c->f[1][1] = c->f[1][0] / g_frame_length;
    }
    const double kept = loadf(c, spyro + kKept);
    if (!g_every_frame || kept <= 0 || kept >= 1 || g_frame_length >= 1) return g_set_speed(c);

    const double share = each_frame_blend(1 - kept) / (1 - kept);
    const std::uint32_t closer = stack - 0x10;
    for (const std::uint32_t axis : {0u, 4u, 8u}) {
        const double now = loadf(c, spyro + kSpeed + axis), then = loadf(c, wanted + axis);
        storef(c, closer + axis, axis == 4 ? then : now + (then - now) * share);  // not up or down
    }
    c->r[1] = stack - 0x20;
    c->r[4] = closer;
    store32(c, c->r[1], stack);
    g_set_speed(c);
    c->r[1] = stack;
}

// Marks a function of the game that asks for a speed in every frame.
template <int N>
void every_frame(Machine& machine, const char* name) {
    static Function original = nullptr;
    original = machine.original(name);
    machine.replace(name, [](Cpu* c) {
        const bool before = std::exchange(g_every_frame, true);
        original(c);
        g_every_frame = before;
    });
}

}  // namespace

void install_spyro_speed(Machine& machine) {
    constexpr const char* kSetSpeed = "SetDesiredVelocity__5SpyroFRC9MKVector3f";
    g_set_speed = machine.original(kSetSpeed);
    machine.replace(kSetSpeed, set_speed);
    every_frame<0>(machine, "SetDesiredVelocityHoriz__5SpyroFRC9MKVector3f");
    every_frame<1>(machine, "JumpCommonUpdate__14SpyroJumpStateFv");
}

}  // namespace purple
