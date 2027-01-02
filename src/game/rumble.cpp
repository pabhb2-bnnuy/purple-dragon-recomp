#include "game/rumble.h"

#include <algorithm>

#include "runtime/console.h"
#include "runtime/frame_steps.h"

namespace purple {
namespace {

Rumble* g_rumble = nullptr;

// What the game keeps for the motors of each controller, and we only look at the first one: how strong the strong one is,
// whether the weak one is on, and what decides that.
constexpr std::uint32_t kStrong = 0, kWeakIsOn = 4, kWeakSum = 8;

}  // namespace

Rumble::Rumble(Machine& machine)
    : update_(machine.original("MKRumble_Update__Fv")),
      motors_(machine.symbol("ves")),
      enabled_(machine.symbol("MKRumble_bEnabled")),
      muted_(machine.symbol("MKRumble_bMuted")),
      paused_(machine.symbol("vibrationPaused")) {
    machine.replace("MKRumble_Update__Fv", update);
    g_rumble = this;
}

Rumble::~Rumble() { g_rumble = nullptr; }

Shaking Rumble::now() const {
    constexpr double kTooLong = 0.25;  // without an update, such as while a level loads
    return Console::current().seconds() - updated_ < kTooLong ? shaking_ : Shaking{};
}

// The weak motor was only on or off too, in some consoles, so the game turns it on in some frames and not in others: it
// adds its strength to a sum, and takes one away when the motor is on. That says what the strength was.
void Rumble::update(Cpu* c) {
    Rumble& self = *g_rumble;
    const double before = loadf(c, self.motors_ + kWeakSum);
    self.update_(c);
    self.updated_ = Console::current().seconds();
    self.shaking_ = {};
    if (!load8(c, self.enabled_) || load8(c, self.muted_) || load8(c, self.paused_)) return;
    const double added = (loadf(c, self.motors_ + kWeakSum) - before) / g_frame_length;
    const double weak = added + (load8(c, self.motors_ + kWeakIsOn) ? 1 : 0);
    self.shaking_ = {static_cast<float>(std::clamp(loadf(c, self.motors_ + kStrong), 0.0, 1.0)),
                     static_cast<float>(std::clamp(weak, 0.0, 1.0))};
    if (self.shaking_.weak < 0.01f) self.shaking_.weak = 0;  // what is lost in the sum
}

}  // namespace purple
