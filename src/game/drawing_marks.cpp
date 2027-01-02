#include "game/drawing_marks.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/drawing_marks.h"
#include "game/film_camera.h"
#include "game/lights.h"
#include "game/living_ground.h"
#include "game/polish.h"
#include "game/shade_casters.h"
#include "game/sun.h"
#include "runtime/console.h"

namespace purple {
namespace {

Function g_draw_cutscene = nullptr;
Function g_draw_level = nullptr;
Function g_draw_over = nullptr;
bool g_wanted = false;
std::uint32_t g_levels = 0;  // how many times a level has been drawn
Function g_find_lights = nullptr;
std::uint32_t g_near_lights = 0;  // where the game keeps which ones are near
Function g_draw_sky = nullptr;
Function g_set_material = nullptr;
std::uint32_t g_polish = 0;  // the last one that was marked
Sun g_sun;  // of the sky that has just been drawn

void mark(Cpu* c, std::uint8_t setting, std::uint32_t value) {
    constexpr std::uint32_t kQueue = 0xCC008000;  // where the chip gets its commands from
    constexpr std::uint8_t kChangeSetting = 0x61;
    store8(c, kQueue, kChangeSetting);
    store32(c, kQueue, static_cast<std::uint32_t>(setting) << 24 | (value & 0xFFFFFF));
}

// It counts below the two that say where the characters are, so that it never looks like one of them.
void mark_scene(Cpu* c, std::uint32_t characters) { mark(c, kSceneMark, (++g_levels & (kBeforeCharacters - 1)) | characters); }

void mark_sun(Cpu* c, const Sun& sun) {
    mark(c, kTimeMark, static_cast<std::uint32_t>(Console::current().seconds() * 100));
    for (std::uint8_t i = 0; i < 3; ++i) {
        const auto place = static_cast<std::int32_t>(std::lround(sun.direction[i] * 32767));
        const auto light = static_cast<std::uint32_t>(std::lround(sun.colour[i] * 255));
        mark(c, kSunMark + i, light << 16 | (static_cast<std::uint32_t>(place) & 0xFFFF));
    }
}

// The shade of a sun that is very low would be too long, and take all of the level. One that is under the ground
// gives none.
std::array<float, 3> shade_direction(const Sun& sun) {
    constexpr float kLowest = 0.6f;  // how much of it goes up
    const auto [x, y, z] = sun.place;
    const float across = std::sqrt(x * x + z * z);
    if (y < 0) return {};
    if (y >= kLowest || across == 0) return sun.place;
    const float longer = std::sqrt(1 - kLowest * kLowest) / across;
    return {x * longer, kLowest, z * longer};
}

// Writes in the part of the chip that has the matrices.
void mark_numbers(Cpu* c, std::uint16_t place, std::span<const float> numbers) {
    constexpr std::uint32_t kQueue = 0xCC008000;
    constexpr std::uint8_t kLoadMatrices = 0x10;
    store8(c, kQueue, kLoadMatrices);
    store32(c, kQueue, static_cast<std::uint32_t>(numbers.size() - 1) << 16 | place);
    for (const float number : numbers) store32(c, kQueue, std::bit_cast<std::uint32_t>(number));
}

void mark_world(Cpu* c, const Sun& sun) {
    const std::array<float, 3> shade = shade_direction(sun);
    set_shade_direction(shade);
    const std::uint32_t camera =
        Machine::call(*c, Machine::current().symbol("MKView_GetCameraMatrix__Fv"), {});
    std::array<float, 15> world{};
    for (std::uint32_t i = 0; i < 12; ++i) world[i] = static_cast<float>(loadf(c, camera + i / 3 * 16 + i % 3 * 4));
    std::ranges::copy(shade, world.begin() + 12);
    mark_numbers(c, kWorldMark, world);

    const std::vector<NearLight> lights = find_near_lights(c, kMostNearLights);
    std::vector<float> numbers{static_cast<float>(lights.size())};
    for (const NearLight& light : lights) {
        numbers.insert(numbers.end(), light.place.begin(), light.place.end());
        numbers.push_back(light.reach);
        numbers.insert(numbers.end(), light.colour.begin(), light.colour.end());
    }
    mark_numbers(c, kNearLightsMark, numbers);

    const auto [seconds, touches] = take_touches(c, kMostTouches);
    numbers.assign({seconds, static_cast<float>(touches.size())});
    for (const Touch& touch : touches) {
        numbers.insert(numbers.end(), touch.place.begin(), touch.place.end());
        numbers.insert(numbers.end(), {touch.radius, touch.dent, touch.wave});
    }
    mark_numbers(c, kTouchesMark, numbers);
}

// The game draws the level, then what the cutscene adds, if there is one, and then the particles.
void draw_cutscene(Cpu* c) {
    const std::uint32_t cutscene = c->r[3];
    const bool has_characters = g_wanted && is_cutscene();
    if (g_wanted) {
        const Sun sun = std::exchange(g_sun, {});
        mark_sun(c, sun);
        mark_world(c, sun);
        mark_scene(c, has_characters ? kBeforeCharacters : 0);
    }
    c->r[3] = cutscene;
    g_draw_cutscene(c);
    if (has_characters) mark_scene(c, kAfterCharacters);
}

// After it come the glow, the hot air and what goes over the picture.
void draw_level(Cpu* c) {
    g_draw_level(c);
    if (g_wanted) mark(c, kLevelMark, ++g_levels);
}

void draw_over(Cpu* c) {
    if (g_wanted) {
        const Focus focus = film_focus();
        mark(c, kFocusMark, static_cast<std::uint32_t>(focus.near));
        mark(c, kFocusMark + 1, static_cast<std::uint32_t>(focus.far));
        mark(c, kOverMark, ++g_levels);
    }
    g_draw_over(c);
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

// How much a material reflects, for kPolishMark. The game asks for hundreds in each picture, and may put another
// one in the same place later, so it remembers what each place had.
std::uint32_t polish_of(Cpu* c, std::uint32_t material) {
    constexpr std::uint32_t kName = 0x24;
    struct Seen {
        std::array<std::uint32_t, 5> start{};  // of its name
        std::uint32_t polish = 0;
    };
    static std::unordered_map<std::uint32_t, Seen> seen;
    const std::uint32_t name = load32(c, material + kName);
    if (name == 0) return 0;
    std::array<std::uint32_t, 5> start;
    for (std::uint32_t i = 0; i < start.size(); ++i) start[i] = load32(c, name + i * 4);
    Seen& known = seen[material];
    if (known.start != start) {
        known.start = start;
        std::string letters;
        for (std::uint32_t at = name; letters.size() < 20; ++at) {
            const std::uint32_t letter = load8(c, at);
            if (letter == 0) break;
            letters += static_cast<char>(letter);
        }
        const Polish polish = find_polish(letters);
        known.polish = static_cast<std::uint32_t>(polish.amount) | (polish.wavy ? 128 : 0) |
                       (polish.hot ? 256 : 0) | (letters == "A001_Spyro" ? 512 : 0);
    }
    return known.polish;
}

void set_material(Cpu* c) {
    const std::uint32_t material = c->r[3];
    g_set_material(c);
    if (!g_wanted) return;
    const std::uint32_t polish = material ? polish_of(c, material) : 0;
    if (std::exchange(g_polish, polish) != polish) mark(c, kPolishMark, polish);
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
    constexpr const char* kOver = "InGame_DrawOverlays__Fv";
    g_draw_over = machine.original(kOver);
    machine.replace(kOver, draw_over);
    constexpr const char* kLights = "HandleOmniLights__Fv";
    g_near_lights = machine.symbol("MKLight_LightMask");
    g_find_lights = machine.original(kLights);
    machine.replace(kLights, find_lights);
    constexpr const char* kMaterial = "MKMaterial_SetMaterial__FP10MKMaterial";
    g_set_material = machine.original(kMaterial);
    machine.replace(kMaterial, set_material);
    constexpr const char* kSky = "DrawEnvDome__5LevelFv";
    g_draw_sky = machine.original(kSky);
    machine.replace(kSky, draw_sky);
    Marked<kParticleMark>::install(machine, "Draw__20MKBaseParticleSystemFP6MatrixP9MKVector4");
    Marked<kCastMark>::install(machine, "MKShadow_EndScene__FbbP9MKVector4");
    Marked<kGlowMark>::install(machine, "MKMat_MK2_ApplyGlow__Ff19MKMat_Glow_Viewport");
}

std::uint32_t g_grass = 0;  // how many times there has been grass

void start_grass(Cpu* c, const std::array<float, 256>& rows) {
    g_grass = g_grass % 0xFFFFFF + 1;
    mark_numbers(c, kGrassRowsMark, rows);
}

void let_grass_bend(Cpu* c, bool bends) { mark(c, kGrassMark, bends ? g_grass : 0); }

void send_drawing_marks(bool wanted) { g_wanted = wanted; }

}  // namespace purple
