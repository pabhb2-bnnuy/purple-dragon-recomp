#pragma once

#include <SDL3/SDL.h>

#include "runtime/console.h"

namespace ember {

// Turns the keyboard and any modern controller into the console's controller.
class Input {
public:
    ~Input();
    void handle(const SDL_Event& event);
    [[nodiscard]] PadState read(int port) const;

private:
    SDL_Gamepad* pad_ = nullptr;
};

}  // namespace ember
