#pragma once

#include <array>
#include <vector>

#include "runtime/machine.h"

namespace purple {

// Grass bends out of the way of Spyro and his enemies, and takes a while to stand up again. This also knows where
// they walk on snow and wade in water, so that those keep their tracks and move too.
void install_living_ground(Machine& machine);
void keep_living_ground(bool keep);

// Something that leaves a mark on the ground.
struct Touch {
    std::array<float, 3> place{};  // in the world
    float radius = 0;
    float dent = 0;  // how deep in the snow, up to 1
    float wave = 0;  // how hard it pushes the water. `place` is then on its surface
};

struct Touches {
    float seconds = 0;  // since the last time
    std::vector<Touch> touches;
};

// Those since the last time, and no more than `most`.
Touches take_touches(Cpu* c, std::size_t most);

}  // namespace purple
