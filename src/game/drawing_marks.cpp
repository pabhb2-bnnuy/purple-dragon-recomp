#include "game/drawing_marks.h"

#include <cmath>
#include <utility>

#include "core/drawing_marks.h"
#include "game/sun.h"
#include "runtime/console.h"

namespace purple {
namespace {

Function g_draw_cutscene = nullptr;
Function g_draw_level = nullptr;
bool g_wanted = false;
std::uint32_t g_levels = 0;  // how many times a level has been drawn
Function g_find_lights = nullptr;
std::uint32_t g_near_lights = 0;  // where the game keeps which ones are near
Function g_draw_sky = nullptr;
Sun g_sun;  // of the sky that has just been drawn

void mark(Cpu* c, std::uint8_t setting, std::uint32_t value) {
    constexpr std::uint32_t kQueue = 0xCC008000;  // where the chip gets its commands from
    constexpr std::uint8_t kChangeSetting = 0x61;
    store8(c, kQueue, kChangeSetting);
    store32(c, kQueue, static_cast<std::uint32_t>(setting) << 24 | (value & 0xFFFFFF));
}

void mark_sun(Cpu* c, const Sun& sun) {
    mark(c, kTimeMark, static_cast<std::uint32_t>(Console::current().seconds() * 100));
    for (std::uint8_t i = 0; i < 3; ++i) {
        const auto place = static_cast<std::int32_t>(std::lround(sun.direction[i] * 32767));
        const auto light = static_cast<std::uint32_t>(std::lround(sun.colour[i] * 255));
        mark(c, kSunMark + i, light << 16 | (static_cast<std::uint32_t>(place) & 0xFFFF));
    }
}

// The game draws the level, then what the cutscene adds, if there is one, and then the particles.
void draw_cutscene(Cpu* c) {
    if (g_wanted) {
        mark_sun(c, std::exchange(g_sun, {}));
        mark(c, kSceneMark, ++g_levels);
    }
    g_draw_cutscene(c);
}

// After it come the glow, the hot air and what goes over the picture.
void draw_level(Cpu* c) {
    g_draw_level(c);
    if (g_wanted) mark(c, kLevelMark, ++g_levels);
}

// For each thing, the game finds the lights that are near: fire, crystals, Sparx... But most things
// ignore them, and so nobody would know which ones there are.
void find_lights(Cpu* c) {
    g_find_lights(c);
    if (g_wanted) mark(c, kLightsMark, load8(c, g_near_lights));
}

void draw_sky(Cpu* c) {
    if (!g_wanted) return g_draw_sky(c);
    const std::uint32_t level = c->r[3];
    mark(c, kSkyMark, 1);
    g_draw_sky(c);
    mark(c, kSkyMark, 0);
    g_sun = find_sun(c, level);
}

// Makes a function of the game say when it starts and when it ends.
template <std::uint8_t kMark>
struct Marked {
    static inline Function original = nullptr;

    static void run(Cpu* c) {
        const bool wanted = g_wanted;
        if (wanted) mark(c, kMark, 1);
        original(c);
        if (wanted) mark(c, kMark, 0);
    }

    static void install(Machine& machine, const char* name) {
        original = machine.original(name);
        machine.replace(name, run);
    }
};

}  // namespace

void install_drawing_marks(Machine& machine) {
    constexpr const char* kCutscene = "Draw__14CutsceneSystemFv";
    g_draw_cutscene = machine.original(kCutscene);
    machine.replace(kCutscene, draw_cutscene);
    constexpr const char* kLevel = "InGame_DrawLevel__Fv";
    g_draw_level = machine.original(kLevel);
    machine.replace(kLevel, draw_level);
    constexpr const char* kLights = "HandleOmniLights__Fv";
    g_near_lights = machine.symbol("MKLight_LightMask");
    g_find_lights = machine.original(kLights);
    machine.replace(kLights, find_lights);
    constexpr const char* kSky = "DrawEnvDome__5LevelFv";
    g_draw_sky = machine.original(kSky);
    machine.replace(kSky, draw_sky);
    Marked<kParticleMark>::install(machine, "Draw__20MKBaseParticleSystemFP6MatrixP9MKVector4");
    Marked<kCastMark>::install(machine, "MKShadow_EndScene__FbbP9MKVector4");
    Marked<kGlowMark>::install(machine, "MKMat_MK2_ApplyGlow__Ff19MKMat_Glow_Viewport");
}

void send_drawing_marks(bool wanted) { g_wanted = wanted; }

}  // namespace purple
