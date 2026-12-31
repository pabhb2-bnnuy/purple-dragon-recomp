#include "app/frame_times.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/slow_notes.h"
#include "graphics/gx_renderer.h"
#include "graphics/gx_thread.h"
#include "runtime/console.h"

namespace purple {

void FrameTimes::add_frame(const Console& console, const GxRenderer& renderer, const GxThread& drawing) {
    const double time = static_cast<double>(SDL_GetTicksNS()) / 1e9;
    if (last_time_ > 0) {
        const double busy = time - last_time_ - (console.idle_time - last_idle_);
        busy_.push_back(busy);
        const std::string notes = SlowNote::take();
        if (busy > 0.005 && busy > 2 * usual_) {
            std::printf("slow frame at %.2f s: %.1f ms (%s)\n", console.seconds(), busy * 1000, notes.c_str());
        }
    }
    last_time_ = time;
    last_idle_ = console.idle_time;
    if (time - time_ < 1 || busy_.empty()) return;

    const auto count = static_cast<double>(busy_.size());
    std::ranges::sort(busy_);
    const auto each = [&](double seconds) { return seconds / count * 1000; };
    usual_ = busy_[busy_.size() / 2];
    const GxRenderer::Stats stats = renderer.stats();
    const double sending = renderer.send_time() - sending_, card = renderer.wait_time() - card_;
    std::printf("times %.0f s: %.1f fps, ms each: %.2f busy (1 in 100 over %.1f, worst %.1f), "
                "%.2f of them waiting for drawing; %.2f drawing, %.2f sending, %.2f waiting for the card; %zu draws, %zu shapes, %zu copies, %zu textures\n",
                console.seconds(), count / (time - time_), each(time - time_ - (console.idle_time - idle_)),
                busy_[busy_.size() * 99 / 100] * 1000, busy_.back() * 1000,
                each(drawing.wait_time() - waiting_), each(drawing.busy_time() - drawing_), each(sending), each(card),
                stats.draws, stats.shapes, stats.copies, stats.textures);
    time_ = time;
    idle_ = console.idle_time;
    sending_ = renderer.send_time();
    card_ = renderer.wait_time();
    waiting_ = drawing.wait_time();
    drawing_ = drawing.busy_time();
    busy_.clear();
}

}  // namespace purple
