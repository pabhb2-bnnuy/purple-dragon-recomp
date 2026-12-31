#include "game/cutscene_skip.h"

#include <stdexcept>
#include <utility>

#include "runtime/console.h"

namespace purple {
namespace {

CutsceneSkip* g_skip = nullptr;

// Seconds from when a cutscene starts until the game lets the player skip it.
constexpr std::uint32_t kWait = 0x8058D788;
constexpr float kUsualWait = 3;

}  // namespace

CutsceneSkip::CutsceneSkip(Machine& machine) {
    const auto replace = [&](const char* name, Function function) {
        const Function original = machine.original(name);
        machine.replace(name, function);
        return original;
    };
    update_cutscene_ = replace("PlayCutsceneUpdate__14CutsceneSystemFv", update_cutscene);
    update_video_ = replace("Update__13UIVideoScreenFv", update_video);
    is_pressed_ = replace("MKInput_Pressed__Fi14MKInputDevices", is_pressed);
    Cpu cpu = machine.make_cpu(0);
    if (loadf(&cpu, kWait) != kUsualWait) {
        throw std::runtime_error("this version of the game has other cutscenes");
    }
    g_skip = this;
}

CutsceneSkip::~CutsceneSkip() { g_skip = nullptr; }

void CutsceneSkip::ask() { asked_until_ = Console::current().seconds() + 1; }

bool CutsceneSkip::take_request() {
    return Console::current().seconds() < std::exchange(asked_until_, 0);
}

// The game skips them itself, with everything that has to happen at the end of each one. We only
// tell it that its button is pressed, and that it does not have to wait.
void CutsceneSkip::update_cutscene(Cpu* c) {
    CutsceneSkip& skip = *g_skip;
    skip.skipping_ = skip.take_request();
    if (skip.skipping_) storef(c, kWait, 0);
    skip.update_cutscene_(c);
    if (skip.skipping_) storef(c, kWait, kUsualWait);
    skip.skipping_ = false;
}

// The videos that are a page of the menus: the logos, and the prologue of a new game. Each one has an
// event for when it ends, which goes to the next page, so we send it before.
void CutsceneSkip::update_video(Cpu* c) {
    // Offsets in the page. The game notes the first button that the player presses, whether it does
    // something in that page or not. It has nothing to do with whether the video is already going away.
    constexpr std::uint32_t kAtTheEnd = 0xC8, kGoingAway = 0xE8, kPressed = 0xFB;
    const std::uint32_t page = c->r[3];
    if (g_skip->take_request() && loadf(c, page + kGoingAway) == 0) {
        store8(c, page + kPressed, 1);
        Machine::call(*c, Machine::current().symbol("Send__7UIEventFv"), {page + kAtTheEnd});
        c->r[3] = page;
    }
    g_skip->update_video_(c);
}

void CutsceneSkip::is_pressed(Cpu* c) {
    if (g_skip->skipping_) {
        c->r[3] = 1;
    } else {
        g_skip->is_pressed_(c);
    }
}

}  // namespace purple
