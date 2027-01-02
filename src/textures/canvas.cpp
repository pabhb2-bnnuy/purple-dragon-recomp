#include "textures/canvas.h"

#include <algorithm>
#include <numbers>
#include <utility>

namespace purple {
namespace {

float distance_to_line(Point p, Point a, Point b) {
    const Point along = b - a, from = p - a;
    const float t = std::clamp(dot(from, along) / dot(along, along), 0.0f, 1.0f);
    return length({from.x - along.x * t, from.y - along.y * t});
}

// `away` points to the nearest edge, and `up` is 0 there and 1 where it is flat.
Colour light(Colour colour, Point away, float up) {
    constexpr std::array kLight{-0.45f, -0.65f, 0.612f};
    constexpr std::array kBetween{-0.25f, -0.362f, 0.898f};  // that and who looks: where it shines
    const float tall = std::sin(up * std::numbers::pi_v<float> / 2), flat = std::sqrt(std::max(0.0f, 1 - tall * tall));
    const float size = std::max(length(away), 1e-6f);
    const float x = away.x / size * flat, y = away.y / size * flat;
    const float bright = 0.42f + 0.95f * std::max(0.0f, x * kLight[0] + y * kLight[1] + tall * kLight[2]);
    const float shine =
        0.38f * std::pow(std::max(0.0f, x * kBetween[0] + y * kBetween[1] + tall * kBetween[2]), 40.0f) * flat * 2;
    const auto one = [&](float c) { return std::min(1.0f, c * bright + shine); };
    return {one(colour.r), one(colour.g), one(colour.b)};
}

}  // namespace

Shape circle(float radius) {
    return [=](Point p) { return length(p) - radius; };
}

Shape box(float width, float height, std::array<float, 4> corners) {
    return [=](Point p) {
        const float r = p.y < 0 ? (p.x < 0 ? corners[0] : corners[1]) : (p.x < 0 ? corners[3] : corners[2]);
        const Point q{std::abs(p.x) - width / 2 + r, std::abs(p.y) - height / 2 + r};
        return std::min(std::max(q.x, q.y), 0.0f) + length({std::max(q.x, 0.0f), std::max(q.y, 0.0f)}) - r;
    };
}

Shape strokes(std::vector<Line> lines, float thickness) {
    return [lines = std::move(lines), thickness](Point p) {
        float nearest = 1000;
        for (const Line& line : lines) {
            for (std::size_t i = 1; i < line.size(); ++i) {
                nearest = std::min(nearest, distance_to_line(p, line[i - 1], line[i]));
            }
        }
        return nearest - thickness / 2;
    };
}

Shape polygon(Line corners, float round) {
    return [corners = std::move(corners), round](Point p) {
        float nearest = 1000;
        bool inside = false;
        for (std::size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++) {
            const Point a = corners[i], b = corners[j];
            nearest = std::min(nearest, distance_to_line(p, a, b));
            if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
        }
        return (inside ? -nearest : nearest) - round;
    };
}

Shape edge_of(Shape shape, float thickness) {
    return [shape = std::move(shape), thickness](Point p) { return std::abs(shape(p)) - thickness / 2; };
}
Shape larger(Shape shape, float by) {
    return [shape = std::move(shape), by](Point p) { return shape(p) - by; };
}
Shape moved(Shape shape, Point to) {
    return [shape = std::move(shape), to](Point p) { return shape(p - to); };
}
Shape both(Shape a, Shape b) {
    return [a = std::move(a), b = std::move(b)](Point p) { return std::min(a(p), b(p)); };
}

void Canvas::paint(const Shape& shape, Colour colour, float alpha, float slope) {
    // With one more on each side, for the light.
    const int across = width_ + 2;
    distances_.resize(static_cast<std::size_t>(across) * static_cast<std::size_t>(height_ + 2));
    const auto distance = [&](int x, int y) -> float& {
        return distances_[static_cast<std::size_t>((y + 1) * across + x + 1)];
    };
    constexpr float kPixel = 1.0f / kScale;
    for (int y = -1; y <= height_; ++y) {
        for (int x = -1; x <= width_; ++x) {
            distance(x, y) = shape({(static_cast<float>(x) + 0.5f - static_cast<float>(width_) / 2) * kPixel,
                                    (static_cast<float>(y) + 0.5f - static_cast<float>(height_) / 2) * kPixel});
        }
    }
    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            const float d = distance(x, y);
            const float covered = std::clamp(0.5f - d * kScale, 0.0f, 1.0f) * alpha;
            if (covered <= 0) continue;
            Colour lit = colour;
            if (slope > 0) {
                const Point away{distance(x + 1, y) - distance(x - 1, y), distance(x, y + 1) - distance(x, y - 1)};
                lit = light(colour, away, std::clamp(-d / slope, 0.0f, 1.0f));
            }
            blend(x, y, lit, covered);
        }
    }
}

void Canvas::blend(int x, int y, Colour colour, float alpha) {
    const std::size_t at = (static_cast<std::size_t>(top_ + y) * image_.width + static_cast<std::size_t>(left_ + x)) * 4;
    std::uint8_t* const to = &image_.rgba[at];
    const float below = static_cast<float>(to[3]) / 255 * (1 - alpha), all = alpha + below;
    const auto one = [&](std::uint8_t& out, float c) {
        out = static_cast<std::uint8_t>(std::lround((c * 255 * alpha + static_cast<float>(out) * below) / all));
    };
    one(to[0], colour.r);
    one(to[1], colour.g);
    one(to[2], colour.b);
    to[3] = static_cast<std::uint8_t>(std::lround(all * 255));
}

}  // namespace purple
