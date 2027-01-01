#pragma once

#include <array>

#include "runtime/machine.h"

namespace purple {

struct Sun {
    std::array<float, 3> direction{};  // from the camera: to the right, up and ahead
    std::array<float, 3> colour{};     // all 0 if there is none
    std::array<float, 3> place{};      // the same direction, in the world
};

// Where the sun of the level is. The game has what it takes to draw one, but no sky of the disc says
// where it is, so it never does. Most of them do have one painted.
Sun find_sun(Cpu* c, std::uint32_t level);

}  // namespace purple
