#include "graphics/sun_maps.h"

#include <algorithm>
#include <cmath>

namespace purple {
namespace {

using Vector = std::array<double, 3>;

double dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Vector cross(const Vector& a, const Vector& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Vector unit(const Vector& a) {
    const double length = std::sqrt(dot(a, a));
    return {a[0] / length, a[1] / length, a[2] / length};
}

}  // namespace

SunMaps find_sun_maps(std::span<const float, 15> world, std::array<float, 2> lens) {
    const auto read = [&](std::size_t at) { return Vector{world[at], world[at + 1], world[at + 2]}; };
    const std::array<Vector, 3> camera{read(0), read(3), read(6)};
    const Vector place = read(9), sun = unit(read(12));
    const Vector across = unit(cross(sun, std::abs(sun[1]) > 0.99 ? Vector{1, 0, 0} : Vector{0, 1, 0}));
    const Vector up = cross(across, sun);
    const std::array<Vector, 3> ways{across, up, {-sun[0], -sun[1], -sun[2]}};

    constexpr std::array<double, SunMaps::kCount + 1> kEnds{0, 700, 2000, 5500, 15000};  // distances from the camera
    constexpr double kDepth = 12000;  // what gives shade may be this far over what gets it, or under
    const double wide = static_cast<double>(lens[0]) * static_cast<double>(lens[0]) +
                        static_cast<double>(lens[1]) * static_cast<double>(lens[1]);
    SunMaps maps;
    for (std::size_t map = 0; map < SunMaps::kCount; ++map) {
        // The ball around what the camera sees at those distances. It is the same size wherever it looks.
        const double near = kEnds[map], far = kEnds[map + 1];
        const double middle = std::min((near + far) / 2 * (1 + wide), far);
        const double radius = std::ceil(std::sqrt((far - middle) * (far - middle) + far * far * wide));
        const double pixel = 2 * radius / SunMaps::kSide;
        for (std::size_t row = 0; row < 3; ++row) {
            double centre = dot(ways[row], place) + middle * dot(ways[row], camera[2]);
            // The map only moves by whole pixels, or the edges of the shade would tremble with the camera.
            if (row < 2) centre = std::round(centre / pixel) * pixel;
            const double scale = row < 2 ? 1 / radius : 0.5 / kDepth, middle_of_map = row < 2 ? 0 : 0.5;
            Float4& to = maps.to_map[map][row];
            for (std::size_t i = 0; i < 3; ++i) to[i] = static_cast<float>(dot(ways[row], camera[i]) * scale);
            to[3] = static_cast<float>((dot(ways[row], place) - centre) * scale + middle_of_map);
        }
        maps.widths[map] = static_cast<float>(2 * radius);
    }
    for (std::size_t i = 0; i < 3; ++i) maps.sun[i] = static_cast<float>(dot(sun, camera[i]));
    maps.sun[3] = static_cast<float>(2 * kDepth);
    return maps;
}

AirLights find_air_lights(std::span<const float, 15> world, std::span<const float> numbers) {
    AirLights air;
    for (std::size_t i = 0; i < 12; ++i) air.world[i / 3][i % 3] = world[i];
    air.sun = world[12] != 0 || world[13] != 0 || world[14] != 0 ? 1.0f : 0.0f;
    const std::size_t room = std::min((numbers.size() - 1) / 7, air.lights.size());
    air.count = std::min(static_cast<std::uint32_t>(numbers[0]), static_cast<std::uint32_t>(room));
    for (std::size_t i = 0; i < air.count; ++i) {
        const auto light = numbers.subspan(1 + i * 7, 7);
        for (std::size_t way = 0; way < 3; ++way) {
            for (std::size_t n = 0; n < 3; ++n) {
                air.lights[i].place[way] += air.world[way][n] * (light[n] - air.world[3][n]);
            }
        }
        air.lights[i].place[3] = light[3];
        air.lights[i].colour = {light[4], light[5], light[6], 0};
    }
    return air;
}

}  // namespace purple
