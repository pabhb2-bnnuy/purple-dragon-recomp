#pragma once

#include <SDL3/SDL.h>

#include "core/shaking.h"

namespace purple {

// Makes a controller shake. If it is not told again in a moment, the controller stops by itself: so it can never go on
// forever, whatever happens to the game.
class PadShaker {
public:
    PadShaker() = default;
    ~PadShaker();
    PadShaker(const PadShaker&) = delete;
    PadShaker& operator=(const PadShaker&) = delete;

    // To call in every frame. If it is another controller, or none, the last one stops.
    void shake(SDL_Gamepad* pad, const Shaking& how);
    // To call before closing one.
    void forget(SDL_Gamepad* pad);

private:
    void look_at(SDL_Gamepad* pad);
    void send(const Shaking& how);

    SDL_Gamepad* pad_ = nullptr;
    void* device_ = nullptr;  // the controller for Windows, if SDL cannot make it shake
    Shaking sent_;
    Uint64 sent_at_ = 0;
};

}  // namespace purple
