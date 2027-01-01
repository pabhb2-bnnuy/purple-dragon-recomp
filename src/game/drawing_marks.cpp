#include "game/drawing_marks.h"

#include "core/drawing_marks.h"

namespace purple {
namespace {

Function g_draw_cutscene = nullptr, g_draw_particles = nullptr;
bool g_wanted = false;
std::uint32_t g_levels = 0;  // how many times a level has been drawn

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

void draw_particles(Cpu* c) {
    const bool wanted = g_wanted;
    if (wanted) mark(c, kParticleMark, 1);
    g_draw_particles(c);
    if (wanted) mark(c, kParticleMark, 0);
}

}  // namespace

void install_drawing_marks(Machine& machine) {
    constexpr const char* kCutscene = "Draw__14CutsceneSystemFv";
    constexpr const char* kParticles = "Draw__20MKBaseParticleSystemFP6MatrixP9MKVector4";
    g_draw_cutscene = machine.original(kCutscene);
    g_draw_particles = machine.original(kParticles);
    machine.replace(kCutscene, draw_cutscene);
    machine.replace(kParticles, draw_particles);
}

void send_drawing_marks(bool wanted) { g_wanted = wanted; }

}  // namespace purple
