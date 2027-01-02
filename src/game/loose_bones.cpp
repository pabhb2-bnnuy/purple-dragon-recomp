#include "game/loose_bones.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <utility>

#include "runtime/console.h"
#include "runtime/frame_steps.h"

namespace purple {
namespace {

using Vector = std::array<double, 3>;

Vector plus(const Vector& a, const Vector& b, double times = 1) {
    return {a[0] + b[0] * times, a[1] + b[1] * times, a[2] + b[2] * times};
}
Vector minus(const Vector& a, const Vector& b) { return plus(a, b, -1); }
double length(const Vector& a) { return std::hypot(a[0], a[1], a[2]); }

Vector read_vector(Cpu* c, std::uint32_t at) { return {loadf(c, at), loadf(c, at + 4), loadf(c, at + 8)}; }
void write_vector(Cpu* c, std::uint32_t at, const Vector& v) {
    for (std::uint32_t i = 0; i < 3; ++i) storef(c, at + i * 4, v[i]);
}

// What a model says of a bone.
struct Settings {
    Vector force{};
    double length = 0, stiffness = 0, damping = 0;
    bool is_rigid = false;  // it turns, but is always as long
};

// The end of a bone.
struct End {
    Vector place{}, before{};     // after the last two steps
    std::array<Vector, 3> off{};  // how far from where it wants to be, after the last three
    Vector wanted{}, speed{};     // where it wants to be, in the last frame, and how fast that moves
    Vector shown{};
    double part = 0;  // of the next step that has passed
    double time = 0;  // of the last frame, by the console's clock
};
std::unordered_map<std::uint32_t, End> g_ends;

Function g_update = nullptr;

// One step of the original, which was this long at 30 frames a second.
void step(End& end, const Settings& s, const Vector& root, double seconds) {
    const double stiffness = std::min(s.stiffness, 1 / (seconds * seconds)), damping = std::min(s.damping, 1 / seconds);
    Vector speed = minus(end.place, end.before);
    for (double& x : speed) x /= seconds;
    Vector push = plus(s.force, speed, -damping);
    push = plus(push, minus(end.wanted, end.place), stiffness);
    speed = plus(speed, push, seconds);
    end.before = end.place;
    end.place = plus(end.place, speed, seconds);
    if (s.is_rigid) {
        const Vector way = minus(end.place, root);
        if (length(way) > 0) end.place = plus(root, way, s.length / length(way));
    }
    end.off = {end.off[1], end.off[2], minus(end.place, end.wanted)};
}

// The game still turns the bone, but finds its end already in its place, and no spring.
void update(Cpu* c) {
    constexpr std::uint32_t kStep = 0x805884B8;  // how long the frame is, in seconds
    constexpr std::uint32_t kPlace = 0, kBefore = 0x10, kSettings = 0x20;
    constexpr std::uint32_t kForce = 0x40, kFlags = 0x72, kLength = 0x74, kStiffness = 0x78, kDamping = 0x7C;
    constexpr std::uint32_t kStack = 0x7A0, kRoot = 0x588, kWanted = 0x5A8;  // what it leaves there
    const std::uint32_t bone = c->r[3], settings = load32(c, bone + kSettings);
    const double seconds = loadf(c, kStep);
    if (g_frame_length >= 1 || !(seconds > 0)) return g_update(c);

    const Settings s{read_vector(c, settings + kForce), loadf(c, settings + kLength), loadf(c, settings + kStiffness),
                     loadf(c, settings + kDamping), (load16(c, settings + kFlags) & 0x1E) != 0};
    End& end = g_ends[bone];
    const double now = Console::current().seconds();
    // The game puts it somewhere else when the character appears in another place.
    const Vector found = read_vector(c, bone + kPlace);
    const bool is_new = now - std::exchange(end.time, now) > 0.1 || length(minus(found, end.shown)) > 0.01;
    const double t = end.part;
    Vector off{};
    for (std::size_t i = 0; i < 3; ++i) {  // a curve without corners
        off[i] = end.off[0][i] * (1 - t) * (1 - t) / 2 + end.off[1][i] * (0.5 + t - t * t) + end.off[2][i] * t * t / 2;
    }
    const Vector place = is_new ? found : plus(plus(end.wanted, end.speed, seconds), off);
    write_vector(c, bone + kPlace, place);
    write_vector(c, bone + kBefore, place);
    write_vector(c, settings + kForce, {});
    storef(c, settings + kStiffness, 0);
    storef(c, settings + kDamping, 0);
    const std::uint32_t stack = c->r[1] - (c->r[1] & 15) - kStack;
    g_update(c);
    write_vector(c, settings + kForce, s.force);
    storef(c, settings + kStiffness, s.stiffness);
    storef(c, settings + kDamping, s.damping);

    end.shown = read_vector(c, bone + kPlace);
    const Vector wanted = read_vector(c, stack + kWanted);
    end.speed = minus(wanted, std::exchange(end.wanted, wanted));
    for (double& x : end.speed) x /= seconds;
    constexpr double kFastest = 10000;  // otherwise it is in another place at once
    if (is_new || !(length(end.speed) < kFastest)) {
        end.place = end.before = end.shown;
        end.off.fill(is_new ? minus(end.shown, wanted) : Vector{});
        if (!is_new) end.place = end.before = wanted;
        end.speed = {};
        end.part = 0;
        return;
    }
    end.part += g_frame_length;
    if (end.part < 1) return;
    end.part -= 1;
    step(end, s, read_vector(c, stack + kRoot), seconds / g_frame_length);
}

}  // namespace

void install_loose_bones(Machine& machine) {
    g_update = machine.original("Update__13MKDynamicBoneFv");
    machine.replace("Update__13MKDynamicBoneFv", update);
}

}  // namespace purple
