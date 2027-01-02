#include "app/input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace purple {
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

// For cutscenes. On the controller it is View on Xbox, Create or Share on PlayStation.
constexpr SDL_Scancode kSkipKey = SDL_SCANCODE_ESCAPE;
constexpr SDL_GamepadButton kSkipButton = SDL_GAMEPAD_BUTTON_BACK;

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

constexpr Uint16 kMicrosoft = 0x045E;

// Xbox controllers by Bluetooth, when they are read as they are.
constexpr const char* kXboxButtons =
    "a:b0,b:b1,x:b3,y:b4,leftshoulder:b6,rightshoulder:b7,back:b10,start:b11,guide:b12,"
    "leftstick:b13,rightstick:b14,leftx:a0,lefty:a1,rightx:a2,righty:a3,lefttrigger:a5,"
    "righttrigger:a4,dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8";

// What is written on its buttons.
PadKind kind_of(SDL_Gamepad* pad) {
    switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: return PadKind::PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return PadKind::Switch;
    case SDL_GAMEPAD_TYPE_GAMECUBE: return PadKind::GameCube;
    default: return PadKind::Xbox;  // most of those of other brands copy it
    }
}

// Whether Windows has an Xbox controller, whoever reads it.
bool xbox_pad_present() {
#ifdef _WIN32
    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0) return false;
    std::vector<RAWINPUTDEVICELIST> devices(count);
    const UINT found = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    if (found == static_cast<UINT>(-1)) return false;
    devices.resize(found);
    return std::ranges::any_of(devices, [](const RAWINPUTDEVICELIST& device) {
        if (device.dwType != RIM_TYPEHID) return false;
        RID_DEVICE_INFO info{};
        UINT size = info.cbSize = sizeof info;
        if (GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1)) {
            return false;
        }
        constexpr USHORT kGeneric = 1, kGamepad = 5;
        return info.hid.dwVendorId == kMicrosoft && info.hid.usUsagePage == kGeneric &&
               info.hid.usUsage == kGamepad;
    });
#else
    return false;
#endif
}

}  // namespace

Input::~Input() {
    shaker_.shake(nullptr, {});
    for (SDL_Gamepad* pad : pads_) SDL_CloseGamepad(pad);
}

void Input::open(SDL_JoystickID id) {
    if (std::ranges::any_of(pads_, [&](SDL_Gamepad* pad) { return SDL_GetGamepadID(pad) == id; })) return;
    SDL_Gamepad* pad = SDL_OpenGamepad(id);
    if (!pad) return;
    pads_.push_back(pad);
    const char* name = SDL_GetGamepadName(pad);
    std::printf("controller: %s\n", name ? name : "without a name");
    if (used_ == 0) now_uses(id);
}

void Input::now_uses(SDL_JoystickID id) {
    if (id == used_) return;
    const auto pad = std::ranges::find_if(pads_, [&](SDL_Gamepad* p) { return SDL_GetGamepadID(p) == id; });
    used_ = pad == pads_.end() ? 0 : id;
    kind_ = pad == pads_.end() ? PadKind::GameCube : kind_of(*pad);
}

void Input::handle(const SDL_Event& event) {
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
        open(event.gdevice.which);
    } else if (event.type == SDL_EVENT_JOYSTICK_ADDED) {
        const SDL_JoystickID id = event.jdevice.which;
        if (SDL_IsGamepad(id) || SDL_GetJoystickVendorForID(id) != kMicrosoft) return;
        // SDL does not know the buttons of the newest ones read this way.
        char guid[33];
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), guid, sizeof guid);
        const char* name = SDL_GetJoystickNameForID(id);
        std::string plain = name ? name : "Xbox controller";
        std::ranges::replace(plain, ',', ' ');
        if (SDL_SetGamepadMapping(id, (std::string(guid) + "," + plain + "," + kXboxButtons).c_str())) open(id);
    } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
        std::erase_if(pads_, [&](SDL_Gamepad* pad) {
            if (SDL_GetGamepadID(pad) != event.gdevice.which) return false;
            shaker_.forget(pad);
            SDL_CloseGamepad(pad);
            return true;
        });
        if (event.gdevice.which == used_) now_uses(pads_.empty() ? 0 : SDL_GetGamepadID(pads_.back()));
    } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        // Sticks also move a little on their own.
        if (std::abs(event.gaxis.value) <= 16000) return;
        now_uses(event.gaxis.which);
        is_in_hand_ = true;
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        now_uses(event.gbutton.which);
        is_in_hand_ = true;
        if (event.gbutton.button == kSkipButton) asked_to_skip_ = true;
    } else if (event.type == SDL_EVENT_KEY_DOWN) {
        is_in_hand_ = false;
        if (event.key.scancode == kSkipKey && !event.key.repeat) asked_to_skip_ = true;
    }
}

void Input::shake(const Shaking& how) {
    const auto pad = std::ranges::find_if(pads_, [&](SDL_Gamepad* p) { return SDL_GetGamepadID(p) == used_; });
    // Not while the player is in another window.
    const bool can = pad != pads_.end() && is_in_hand_ && SDL_GetKeyboardFocus();
    shaker_.shake(can ? *pad : nullptr, how);
}

void Input::look_for_lost_pads() {
    if (other_way_ || !pads_.empty() || SDL_GetTicks() < next_look_) return;
    next_look_ = SDL_GetTicks() + 1000;
    // It takes a moment from when it is connected until it can be read.
    times_lost_ = xbox_pad_present() ? times_lost_ + 1 : 0;
    if (times_lost_ < 3) return;
    other_way_ = true;
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) std::printf("controller: %s\n", SDL_GetError());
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
    if (uses_mouse_) {
        const SDL_MouseButtonFlags mouse = SDL_GetMouseState(nullptr, nullptr);
        if (mouse & SDL_BUTTON_LMASK) state.buttons |= B;
        if (mouse & SDL_BUTTON_RMASK) state.buttons |= X;
        if (mouse & SDL_BUTTON_MMASK) state.buttons |= Y;
    }
    set_stick(axis(SDL_SCANCODE_A, SDL_SCANCODE_D), axis(SDL_SCANCODE_S, SDL_SCANCODE_W),
              state.stick_x, state.stick_y);
    set_stick(axis(SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT), axis(SDL_SCANCODE_DOWN, SDL_SCANCODE_UP),
              state.camera_x, state.camera_y);

    for (SDL_Gamepad* pad : pads_) {
        const auto value = [&](SDL_GamepadAxis a) {
            return static_cast<float>(SDL_GetGamepadAxis(pad, a)) / 32767.0f;
        };
        for (const PadButton& b : kButtons) {
            if (SDL_GetGamepadButton(pad, b.from)) state.buttons |= b.button;
        }
        set_stick(value(SDL_GAMEPAD_AXIS_LEFTX), -value(SDL_GAMEPAD_AXIS_LEFTY), state.stick_x,
                  state.stick_y);
        set_stick(value(SDL_GAMEPAD_AXIS_RIGHTX), -value(SDL_GAMEPAD_AXIS_RIGHTY), state.camera_x,
                  state.camera_y);
        const float left = std::clamp(value(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), 0.0f, 1.0f);
        const float right = std::clamp(value(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), 0.0f, 1.0f);
        state.left = std::max(state.left, static_cast<std::uint8_t>(left * 255));
        state.right = std::max(state.right, static_cast<std::uint8_t>(right * 255));
        if (left > 0.6f) state.buttons |= L;
        if (right > 0.6f) state.buttons |= R;
    }
    if (state.buttons & L) state.left = 255;
    if (state.buttons & R) state.right = 255;
    return state;
}

}  // namespace purple
