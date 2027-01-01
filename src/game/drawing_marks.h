#pragma once

#include <array>

#include "runtime/machine.h"

namespace purple {

// Makes the game say, among what it draws, when only particles and the like are left, and which
// shapes are particles, shadows and glow. Our enhancements need it. See core/drawing_marks.h.
void install_drawing_marks(Machine& machine);
// It does not say it until someone wants to know.
void send_drawing_marks(bool wanted);
// Before what draws grass: how it bends, as in gx.hlsl. And then for each kind, whether it does.
void start_grass(Cpu* c, const std::array<float, 256>& rows);
void let_grass_bend(Cpu* c, bool bends);

}  // namespace purple
