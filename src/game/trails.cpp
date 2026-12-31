#include "game/trails.h"

#include "runtime/frame_steps.h"

namespace purple {
namespace {

// Where a kind of trail keeps its list of points, which starts again when it is full.
struct Layout {
    std::uint32_t next;    // offset of the number of the next point, in the trail
    std::uint32_t points;  // offset of the address of the points
    std::uint32_t count, size;
    std::uint32_t visible;  // offset in each point: whether it is in use
};

// Forgets the newest point, so that the game puts it again where it belongs now.
void renew_newest(Cpu* c, std::uint32_t trail, const Layout& layout) {
    const std::uint32_t next = load32(c, trail + layout.next);
    const std::uint32_t newest = (next + layout.count - 1) % layout.count;
    const std::uint32_t visible =
        load32(c, trail + layout.points) + newest * layout.size + layout.visible;
    if (load8(c, visible) == 0) return;
    store8(c, visible, 0);
    store32(c, trail + layout.next, newest);
}

Function g_shaped = nullptr, g_lines = nullptr;

void update_shaped_trail(Cpu* c) {
    constexpr Layout kLayout{0x88, 0x80, 10, 8, 4};
    constexpr std::uint32_t kState = 0xA0, kGrowing = 0x80, kInUse = 0x40;
    const std::uint32_t trail = c->r[3], state = load8(c, trail + kState);
    if (!g_new_count && state & kGrowing && state & kInUse) renew_newest(c, trail, kLayout);
    g_shaped(c);
}

void update_line_trail(Cpu* c) {
    constexpr Layout kLayout{0x18, 0, 20, 0x30, 0x24};
    if (!g_new_count && c->r[4] != 0) renew_newest(c, c->r[4], kLayout);
    g_lines(c);
}

}  // namespace

void install_trails(Machine& machine) {
    constexpr const char* kShaped = "UpdateTrail__13ShapedTrailFXFv";
    constexpr const char* kLines = "UpdateTrail__16LineSegmentTrailFP7LSTrail";
    g_shaped = machine.original(kShaped);
    g_lines = machine.original(kLines);
    machine.replace(kShaped, update_shaped_trail);
    machine.replace(kLines, update_line_trail);
}

}  // namespace purple
