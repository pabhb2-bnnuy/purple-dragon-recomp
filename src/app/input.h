#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <utility>
#include <vector>

#include "core/pad_kind.h"
#include "runtime/console.h"

namespace purple {

// Turns the keyboard and any modern controller into the console's controller. All the controllers
// that are connected work at once, so nobody has to choose one.
class Input {
public:
    ~Input();
    void handle(const SDL_Event& event);
    // To call now and then. On some PCs, Windows knows about an Xbox controller but its usual way
    // to read them does not, and SDL waits for it forever: this notices, and reads it another way.
    void look_for_lost_pads();
    [[nodiscard]] PadState read(int port) const;
    // Whether the player has pressed the button to skip cutscenes since the last time that this was
    // called. The console had no such button.
    [[nodiscard]] bool asked_to_skip() { return std::exchange(asked_to_skip_, false); }
    // That of the controller that the player has used last, or GameCube if there is none.
    [[nodiscard]] PadKind pad_kind() const { return kind_; }
    // Whether the buttons of the mouse are for the game.
    void use_mouse(bool use) { uses_mouse_ = use; }

private:
    void open(SDL_JoystickID id);
    void now_uses(SDL_JoystickID id);

    std::vector<SDL_Gamepad*> pads_;
    SDL_JoystickID used_ = 0;
    PadKind kind_ = PadKind::GameCube;
    Uint64 next_look_ = 0;
    int times_lost_ = 0;
    bool other_way_ = false, uses_mouse_ = false, asked_to_skip_ = false;
};

}  // namespace purple
