#pragma once

#include <array>

#include "runtime/machine.h"

namespace purple {

// The game only draws what the camera may see. But what is behind it, or to the side, can give shade to
// what is in front. This makes it also draw the ground, rocks and trees whose shade may be in the picture.
void install_shade_casters(Machine& machine);
// Until someone wants it, everything is as it was.
void keep_shade_casters(bool wanted);
// Where the sun of this picture is, as a direction of the world of length 1, or all 0 if there is none.
void set_shade_direction(const std::array<float, 3>& to_sun);

}  // namespace purple
