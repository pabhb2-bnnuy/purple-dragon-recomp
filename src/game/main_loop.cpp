#include "game/main_loop.h"

#include <algorithm>

#include "core/slow_notes.h"
#include "game/drawing_marks.h"
#include "game/far_view.h"
#include "game/film_camera.h"
#include "game/finished_jump.h"
#include "game/ground_marks.h"
#include "game/living_ground.h"
#include "game/loose_bones.h"
#include "game/save_notices.h"
#include "game/shade_casters.h"
#include "game/spyro_speed.h"
#include "game/trails.h"
#include "game/wing_trails.h"
#include "runtime/frame_steps.h"

namespace purple {
namespace {

MainLoop* g_loop = nullptr;

// Some things divide by the length of the frame, so it is never 0.
constexpr double kShortestStep = 1e-5;
constexpr double kOriginalStep = 1.0 / 30;

std::uint32_t call(Cpu* c, const char* name, std::initializer_list<std::uint32_t> arguments = {}) {
    return Machine::call(*c, Machine::current().symbol(name), arguments);
}

}  // namespace

MainLoop::MainLoop(Console& console) : console_(console) {
    Machine& m = console.machine();
    time_step_ = m.symbol("gUpdateTimeDelta");
    frame_counter_ = m.symbol("gFrameCounter");
    picture_ = m.symbol("pBuffer");
    dynamic_bones_ = m.symbol("gDynamicBones");
    cloth_ = m.symbol("gClothManager");
    last_idle_ = m.symbol("gMKLastIdleTime");
    m.replace("System_Update_Normal__Fv", update);
    m.replace("GPDoneRender__Fv", finish_frame);
    install_drawing_marks(m);
    install_far_view(m);
    install_shade_casters(m);
    install_film_camera(m);
    install_ground_marks(m);
    install_living_ground(m);
    install_trails(m);
    install_wing_trails(m);
    install_spyro_speed(m);
    install_loose_bones(m);
    install_finished_jump(m);
    install_save_notices(m);
    g_loop = this;
}

MainLoop::~MainLoop() { g_loop = nullptr; }

// Advances the game. Returns whether it wants to end.
void MainLoop::update(Cpu* c) {
    const SlowNote note("the game itself");
    MainLoop& loop = *g_loop;
    const double step =
        std::max(to_seconds(loop.clock_.tick(loop.console_.nanoseconds())), kShortestStep);
    storef(c, loop.time_step_, step);
    g_frame_length = step / kOriginalStep;
    // Counts as close to each 30th of a second as the frames allow.
    loop.since_count_ += step;
    g_new_count = loop.since_count_ >= kOriginalStep - step / 2 ? 1 : 0;
    if (g_new_count) loop.since_count_ = std::min(loop.since_count_ - kOriginalStep, kOriginalStep);

    call(c, "MKMaterialInternal_Update__Fv");
    call(c, "MKWidget_Update__Fv");
    if (call(c, "Game_Update__Fv") != 0) {
        c->r[3] = 1;
        return;
    }
    call(c, "MKInput_DespatchEvents__Fv");
    call(c, "UpdateGlobalCollisionPrims__7MKClothFv");
    call(c, "Update__19MKDynamicBoneSystemFv", {loop.dynamic_bones_});
    call(c, "Update__14MKClothManagerFv", {loop.cloth_});
    store32(c, loop.frame_counter_, load32(c, loop.frame_counter_) + 1);
    c->r[3] = 0;
}

// Shows what was drawn, when it is time.
void MainLoop::finish_frame(Cpu* c) {
    MainLoop& loop = *g_loop;
    // Videos keep the pictures they are showing until they are told that they were drawn.
    if (load32(c, Machine::current().symbol("THP_Initialized")) == 0) call(c, "GXSetDrawDone");
    const std::uint64_t now = loop.console_.nanoseconds();
    loop.console_.sleep_until(now + loop.limiter_.wait_time(now));
    // The game looks at when it last had nothing to do, and waits for the screen if it was long ago.
    store32(c, loop.last_idle_, call(c, "OSGetTick"));
    call(c, "GXWaitDrawDone");
    call(c, "GXCopyDisp", {loop.picture_, 1});
    call(c, "GXSetDrawSync", {0});
    call(c, "GXInvalidateVtxCache");
    call(c, "GXInvalidateTexAll");
    if (loop.on_frame) loop.on_frame();
}

}  // namespace purple
