#include "graphics/ground_map.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace purple {

GroundTouches find_touches(std::span<const float, 15> world, std::span<const float> numbers) {
    GroundTouches touches;
    for (std::size_t i = 0; i < 12; ++i) touches.world[i / 3][i % 3] = world[i];
    touches.light = {world[12], world[13], world[14], 0};
    if (world[13] <= 0) touches.light = {0.5f, 0.7f, 0.5f, 0};  // there is no sun, so from any side
    const std::size_t room = std::min((numbers.size() - 2) / 6, touches.touches.size());
    touches.count = std::min(static_cast<std::uint32_t>(numbers[1]), static_cast<std::uint32_t>(room));
    for (std::size_t i = 0; i < touches.count; ++i) {
        const auto touch = numbers.subspan(2 + i * 6, 6);
        touches.touches[i] = {{touch[0], touch[1], touch[2], touch[3]}, {touch[4], touch[5], 0, 0}};
    }
    touches.seconds = numbers[0];
    return touches;
}

int GroundMap::advance(const GroundTouches& touches, Step& step) {
    constexpr float kPixel = 3;      // in the game's units
    constexpr float kJump = 64;      // it moves as many pixels at once, so that what it has is never blurred
    constexpr float kLongest = 1 / 100.0f;  // or the waves would grow without end
    constexpr int kMostTimes = 5;
    const bool is_new = touches.seconds > 2;  // this may be another level
    const float seconds = is_new ? 0 : touches.seconds;
    now_ += seconds;
    if (is_new) last_track_ = last_wave_ = now_ - 1000;
    for (std::uint32_t i = 0; i < touches.count; ++i) {
        const auto& touch = touches.touches[i];
        if (touch.what[0] > 0) last_track_ = now_;
        if (touch.what[1] != 0) {
            last_wave_ = now_;
            step_.water = touch.place[1];
        }
    }
    if (!has_tracks() && !has_waves()) return 0;

    std::array<float, 2> corner{};
    for (std::size_t i = 0; i < 2; ++i) {
        const float middle = touches.world[3][i * 2] + touches.world[2][i * 2] * kAcross * kPixel * 0.3f;
        corner[i] = (std::floor(middle / kPixel / kJump) * kJump - kAcross * 0.5f) * kPixel;
        const float moved = is_new ? 100000 : (corner[i] - step_.corner[i]) / kPixel;
        step_.moved[i] = static_cast<std::int32_t>(std::lround(std::clamp(moved, -100000.0f, 100000.0f)));
    }
    step_.corner = corner;
    step_.size = kAcross * kPixel;
    // So little at a time would be lost when it is written.
    filled_ += seconds / kTracksLast;
    step_.fills = filled_ > 0.008f ? std::exchange(filled_, 0.0f) : 0;
    const int times = has_waves() ? std::clamp(static_cast<int>(std::ceil(seconds / kLongest)), 1, kMostTimes) : 1;
    step_.seconds = std::min(seconds / static_cast<float>(times), kLongest);
    step = step_;
    return times;
}

}  // namespace purple
