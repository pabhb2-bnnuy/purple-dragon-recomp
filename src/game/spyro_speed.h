#pragma once

#include "runtime/machine.h"

namespace purple {

// In the air, Spyro does not take the speed that the stick asks for at once: he keeps half of the
// one he had, in each frame. At 240 frames a second he would hardly keep any. The same function
// also gives him his push when he jumps, which happens once and has to stay as it is. And what the
// game wants to happen at once has to fit in one frame, however short it is.
void install_spyro_speed(Machine& machine);

}  // namespace purple
