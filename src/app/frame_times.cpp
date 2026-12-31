#include "app/frame_times.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>

#include "graphics/gx_renderer.h"
#include "runtime/console.h"

namespace ember {

void FrameTimes::update(const Console& console, const GxRenderer& renderer) {
    if (renderer.frames() == last_frame_) return;
    const double time = static_cast<double>(SDL_GetTicksNS()) / 1e9;
    if (last_frame_ > 0) {
        longest_ = std::max(longest_, time - last_time_ - (console.idle_time - last_idle_));
    }
    last_frame_ = renderer.frames();
    last_time_ = time;
    last_idle_ = console.idle_time;
    if (time - time_ < 1) return;

    const auto count = static_cast<double>(renderer.frames() - frames_);
    const auto each = [&](double seconds) { return seconds / count * 1000; };
    const GxRenderer::Stats stats = renderer.stats();
    std::printf("times %.0f s: %.1f fps, ms each: %.1f busy (worst %.1f), %.1f sending, %.1f waiting for "
                "the card; %zu draws, %zu shapes, %zu copies, %zu textures\n",
                console.seconds(), count / (time - time_), each(time - time_ - (console.idle_time - idle_)),
                longest_ * 1000, each(renderer.send_time() - sending_), each(renderer.wait_time() - waiting_),
                stats.draws, stats.shapes, stats.copies, stats.textures);
    frames_ = renderer.frames();
    time_ = time;
    idle_ = console.idle_time;
    sending_ = renderer.send_time();
    waiting_ = renderer.wait_time();
    longest_ = 0;
}

}  // namespace ember
