#pragma once

#include <array>
#include <vector>

#include "runtime/machine.h"

namespace purple {

// A light of the level: fire, a crystal, Sparx...
struct NearLight {
    std::array<float, 3> place{};  // in the world
    float reach = 0;               // nothing farther than this gets any of it
    std::array<float, 3> colour{};
};

// Those that are on and nearest to the camera, and no more than `most`.
std::vector<NearLight> find_near_lights(Cpu* c, std::size_t most);

}  // namespace purple
