#include "graphics/gx_scene.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace purple {
namespace {

using Matrix = std::array<std::array<double, 4>, 4>;

Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix result{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t n = 0; n < 4; ++n) result[row][i] += a[row][n] * b[n][i];
        }
    }
    return result;
}

// From what the card keeps to what the camera sees. See GxRenderer for how the projection is.
Matrix undo_projection(const std::array<Float4, 4>& p) {
    const auto at = [&](std::size_t row, std::size_t i) { return static_cast<double>(p[row][i]); };
    Matrix result{};
    result[0] = {1 / at(0, 0), 0, 0, at(0, 2) / at(0, 0)};
    result[1] = {0, 1 / at(1, 1), 0, at(1, 2) / at(1, 1)};
    result[2] = {0, 0, 0, -1};
    result[3] = {0, 0, 1 / at(2, 3), at(2, 2) / at(2, 3)};
    return result;
}

Matrix whole(const Move& move) { return {move[0], move[1], move[2], {0, 0, 0, 1}}; }

float halton(std::uint32_t index, std::uint32_t base) {
    float result = 0, part = 1;
    for (; index > 0; index /= base) {
        part /= static_cast<float>(base);
        result += part * static_cast<float>(index % base);
    }
    return result;
}

}  // namespace

std::array<float, 2> scene_jitter(std::uint32_t picture, float times) {
    const auto places = static_cast<std::uint32_t>(std::ceil(8 * times * times));
    const std::uint32_t index = picture % places + 1;
    return {halton(index, 2) - 0.5f, halton(index, 3) - 0.5f};
}

void GxScene::add(const GxFrame& frame, const GxDraw& draw, const Block& positions, const Transform& transform) {
    projection_ = transform.projection;
    motion_.add(static_cast<std::uint32_t>(draw.first_index), draw.reach, positions.first,
                {reinterpret_cast<const float*>(frame.numbers.data() + positions.first), positions.size});
}

void GxScene::forget() {
    motion_.forget();
    last_time_ = 0;
}

void GxScene::finish(GxFrame& frame, float times) {
    frame.scene = {};
    std::vector<Item>& items = frame.items;
    std::size_t start = 0, end = 0;
    bool is_there = false;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Item& item = items[i];
        if (item.layer != Layer::Picture) continue;
        if (item.clears == Item::Everything && !is_there) start = i + 1;
        if (item.kind == Item::Copy && !item.to_screen) end = i + 1;
        if (item.kind >= Item::Measure && item.kind <= Item::Shine && item.kind != Item::Glow) end = i + 1;
        if ((item.kind != Item::Draw && item.kind != Item::Glow) || !item.of_scene) continue;
        end = i + 1;
        is_there |= item.from_camera && item.solid;
    }
    // Something else may have been drawn and cleared before.
    for (std::size_t i = start; i < end; ++i) {
        if (items[i].clears == Item::Everything && items[i].layer == Layer::Picture) start = i + 1;
    }
    for (std::size_t i = 0; i < start; ++i) items[i].from_camera = false;
    if (!is_there) end = 0;
    for (std::size_t i = end; i < items.size(); ++i) {
        if (items[i].layer != Layer::Picture) continue;
        items[i].layer = Layer::Finished;
        if (items[i].clears != Item::Everything) continue;
        const Item both = items[i];
        items.insert(items.begin() + static_cast<std::ptrdiff_t>(i), both)->layer = Layer::Picture;
        ++i;
    }
    if (!is_there) return forget();
    describe(frame, times);
    Item enlarge;
    enlarge.kind = Item::Enlarge;
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(end), std::move(enlarge));
}

void GxScene::describe(GxFrame& frame, float times) {
    Scene& scene = frame.scene;
    const std::uint64_t now = SDL_GetTicksNS();
    const double seconds = last_time_ == 0 ? 1.0 / 60 : static_cast<double>(now - last_time_) / 1e9;
    last_time_ = now;
    scene.milliseconds = static_cast<float>(seconds * 1000);
    scene.jitter = scene_jitter(picture_++, times);

    GxMotion::Result motion = motion_.finish(seconds);
    scene.restart = motion.restart;
    scene.projection_before = motion.restart ? projection_ : projection_before_;
    Matrix projection{};
    for (std::size_t i = 0; i < 16; ++i) {
        projection[i / 4][i % 4] = static_cast<double>(scene.projection_before[i / 4][i % 4]);
    }
    const Matrix to_previous =
        multiply(projection, multiply(whole(motion.restart ? kNoMove : motion.camera), undo_projection(projection_)));
    for (std::size_t i = 0; i < 16; ++i) {
        scene.to_previous[i / 4][i % 4] = static_cast<float>(to_previous[i / 4][i % 4]);
    }
    projection_before_ = projection_;

    const float slope = projection_[2][2], offset = projection_[2][3];
    scene.nearest = offset / slope;
    scene.farthest = 1 + slope < -1e-6f ? 1e6f : std::min(offset / std::max(1 + slope, 1e-6f), 1e6f);
    scene.view_angle = 2 * std::atan(1 / projection_[1][1]);
    camera_ = motion.restart ? kNoMove : after(camera_, motion.camera);
    for (std::size_t i = 0; i < 3; ++i) {
        scene.place[i] = static_cast<float>(camera_[i][3]);
        scene.axes[0][i] = static_cast<float>(camera_[i][0]);
        scene.axes[1][i] = static_cast<float>(camera_[i][1]);
        scene.axes[2][i] = static_cast<float>(-camera_[i][2]);
    }

    std::unordered_map<std::size_t, Block> before;
    for (const GxMotion::Found& found : motion.moving) {
        const Block block{static_cast<std::uint32_t>(frame.numbers.size()),
                          static_cast<std::uint32_t>(found.before.size())};
        std::memcpy(frame.numbers.add(block.size), found.before.data(), found.before.size() * sizeof(float));
        before.emplace(found.place, block);
    }
    if (before.empty()) return;
    for (std::size_t i = 0; i < frame.items.size(); ++i) {
        const Item& item = frame.items[i];
        if (item.kind != Item::Draw || !item.from_camera || !item.solid || item.vertices != GxVertices::Kept) continue;
        if (const auto found = before.find(item.positions.first); found != before.end()) {
            scene.moving.push_back({i, found->second});
        }
    }
}

}  // namespace purple
