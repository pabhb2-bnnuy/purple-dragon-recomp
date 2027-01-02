#pragma once

#include "runtime/machine.h"

namespace purple {

// Levels can tell Spyro not to move, as when he has to look for Sparx at the start. If he was jumping just then, the game
// left him in the air, where the camera cannot look up or down: so nobody could find Sparx, or do anything else. Now he
// falls first.
void install_finished_jump(Machine& machine);

}  // namespace purple
