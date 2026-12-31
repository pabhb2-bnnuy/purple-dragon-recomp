#pragma once

#include "runtime/machine.h"

namespace purple {

// Turns the camera as far as the player moves the mouse. The game only knows about a stick, which
// says how fast to turn. There is one at most.
class MouseCamera {
public:
    explicit MouseCamera(Machine& machine);
    ~MouseCamera();
    MouseCamera(const MouseCamera&) = delete;
    MouseCamera& operator=(const MouseCamera&) = delete;

    // How far to turn, in radians: to look to the right, and to look up.
    void turn(double right, double up);
    // Whether the player has been able to move the camera since the last time that this was called.
    // They cannot in menus or cutscenes.
    [[nodiscard]] bool was_used();

private:
    static void update(Cpu* c);
    static void read_stick(Cpu* c);
    static void get_speed(Cpu* c);
    static void get_yaw_speed(Cpu* c);
    static void get_pitch_speed(Cpu* c);

    Function update_, read_stick_, get_speed_, get_yaw_speed_, get_pitch_speed_;
    double right_ = 0, up_ = 0;
    // While the game moves the camera: what its stick says instead, if the mouse has moved.
    bool turning_ = false, used_ = false;
    double stick_x_ = 0, stick_y_ = 0;
};

}  // namespace purple
