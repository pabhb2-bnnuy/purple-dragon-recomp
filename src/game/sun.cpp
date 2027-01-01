#include "game/sun.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <string>
#include <string_view>

namespace purple {
namespace {

using Vector = std::array<float, 3>;

// What shines in each sky, as it is painted in it.
struct PaintedSun {
    std::string_view sky;
    float around, above;  // degrees
    Vector colour;
};
constexpr std::array kPainted{
    PaintedSun{"env_swamp00", 234.3f, 24.8f, {1.0f, 0.86f, 0.55f}},
    PaintedSun{"env_ice", 123.6f, 42.8f, {1.0f, 0.80f, 0.78f}},
    PaintedSun{"env_speedway1_01", 0, 21, {0.5f, 0.47f, 0.37f}},
    PaintedSun{"env_fire00", 167.9f, 21, {1.0f, 0.55f, 0.25f}},  // the mouth of the volcano
    PaintedSun{"env_conv", 131.5f, -5.2f, {1.0f, 0.70f, 0.40f}},
};
// Under the ground, and inside a whirl.
constexpr std::array<std::string_view, 2> kNoSun{"env_elec00", "env_conv_01"};
// The others are a clear sky, and the light comes from where the game's own does.
constexpr Vector kClear{0.72f, 0.66f, 0.5f};

std::uint32_t call(Cpu* c, const char* name, std::initializer_list<std::uint32_t> arguments = {}) {
    return Machine::call(*c, Machine::current().symbol(name), arguments);
}

Vector read_row(Cpu* c, std::uint32_t matrix, std::uint32_t row) {
    const std::uint32_t at = matrix + row * 0x10;
    return {static_cast<float>(loadf(c, at)), static_cast<float>(loadf(c, at + 4)),
            static_cast<float>(loadf(c, at + 8))};
}

float dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

}  // namespace

Sun find_sun(Cpu* c, std::uint32_t level) {
    const std::uint32_t sky = call(c, "GetEnvDome__5LevelFv", {level});
    if (sky == 0) return {};
    std::string name = read_text(call(c, "MKModel_GetName__FPC7MKModel", {sky}));
    for (char& letter : name) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    if (std::ranges::find(kNoSun, name) != kNoSun.end()) return {};

    Sun sun;
    Vector place{};
    if (const auto painted = std::ranges::find(kPainted, name, &PaintedSun::sky); painted != kPainted.end()) {
        constexpr float kDegree = std::numbers::pi_v<float> / 180;
        const float around = painted->around * kDegree, above = painted->above * kDegree;
        const float across = std::cos(above);
        const Vector in_sky{across * std::sin(around), std::sin(above), across * std::cos(around)};
        const std::uint32_t turn = call(c, "MKModel_GetWorldMatrix__FPC7MKModel", {sky});
        for (std::uint32_t row = 0; row < 3; ++row) {
            const Vector axis = read_row(c, turn, row);
            for (std::size_t i = 0; i < 3; ++i) place[i] += in_sky[row] * axis[i];
        }
        sun.colour = painted->colour;
    } else {
        constexpr std::uint32_t kMainLight = 1;
        place = read_row(c, call(c, "MKView_GetLightDirection__Fi", {kMainLight}), 0);
        if (place[1] < 0) place = {-place[0], -place[1], -place[2]};
        sun.colour = kClear;
    }
    const float length = std::sqrt(dot(place, place));
    if (!(length > 0)) return {};
    const std::uint32_t camera = call(c, "MKView_GetCameraMatrix__Fv");
    sun.place = {place[0] / length, place[1] / length, place[2] / length};
    for (std::uint32_t row = 0; row < 3; ++row) {
        sun.direction[row] = dot(place, read_row(c, camera, row)) / length;
    }
    return sun;
}

}  // namespace purple
