#include "game/drawing_marks.h"

#include "core/drawing_marks.h"

namespace purple {
namespace {

Function g_draw_cutscene = nullptr;
bool g_wanted = false;
std::uint32_t g_levels = 0;  // how many times a level has been drawn
Function g_find_lights = nullptr;
std::uint32_t g_near_lights = 0;  // where the game keeps which ones are near

void mark(Cpu* c, std::uint8_t setting, std::uint32_t value) {
    constexpr std::uint32_t kQueue = 0xCC008000;  // where the chip gets its commands from
    constexpr std::uint8_t kChangeSetting = 0x61;
    store8(c, kQueue, kChangeSetting);
    store32(c, kQueue, static_cast<std::uint32_t>(setting) << 24 | (value & 0xFFFFFF));
}

// The game draws the level, then what the cutscene adds, if there is one, and then the particles.
void draw_cutscene(Cpu* c) {
    if (g_wanted) mark(c, kSceneMark, ++g_levels);
    g_draw_cutscene(c);
}

// For each thing, the game finds the lights that are near: fire, crystals, Sparx... But most things
// ignore them, and so nobody would know which ones there are.
void find_lights(Cpu* c) {
    g_find_lights(c);
    if (g_wanted) mark(c, kLightsMark, load8(c, g_near_lights));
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
    constexpr const char* kLights = "HandleOmniLights__Fv";
    g_near_lights = machine.symbol("MKLight_LightMask");
    g_find_lights = machine.original(kLights);
    machine.replace(kLights, find_lights);
    Marked<kSkyMark>::install(machine, "DrawEnvDome__5LevelFv");
    Marked<kParticleMark>::install(machine, "Draw__20MKBaseParticleSystemFP6MatrixP9MKVector4");
    Marked<kCastMark>::install(machine, "MKShadow_EndScene__FbbP9MKVector4");
    Marked<kGlowMark>::install(machine, "MKMat_MK2_ApplyGlow__Ff19MKMat_Glow_Viewport");
}

void send_drawing_marks(bool wanted) { g_wanted = wanted; }

}  // namespace purple
