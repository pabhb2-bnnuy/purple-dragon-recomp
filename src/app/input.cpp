#include "app/input.h"

#include <algorithm>
#include <cmath>

namespace ember {
namespace {

// The console's bits for each button.
enum Button : std::uint16_t {
    Left = 0x1, Right = 0x2, Down = 0x4, Up = 0x8, Z = 0x10, R = 0x20, L = 0x40,
    A = 0x100, B = 0x200, X = 0x400, Y = 0x800, Start = 0x1000
};

struct KeyButton {
    SDL_Scancode key;
    std::uint16_t button;
};
constexpr std::array kKeys{
    KeyButton{SDL_SCANCODE_SPACE, A},      KeyButton{SDL_SCANCODE_J, B},
    KeyButton{SDL_SCANCODE_K, X},          KeyButton{SDL_SCANCODE_L, Y},
    KeyButton{SDL_SCANCODE_RETURN, Start}, KeyButton{SDL_SCANCODE_Q, L},
    KeyButton{SDL_SCANCODE_E, R},          KeyButton{SDL_SCANCODE_LSHIFT, Z},
    KeyButton{SDL_SCANCODE_1, Left},       KeyButton{SDL_SCANCODE_2, Right},
    KeyButton{SDL_SCANCODE_3, Down},       KeyButton{SDL_SCANCODE_4, Up},
};

struct PadButton {
    SDL_GamepadButton from;
    std::uint16_t button;
};
constexpr std::array kButtons{
    PadButton{SDL_GAMEPAD_BUTTON_SOUTH, A},
    PadButton{SDL_GAMEPAD_BUTTON_WEST, B},
    PadButton{SDL_GAMEPAD_BUTTON_EAST, X},
    PadButton{SDL_GAMEPAD_BUTTON_NORTH, Y},
    PadButton{SDL_GAMEPAD_BUTTON_START, Start},
    PadButton{SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, Z},
    PadButton{SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, L},
    PadButton{SDL_GAMEPAD_BUTTON_DPAD_LEFT, Left},
    PadButton{SDL_GAMEPAD_BUTTON_DPAD_RIGHT, Right},
    PadButton{SDL_GAMEPAD_BUTTON_DPAD_DOWN, Down},
    PadButton{SDL_GAMEPAD_BUTTON_DPAD_UP, Up},
};

// The console's sticks do not reach 127.
constexpr float kStickReach = 100;
constexpr float kDeadZone = 0.2f;

void set_stick(float x, float y, std::int8_t& out_x, std::int8_t& out_y) {
    const float length = std::hypot(x, y);
    if (length < kDeadZone) return;
    const float strength = std::min(1.0f, (length - kDeadZone) / (0.95f - kDeadZone)) / length;
    out_x = static_cast<std::int8_t>(x * strength * kStickReach);
    out_y = static_cast<std::int8_t>(y * strength * kStickReach);
}

}  // namespace

Input::~Input() {
    if (pad_) SDL_CloseGamepad(pad_);
}

void Input::handle(const SDL_Event& event) {
    if (event.type == SDL_EVENT_GAMEPAD_ADDED && !pad_) {
        pad_ = SDL_OpenGamepad(event.gdevice.which);
    } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED && pad_ &&
               SDL_GetGamepadID(pad_) == event.gdevice.which) {
        SDL_CloseGamepad(pad_);
        pad_ = nullptr;
    }
}

PadState Input::read(int port) const {
    PadState state;
    if (port != 0) return state;
    state.connected = true;

    const bool* keys = SDL_GetKeyboardState(nullptr);
    const auto axis = [&](SDL_Scancode less, SDL_Scancode more) {
        return static_cast<float>(keys[more]) - static_cast<float>(keys[less]);
    };
    const bool alt = keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT];
    for (const KeyButton& k : kKeys) {
        if (keys[k.key] && !(alt && k.button == Start)) state.buttons |= k.button;
    }
    set_stick(axis(SDL_SCANCODE_A, SDL_SCANCODE_D), axis(SDL_SCANCODE_S, SDL_SCANCODE_W),
              state.stick_x, state.stick_y);
    set_stick(axis(SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT), axis(SDL_SCANCODE_DOWN, SDL_SCANCODE_UP),
              state.camera_x, state.camera_y);

    if (pad_) {
        const auto value = [&](SDL_GamepadAxis a) {
            return static_cast<float>(SDL_GetGamepadAxis(pad_, a)) / 32767.0f;
        };
        for (const PadButton& b : kButtons) {
            if (SDL_GetGamepadButton(pad_, b.from)) state.buttons |= b.button;
        }
        set_stick(value(SDL_GAMEPAD_AXIS_LEFTX), -value(SDL_GAMEPAD_AXIS_LEFTY), state.stick_x,
                  state.stick_y);
        set_stick(value(SDL_GAMEPAD_AXIS_RIGHTX), -value(SDL_GAMEPAD_AXIS_RIGHTY), state.camera_x,
                  state.camera_y);
        const float left = value(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
        const float right = value(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
        state.left = static_cast<std::uint8_t>(std::clamp(left, 0.0f, 1.0f) * 255);
        state.right = static_cast<std::uint8_t>(std::clamp(right, 0.0f, 1.0f) * 255);
        if (left > 0.6f) state.buttons |= L;
        if (right > 0.6f) state.buttons |= R;
    }
    if (state.buttons & L) state.left = 255;
    if (state.buttons & R) state.right = 255;
    return state;
}

}  // namespace ember
