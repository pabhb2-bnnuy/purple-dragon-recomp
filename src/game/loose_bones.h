#pragma once

#include "runtime/machine.h"

namespace purple {

// What hangs from characters, like Spyro's crest, is moved by springs. The game moves them once in each frame, and how
// they move depends on how long it is: with short frames they swing much more, and go through his body. So we move them
// as many times as the original did, and show what there is between one time and the next.
void install_loose_bones(Machine& machine);

}  // namespace purple
