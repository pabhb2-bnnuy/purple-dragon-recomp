#include "game/film_camera.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "runtime/console.h"

namespace purple {
namespace {

using Vector = std::array<float, 3>;

Function g_start = nullptr, g_end = nullptr, g_move_camera = nullptr, g_move_actors = nullptr;
bool g_playing = false;
std::uint32_t g_camera = 0;  // the one of the cutscene, in the game's memory
Vector g_place{}, g_ahead{};
double g_time = 0;
Focus g_focus;

Vector read_vector(Cpu* c, std::uint32_t at) {
    return {static_cast<float>(loadf(c, at)), static_cast<float>(loadf(c, at + 4)),
            static_cast<float>(loadf(c, at + 8))};
}
Vector minus(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float length(const Vector& a) { return std::sqrt(dot(a, a)); }

void start(Cpu* c) {
    g_playing = true;
    g_camera = 0;
    g_focus = {};
    g_start(c);
}

void end(Cpu* c) {
    g_playing = false;
    g_camera = 0;
    g_focus = {};
    g_end(c);
}

void move_camera(Cpu* c) {
    g_camera = c->r[3];
    g_move_camera(c);
}

// The model of a character of the cutscene, or 0.
std::uint32_t model_of(Cpu* c, std::uint32_t actor) {
    constexpr std::uint32_t kAnimation = 0x38, kModel = 0x3C, kFlags = 0x40;
    const std::uint32_t flags = load32(c, actor + kFlags);
    if (flags & 4) return 0;  // it has none
    if (flags & 8) return load32(c, actor + kModel);
    const std::uint32_t animation = load32(c, actor + kAnimation);
    return animation ? load32(c, animation + 8) : 0;
}

// How near and how far each character that can be seen is.
std::vector<Focus> find_characters(Cpu* c, std::uint32_t list) {
    constexpr std::uint32_t kActorSize = 0x138, kTurn = 0x10, kPlace = 0x40;  // the last two, of a model
    constexpr std::uint32_t kShape = 0x30, kLowest = 0x30, kSize = 0x40;
    constexpr float kLargest = 900;  // larger ones are trains and the like
    std::vector<Focus> found;
    const std::uint32_t count = std::min(load32(c, list), 64u), actors = load32(c, list + 4);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t model = model_of(c, actors + i * kActorSize);
        const std::uint32_t data = model ? load32(c, model) : 0;
        const std::uint32_t shape = data ? load32(c, data + kShape) : 0;
        if (shape == 0) continue;
        const Vector lowest = read_vector(c, shape + kLowest), size = read_vector(c, shape + kSize);
        Vector middle = read_vector(c, model + kPlace);
        for (std::uint32_t row = 0; row < 3; ++row) {
            const Vector axis = read_vector(c, model + kTurn + row * 0x10);
            for (std::size_t k = 0; k < 3; ++k) middle[k] += axis[k] * (lowest[row] + size[row] / 2);
        }
        const float radius = length(size) / 2;
        const Vector way = minus(middle, g_place);
        const float away = dot(way, g_ahead), aside = std::sqrt(std::max(dot(way, way) - away * away, 0.0f));
        if (!(radius > 0) || radius > kLargest || away < radius * 0.3f || aside > away * 0.8f) continue;
        found.push_back({std::max(away - radius * 0.6f, 20.0f), away + radius * 0.6f});
    }
    return found;
}

// Whoever made the cutscene chose what the camera looks at, but it is not always who speaks: it may be a place
// behind. So all the characters that are near are in focus too.
Focus find_focus(Cpu* c, std::uint32_t list, float looks) {
    constexpr float kTogether = 5;  // times farther than the first one
    const auto middle = [](const Focus& who) { return (who.near + who.far) / 2; };
    std::vector<Focus> characters = find_characters(c, list);
    if (characters.empty()) return {1, looks};  // perhaps someone is before it: nothing there is blurred
    std::ranges::sort(characters, {}, middle);
    Focus focus = characters.front();
    const float first = middle(focus);
    for (const Focus& other : characters) {
        if (middle(other) > first * kTogether) break;
        focus = {std::min(focus.near, other.near), std::max(focus.far, other.far)};
    }
    // The same with what it looks at. If that is far behind them, at least it is not so blurred.
    if (looks < first * kTogether) focus.far = std::max(focus.far, looks * 1.1f);
    else focus.far = std::pow(focus.far, 0.6f) * std::pow(looks, 0.4f);
    return focus;
}

void move_actors(Cpu* c) {
    constexpr std::uint32_t kPlace = 0x40, kLooksAt = 0x50;
    const std::uint32_t list = c->r[3];
    g_move_actors(c);
    if (!g_playing || g_camera == 0) return;
    const Vector before = std::exchange(g_place, read_vector(c, g_camera + kPlace));
    const Vector way = minus(read_vector(c, g_camera + kLooksAt), g_place);
    const float looks = length(way);
    if (!(looks > 0)) return;
    const Vector ahead{way[0] / looks, way[1] / looks, way[2] / looks};
    // Someone turns the ring of the lens, except when it changes to another camera.
    const bool is_cut = g_focus.near == 0 || length(minus(g_place, before)) > 150 || dot(g_ahead, ahead) < 0.95f;
    g_ahead = ahead;
    const double now = Console::current().seconds(), passed = now - std::exchange(g_time, now);
    const auto part = is_cut ? 1.0f : static_cast<float>(1 - std::exp(-std::clamp(passed, 0.0, 0.1) * 5));
    const Focus wanted = find_focus(c, list, looks);
    const auto turn = [&](float from, float to) { return 1 / std::lerp(1 / from, 1 / to, part); };
    g_focus = is_cut ? wanted : Focus{turn(g_focus.near, wanted.near), turn(g_focus.far, wanted.far)};
}

}  // namespace

void install_film_camera(Machine& machine) {
    const auto replace = [&](const char* name, Function with) {
        const Function original = machine.original(name);
        machine.replace(name, with);
        return original;
    };
    g_start = replace("PlayCutsceneInit__14CutsceneSystemFv", start);
    g_end = replace("PlayCutsceneDeinit__14CutsceneSystemFv", end);
    g_move_camera = replace("Update__11KDSP_CameraFPCcfP17KDSP_EnvelopeList", move_camera);
    g_move_actors = replace("Update__14KDSP_ActorListFfP17KDSP_EnvelopeListRC9MKVector3b", move_actors);
}

// The game does not say that a cutscene is over if the player leaves the level in the middle of it. But then nobody
// moves its characters any more.
Focus film_focus() {
    constexpr double kLongest = 0.25;  // seconds without moving them
    return Console::current().seconds() - g_time < kLongest ? g_focus : Focus{};
}

bool is_cutscene() { return g_playing; }

}  // namespace purple
