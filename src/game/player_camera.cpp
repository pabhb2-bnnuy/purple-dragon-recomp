#include "game/player_camera.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace purple {
namespace {

PlayerCamera* g_camera = nullptr;

void give(Cpu* c, double result) { c->f[1][0] = c->f[1][1] = result; }

}  // namespace

PlayerCamera::PlayerCamera(Machine& machine) {
    const auto replace = [&](const char* name, Function function) {
        const Function original = machine.original(name);
        machine.replace(name, function);
        return original;
    };
    update_ = replace("PlayerAdjustUpdate__11GameCamera2Fv", update);
    read_stick_ = replace("MKInput_GetState__Fi14MKInputDevicesPfPb", read_stick);
    get_speed_ = replace("PlayerAdjustGetRotateSpeed__11GameCamera2Fv", get_speed);
    get_yaw_speed_ = replace("GetPlayerRotateYawMultiplier__10CameraDataFv", get_yaw_speed);
    get_pitch_speed_ = replace("GetPlayerRotatePitchMultiplier__10CameraDataFv", get_pitch_speed);
    g_camera = this;
}

PlayerCamera::~PlayerCamera() { g_camera = nullptr; }

void PlayerCamera::turn(double right, double up) {
    right_ += right;
    up_ += up;
}

bool PlayerCamera::was_used() { return std::exchange(used_, false); }

// The game turns the camera by the stick, times some speeds. If the mouse has moved, all the speeds
// are 1 and the stick says the angle.
void PlayerCamera::update(Cpu* c) {
    // Offsets in the camera. The last one is what the stick said, which goes away little by little.
    constexpr std::uint32_t kYaw = 0x124, kPitchSpeed = 0x284, kStick = 0x280;
    PlayerCamera& self = *g_camera;
    const std::uint32_t camera = c->r[3];
    const double right = std::exchange(self.right_, 0), up = std::exchange(self.up_, 0);
    self.used_ = true;
    self.turning_ = right != 0 || up != 0;
    // Sideways the game never turns it faster than half a turn in a second. What is missing goes after.
    const double before = loadf(c, camera + kYaw);
    const auto turn_more = [&](double times) {
        const double turned = loadf(c, camera + kYaw) - before;
        if (turned != 0) storef(c, camera + kYaw, before + turned * times);
    };
    if (!self.turning_) {
        self.update_(c);
        if (self.stick_speed_ != 1) turn_more(self.stick_speed_);
        return;
    }

    const double most = std::numbers::pi * loadf(c, Machine::current().symbol("gUpdateTimeDelta")) * 0.99;
    self.stick_x_ = std::clamp(right, -most, most);
    // Pushing the stick up takes the camera up, and then it looks down. When it is close to the
    // floor, the game goes slower up and down.
    self.stick_y_ = -up / std::max(static_cast<double>(loadf(c, camera + kPitchSpeed)), 0.1);
    storef(c, camera + kStick, 0);
    self.update_(c);
    self.turning_ = false;
    storef(c, camera + kStick, 0);
    turn_more(right / self.stick_x_);
}

void PlayerCamera::read_stick(Cpu* c) {
    constexpr std::uint32_t kPitch = 0x12, kYaw = 0x13;
    if (g_camera->turning_ && c->r[3] == kYaw) return give(c, g_camera->stick_x_);
    if (g_camera->turning_ && c->r[3] == kPitch) return give(c, g_camera->stick_y_);
    g_camera->read_stick_(c);
}

void PlayerCamera::get_speed(Cpu* c) { g_camera->turning_ ? give(c, 1) : g_camera->get_speed_(c); }
void PlayerCamera::get_yaw_speed(Cpu* c) { g_camera->turning_ ? give(c, 1) : g_camera->get_yaw_speed_(c); }
void PlayerCamera::get_pitch_speed(Cpu* c) {
    if (g_camera->turning_) return give(c, 1);
    g_camera->get_pitch_speed_(c);
    give(c, c->f[1][0] * g_camera->stick_speed_);
}

}  // namespace purple
