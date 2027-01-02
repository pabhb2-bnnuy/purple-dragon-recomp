#pragma once

#include "core/shaking.h"
#include "runtime/machine.h"

namespace purple {

// Knows how much the game wants the controller to shake. It was made for several consoles, and works it out for two
// motors, each with its strength, but the GameCube's controller has only one, which is on or off. There is one at most.
class Rumble {
public:
    explicit Rumble(Machine& machine);
    ~Rumble();
    Rumble(const Rumble&) = delete;
    Rumble& operator=(const Rumble&) = delete;

    // Nothing if the player does not want it, which is an option of the game, or if the game has stopped.
    [[nodiscard]] Shaking now() const;

private:
    static void update(Cpu* c);
    Function update_;
    std::uint32_t motors_, enabled_, muted_, paused_;
    Shaking shaking_;
    double updated_ = 0;  // by the console's clock
};

}  // namespace purple
