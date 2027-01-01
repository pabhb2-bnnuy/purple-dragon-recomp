#pragma once

#include "runtime/machine.h"

namespace purple {

// The game leaves fire, smoke and sparks for the end of each picture, and also Spyro's footprints
// and the earth, snow and dust that his steps raise, in no special order. So these could come after
// the fire and cover it, as they did in the original. This draws first what is on the ground, then
// what comes out of it, and then the rest.
void install_ground_marks(Machine& machine);

}  // namespace purple
