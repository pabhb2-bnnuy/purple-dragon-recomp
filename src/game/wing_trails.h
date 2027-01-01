#pragma once

#include "runtime/machine.h"

namespace purple {

// Spyro leaves two ribbons of light in the air when he glides, one with each wing. The game has them for his attacks.
void install_wing_trails(Machine& machine);
void keep_wing_trails(bool keep);

}  // namespace purple
