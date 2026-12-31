#pragma once

#include "runtime/machine.h"

namespace purple {

// Skips cutscenes and videos when the player asks for it. The game can skip those of the levels, with L
// and after three seconds, but never says so. It has no way to skip the prologue. There is one at most.
class CutsceneSkip {
public:
    explicit CutsceneSkip(Machine& machine);
    ~CutsceneSkip();
    CutsceneSkip(const CutsceneSkip&) = delete;
    CutsceneSkip& operator=(const CutsceneSkip&) = delete;

    // Skips the one there is now, or one that starts in a moment: they take some time to load.
    void ask();

private:
    static void update_cutscene(Cpu* c);
    static void update_video(Cpu* c);
    static void is_pressed(Cpu* c);
    [[nodiscard]] bool take_request();

    Function update_cutscene_, update_video_, is_pressed_;
    double asked_until_ = 0;  // by the console's clock
    bool skipping_ = false;   // while the game looks at its buttons to know whether to skip
};

}  // namespace purple
