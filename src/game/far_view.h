#pragma once

#include "runtime/machine.h"

namespace purple {

// The console was not fast enough to draw every fence, plant and stone, so the far ones are missing,
// and the fog hides it. This draws them from farther away, with the fog farther too.
void install_far_view(Machine& machine);
// Until someone wants it, everything is as it was.
void see_farther(bool wanted);

}  // namespace purple
