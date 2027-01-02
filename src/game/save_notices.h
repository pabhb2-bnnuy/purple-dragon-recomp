#pragma once

#include "runtime/machine.h"

namespace purple {

// Takes the memory card out of what the game says, in all its languages. It still shows its own notice that it saves by
// itself, with its icon. To call before anybody else changes the texts.
void install_save_notices(Machine& machine);

}  // namespace purple
