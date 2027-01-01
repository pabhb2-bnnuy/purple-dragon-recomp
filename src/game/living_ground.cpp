#include "game/living_ground.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "game/drawing_marks.h"
#include "runtime/console.h"

namespace purple {
namespace {

using Place = std::array<float, 3>;

Function g_step = nullptr;
Function g_push_grass = nullptr;
Function g_update_enemy = nullptr;
Function g_draw_grass = nullptr;
Function g_draw_patch = nullptr;
Function g_finish_patches = nullptr;
std::uint32_t g_wind = 0, g_is_in_water = 0;
bool g_keep = false;

Place read_place(Cpu* c, std::uint32_t at) {
    return {static_cast<float>(loadf(c, at)), static_cast<float>(loadf(c, at + 4)),
            static_cast<float>(loadf(c, at + 8))};
}

float distance(const Place& a, const Place& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// ---- Who is there ----

struct Body {
    Place now{}, before{};
    Place left{};  // where the last tread is
    float radius = 0;
    double seen = 0;  // when
    float stride = 0;  // how far its legs are in their way, in the water
};
std::unordered_map<std::uint32_t, Body> g_bodies;  // by their address in the game

struct Step {
    Place place{};
    double when = 0;
};
std::vector<Step> g_snow_steps;
std::vector<Touch> g_touches;

void notice_body(std::uint32_t who, const Place& place, float radius) {
    const double now = Console::current().seconds();
    const auto [found, is_new] = g_bodies.try_emplace(who);
    Body& body = found->second;
    if (is_new || now - body.seen > 0.5) body.before = place;
    body.now = place;
    body.radius = radius;
    body.seen = now;
}

// ---- Grass ----

// Where somebody has been. The grass there takes a while to stand up again.
struct Tread {
    Place place{};
    float way = 0;  // where they went: an angle, from 0 to 1
    double when = 0;
};
std::vector<Tread> g_treads;  // the last ones at the end

void leave_tread(Body& body) {
    constexpr float kApart = 40;
    const float moved_x = body.now[0] - body.left[0], moved_z = body.now[2] - body.left[2];
    if (distance(body.now, body.left) < kApart) return;
    const float turn = std::atan2(moved_z, moved_x) / 6.2831853f;
    g_treads.push_back({body.now, turn - std::floor(turn), Console::current().seconds()});
    body.left = body.now;
}

// It swings back like a spring, but part of it stays flat for longer.
float flatness(double age) {
    const auto t = static_cast<float>(age);
    return 0.65f * std::exp(-t / 7) + 0.35f * std::exp(-t * 2.5f) * std::cos(t * 9);
}

// As in gx.hlsl: four rows with the camera, and then one for each tread.
std::array<float, 256> describe_grass(Cpu* c) {
    constexpr std::size_t kMost = 60, kFades = 12;
    const double now = Console::current().seconds();
    std::array<float, 256> rows{};
    const std::uint32_t camera = Machine::call(*c, Machine::current().symbol("MKView_GetCameraMatrix__Fv"), {});
    for (std::uint32_t i = 0; i < 16; ++i) rows[i] = static_cast<float>(loadf(c, camera + i * 4));
    for (std::size_t i = 8; i < 11; ++i) rows[i] = -rows[i];  // the game looks ahead, and the chip back
    std::size_t count = 0;
    const auto add = [&](const Place& place, float way, float strength) {
        if (count == kMost) return;
        float* const row = rows.data() + 16 + count++ * 4;
        std::ranges::copy(place, row);
        // Both in one number. The strength can be a little less than 0 when it swings.
        row[3] = std::floor(way * 64) + std::clamp(strength, -0.4f, 0.95f) * 0.5f + 0.25f;
    };
    for (const auto& [who, body] : g_bodies) add(body.now, 0, 0.9f);
    const std::size_t room = kMost - count, first = g_treads.size() > room ? g_treads.size() - room : 0;
    for (std::size_t i = g_treads.size(); i-- > first;) {
        const float last = first > 0 ? std::min(static_cast<float>(i - first) / kFades, 1.0f) : 1;
        add(g_treads[i].place, g_treads[i].way, flatness(now - g_treads[i].when) * last);
    }
    float wind_x = static_cast<float>(loadf(c, g_wind)), wind_z = static_cast<float>(loadf(c, g_wind + 8));
    const float strength = std::hypot(wind_x, wind_z);
    wind_x = strength > 0.01f ? wind_x / strength : 0.8f;
    wind_z = strength > 0.01f ? wind_z / strength : 0.6f;
    rows[3] = static_cast<float>(count);
    rows[7] = static_cast<float>(std::fmod(now, 6283.185307));
    rows[11] = wind_x;
    rows[15] = wind_z;
    return rows;
}

// The game draws as grass all that covers the ground: also mushrooms, moss, crystals, rocks and icicles. Those stay as
// they are. Each kind starts with its name.
bool is_soft(Cpu* c, std::uint32_t kind) {
    constexpr std::array<std::string_view, 4> kSoft{"Grass", "Wheat", "wheat", "Plants"};
    std::string name;
    for (std::uint32_t i = 0; i < 32; ++i) {
        const char letter = static_cast<char>(load8(c, kind + i));
        if (letter == 0) break;
        name += letter;
    }
    return std::ranges::any_of(kSoft, [&](std::string_view soft) { return name.find(soft) != std::string::npos; });
}

std::uint32_t g_kind = 0;  // what is being drawn

void start_kind(Cpu* c, std::uint32_t kind) {
    if (!g_keep || kind == g_kind) return;
    g_kind = kind;
    let_grass_bend(c, is_soft(c, kind));
}

void draw_patch(Cpu* c) {
    start_kind(c, c->r[6]);
    g_draw_patch(c);
}

void finish_patches(Cpu* c) {
    start_kind(c, c->r[3]);
    g_finish_patches(c);
}

// All the grass of the level.
void draw_grass(Cpu* c) {
    if (!g_keep) return g_draw_grass(c);
    const std::uint32_t first = c->r[3];
    const std::array<float, 256> rows = describe_grass(c);
    c->r[3] = first;
    start_grass(c, rows);
    g_kind = 0;
    g_draw_grass(c);
    let_grass_bend(c, false);
}

// ---- What the game tells us ----

// Somebody has put a foot on the ground.
void take_step(Cpu* c) {
    constexpr std::uint32_t kSnow = 0x10000;  // kinds of ground
    if (g_keep && (c->r[8] & kSnow)) {
        const Place place = read_place(c, c->r[4]);
        g_touches.push_back({place, 15, 1, 0});
        g_snow_steps.push_back({place, Console::current().seconds()});
    }
    g_step(c);
}

void push_grass(Cpu* c) {  // only Spyro does
    if (g_keep) notice_body(1, read_place(c, c->r[3]), 45);
    g_push_grass(c);
}

void update_enemy(Cpu* c) {
    constexpr std::uint32_t kWhere = 8, kPlace = 0x30;  // where its matrix is, and the last row there
    const std::uint32_t enemy = c->r[3];
    g_update_enemy(c);
    if (!g_keep) return;
    if (const std::uint32_t where = load32(c, enemy + kWhere)) notice_body(enemy, read_place(c, where + kPlace), 55);
}

// How deep a place is in the water, or less than 0.
float depth_in_water(Cpu* c, const Place& place) {
    const std::uint32_t stack = c->r[1], room = stack - 0x40;
    for (std::uint32_t i = 0; i < 3; ++i) storef(c, room + i * 4, place[i]);
    storef(c, room + 0x10, 0);
    store32(c, room + 0x14, 0);
    c->r[1] = stack - 0x60;
    const std::uint32_t is_in = Machine::call(*c, g_is_in_water, {room, room + 0x10, room + 0x14});
    c->r[1] = stack;
    const bool is_lava = load32(c, room + 0x14) != 0;
    // The game says how high the water is.
    return (is_in & 0xFF) && !is_lava ? static_cast<float>(loadf(c, room + 0x10)) - place[1] : -1;
}

}  // namespace

Touches take_touches(Cpu* c, std::size_t most) {
    static double last = 0;
    const double now = Console::current().seconds();
    const auto since = static_cast<float>(std::max(now - last, 0.0)), seconds = std::min(since, 0.05f);
    last = now;
    std::erase_if(g_bodies, [&](const auto& body) { return now - body.second.seen > 0.5; });
    std::erase_if(g_snow_steps, [&](const Step& step) { return now - step.when > 1.2; });
    std::erase_if(g_treads, [&](const Tread& tread) { return now - tread.when > 25; });
    for (auto& [who, body] : g_bodies) {
        leave_tread(body);
        const float speed = seconds > 0 ? std::min(distance(body.now, body.before) / seconds / 500, 1.0f) : 0;
        const auto near_body = [&](const Step& step) {
            return distance(step.place, body.now) < 250 && std::abs(step.place[1] - body.now[1]) < 60;
        };
        if (speed > 0.02f && std::ranges::any_of(g_snow_steps, near_body)) {
            constexpr int kMostPlaces = 6;  // on the way from where it was
            const float far = distance(body.now, body.before);
            const int places = std::clamp(static_cast<int>(far / 5) + 1, 1, kMostPlaces);
            for (int i = 1; i <= places; ++i) {
                const float part = static_cast<float>(i) / static_cast<float>(places);
                Place there;
                for (std::size_t n = 0; n < 3; ++n) there[n] = std::lerp(body.before[n], body.now[n], part);
                g_touches.push_back({there, body.radius * 0.6f, 0.45f, 0});
            }
        }
        constexpr float kTall = 120;  // deeper than this, they do not move the surface
        const float deep = depth_in_water(c, body.now);
        if (deep > 0 && deep < kTall) {
            // The legs go up and down as far as it walks, at one side and the other. If it stands, it still breathes.
            constexpr float kStride = 11;
            const float far = distance(body.now, body.before);
            const int places = std::clamp(static_cast<int>(far / 12) + 1, 1, 4);
            for (int i = 1; i <= places; ++i) {
                const float part = static_cast<float>(i) / static_cast<float>(places);
                body.stride += far / static_cast<float>(places) / kStride + seconds * 6 / static_cast<float>(places);
                if (body.stride > 628.3185f) body.stride -= 628.3185f;  // 100 turns
                const float side = std::sin(body.stride * 0.5f) * body.radius * 0.35f / std::max(far, 1.0f);
                const float x = body.now[0] - body.before[0], z = body.now[2] - body.before[2];
                const Place there{std::lerp(body.before[0], body.now[0], part) - z * side, body.now[1] + deep,
                                  std::lerp(body.before[2], body.now[2], part) + x * side};
                const float wave = (0.06f + speed) * std::cos(body.stride) + speed * 0.25f;
                g_touches.push_back({there, body.radius * 0.3f, 0, wave / static_cast<float>(places) * 2});
            }
        }
        body.before = body.now;
    }
    if (g_touches.size() > most) g_touches.erase(g_touches.begin(), g_touches.end() - static_cast<std::ptrdiff_t>(most));
    return {since, std::exchange(g_touches, {})};
}

void keep_living_ground(bool keep) { g_keep = keep; }

void install_living_ground(Machine& machine) {
    constexpr const char* kStep =
        "EmitFootFX__10FootStepFXFRC9MKVector3RC9MKVector3RC9MKVector39MKVector4ffi";
    g_step = machine.original(kStep);
    machine.replace(kStep, take_step);
    constexpr const char* kPushGrass = "MKGrass_SetPushAwaySphere__FRC9MKVector3i";
    g_push_grass = machine.original(kPushGrass);
    machine.replace(kPushGrass, push_grass);
    constexpr const char* kUpdateEnemy = "Update__5EnemyFv";
    g_update_enemy = machine.original(kUpdateEnemy);
    machine.replace(kUpdateEnemy, update_enemy);
    constexpr const char* kDrawGrass = "MKGrass_Draw__Fv";
    g_draw_grass = machine.original(kDrawGrass);
    machine.replace(kDrawGrass, draw_grass);
    constexpr const char* kDrawPatch =
        "MKGrass_DrawSubObject__FRC7FrustumPC7MKModelPC12MKAttachmentP11MKGrassTypeP14GrassSubObjectbiPP9OmniLight";
    g_draw_patch = machine.original(kDrawPatch);
    machine.replace(kDrawPatch, draw_patch);
    constexpr const char* kFinishPatches = "MKGrass_FlushSubObject__FP11MKGrassType";
    g_finish_patches = machine.original(kFinishPatches);
    machine.replace(kFinishPatches, finish_patches);
    g_wind = machine.symbol("MKGrass_windDirection");
    g_is_in_water = machine.symbol("IsWithin__13KDWaterVolumeFRC9MKVector3PfPi");
}

}  // namespace purple
