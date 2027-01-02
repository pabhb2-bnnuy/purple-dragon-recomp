#include "app/pad_shaker.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace purple {
namespace {

constexpr Uint64 kLasts = 250, kAgain = 100;  // milliseconds: how long each order lasts, and when it is given again
constexpr Uint64 kShortest = 15;              // between two orders: many controllers go by radio

// An Xbox controller by Bluetooth, when SDL reads it as it is: see Input::look_for_lost_pads. Then SDL cannot make it
// shake, but the controller understands an order written to it.
void* open_xbox(SDL_Gamepad* pad) {
#ifdef _WIN32
    constexpr Uint16 kMicrosoft = 0x045E;
    const char* const path = SDL_GetGamepadPath(pad);
    if (!path || SDL_GetGamepadVendor(pad) != kMicrosoft) return nullptr;
    const std::string_view name = path;
    constexpr std::array<std::string_view, 2> kBluetooth{"{00001812-", "{00001124-"};  // its two kinds of controllers
    if (std::ranges::none_of(kBluetooth, [&](std::string_view kind) { return name.find(kind) != name.npos; })) {
        return nullptr;
    }
    const HANDLE device = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                      nullptr);
    return device == INVALID_HANDLE_VALUE ? nullptr : device;
#else
    (void)pad;
    return nullptr;
#endif
}

void send_xbox(void* device, const Shaking& how) {
#ifdef _WIN32
    const auto percent = [](float strength) { return static_cast<BYTE>(std::lround(strength * 100)); };
    // Order 3, for the two motors inside and not those of the triggers, whose strengths come first. Then the others,
    // how long it lasts, in hundredths of a second, how long it waits, and how many times more.
    const std::array<BYTE, 9> order{3, 0b0011, 0, 0, percent(how.strong), percent(how.weak), kLasts / 10, 0, 0};
    DWORD written = 0;
    WriteFile(device, order.data(), static_cast<DWORD>(order.size()), &written, nullptr);
#else
    (void)device, (void)how;
#endif
}

}  // namespace

PadShaker::~PadShaker() { look_at(nullptr); }

void PadShaker::forget(SDL_Gamepad* pad) {
    if (pad == pad_) look_at(nullptr);
}

void PadShaker::look_at(SDL_Gamepad* pad) {
    if (pad == pad_) return;
    if (pad_ && sent_ != Shaking{}) send({});
#ifdef _WIN32
    if (device_) CloseHandle(device_);
#endif
    pad_ = pad;
    device_ = nullptr;
    if (pad && !SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false)) {
        device_ = open_xbox(pad);
    }
}

void PadShaker::send(const Shaking& how) {
    sent_ = how;
    sent_at_ = SDL_GetTicks();
    if (device_) {
        send_xbox(device_, how);
        return;
    }
    const auto strength = [](float value) { return static_cast<Uint16>(std::lround(value * 65535)); };
    SDL_RumbleGamepad(pad_, strength(how.strong), strength(how.weak), static_cast<Uint32>(kLasts));
}

void PadShaker::shake(SDL_Gamepad* pad, const Shaking& how) {
    look_at(pad);
    if (!pad) return;
    const Uint64 since = SDL_GetTicks() - sent_at_;
    const bool is_still = how == Shaking{};
    if (is_still ? sent_ != Shaking{} : since >= (how == sent_ ? kAgain : kShortest)) send(how);
}

}  // namespace purple
