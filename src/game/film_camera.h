#pragma once

#include "runtime/machine.h"

namespace purple {

// From how far to how far from the camera things are in focus, or 0 if this is not a cutscene.
struct Focus {
    float near = 0, far = 0;
};

// Follows the camera and the characters of the cutscenes that are drawn by the game.
void install_film_camera(Machine& machine);
Focus film_focus();
bool is_cutscene();

}  // namespace purple
