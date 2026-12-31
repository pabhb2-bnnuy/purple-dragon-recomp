#pragma once

#include <cstdint>

namespace purple {

// Sleeps for some nanoseconds without waking late. Windows' usual way to sleep may take up to 15 ms
// more, which is most of a frame.
void precise_sleep(std::uint64_t nanoseconds);

// Asks Windows not to save energy at the cost of this program, as it does with what it believes to
// be in the background.
void prefer_speed();

}  // namespace purple
