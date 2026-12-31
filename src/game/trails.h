#pragma once

#include "runtime/machine.h"

namespace purple {

// The trails that Spyro's attacks and other things leave are lists of a few points, and the game
// adds one in every frame. With more frames they would run out of points and become shorter. So
// new points come 30 times a second as always, and in between the newest one follows its owner.
void install_trails(Machine& machine);

}  // namespace purple
