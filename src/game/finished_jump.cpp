#include "game/finished_jump.h"

namespace purple {
namespace {

Function g_before_moving = nullptr;
std::uint32_t g_move = 0;

// The last thing that the game does before it moves him, or not.
void before_moving(Cpu* c) {
    constexpr std::uint32_t kCanMove = 0x90, kWhere = 0x7C, kInTheAir = 2;  // in Spyro
    const std::uint32_t spyro = c->r[3];
    g_before_moving(c);
    if (load8(c, spyro + kCanMove) != 0 || load32(c, spyro + kWhere) != kInTheAir) return;
    Machine::call(*c, g_move, {spyro});
}

}  // namespace

void install_finished_jump(Machine& machine) {
    constexpr const char* kBefore = "UpdateEvents__5SpyroFv";
    g_before_moving = machine.original(kBefore);
    g_move = machine.symbol("UpdateMovement__5SpyroFv");
    machine.replace(kBefore, before_moving);
}

}  // namespace purple
