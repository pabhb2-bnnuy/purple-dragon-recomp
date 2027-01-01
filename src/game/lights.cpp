#include "game/lights.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace purple {
namespace {

std::array<float, 3> read_three(Cpu* c, std::uint32_t at) {
    return {static_cast<float>(loadf(c, at)), static_cast<float>(loadf(c, at + 4)),
            static_cast<float>(loadf(c, at + 8))};
}

}  // namespace

// The game has a list of all of them, which ends in a 0. OmniLight_FindNearestGroup looks there for those
// that light up each thing.
std::vector<NearLight> find_near_lights(Cpu* c, std::size_t most) {
    const std::uint32_t variables = c->r[13];
    const bool are_off = load8(c, variables - 0x3804) != 0;
    const std::uint32_t count = load32(c, variables - 0x3800), list = load32(c, variables - 0x3808);
    if (are_off || count == 0 || list == 0) return {};
    constexpr std::uint32_t kPlace = 0x10, kReach = 0x20, kIsOn = 0x30;
    const std::uint32_t camera = Machine::call(*c, Machine::current().symbol("MKView_GetCameraMatrix__Fv"), {});
    const std::array<float, 3> eye = read_three(c, camera + 0x30);
    std::vector<std::pair<float, NearLight>> found;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t light = load32(c, list + i * 4);
        if (light == 0) break;
        if (load8(c, light + kIsOn) == 0) continue;
        const NearLight now{read_three(c, light + kPlace), static_cast<float>(loadf(c, light + kReach)),
                            read_three(c, light)};
        const float away = std::hypot(now.place[0] - eye[0], now.place[1] - eye[1], now.place[2] - eye[2]);
        found.emplace_back(away - now.reach, now);
    }
    std::ranges::sort(found, {}, [](const auto& light) { return light.first; });
    std::vector<NearLight> lights;
    for (const auto& [away, light] : found) {
        constexpr float kFarthest = 6000;
        if (lights.size() == most || away > kFarthest) break;
        lights.push_back(light);
    }
    return lights;
}

}  // namespace purple
