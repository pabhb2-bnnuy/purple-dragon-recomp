#pragma once

#include "runtime/machine.h"

namespace purple {

// The game leaves fire, smoke and sparks for the end of each picture, and Spyro's footprints too,
// in no special order. So the footprints could come after the fire and cover it, as they did in the
// original. They are on the ground: this draws them before the rest.
void install_ground_marks(Machine& machine);

}  // namespace purple
