#include "textures/button_icons.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <string_view>

#include "textures/enlarge.h"

namespace purple {
namespace {

// Everything is drawn from shapes that say how far each point is from their edge: less than 0 is inside. From that
// come the smooth edges, the outlines and the light. The unit is a pixel of the game's texture, and the middle of each
// icon is 0, 0.
struct Point {
    float x = 0, y = 0;
};
Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
float dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
float length(Point p) { return std::hypot(p.x, p.y); }

using Shape = std::function<float(Point)>;
using Line = std::vector<Point>;

Shape circle(float radius) {
    return [=](Point p) { return length(p) - radius; };
}

// A box with a radius for each corner: top left, top right, bottom right and bottom left.
Shape box(float width, float height, std::array<float, 4> corners) {
    return [=](Point p) {
        const float r = p.y < 0 ? (p.x < 0 ? corners[0] : corners[1]) : (p.x < 0 ? corners[3] : corners[2]);
        const Point q{std::abs(p.x) - width / 2 + r, std::abs(p.y) - height / 2 + r};
        return std::min(std::max(q.x, q.y), 0.0f) + length({std::max(q.x, 0.0f), std::max(q.y, 0.0f)}) - r;
    };
}

float distance_to_line(Point p, Point a, Point b) {
    const Point along = b - a, from = p - a;
    const float t = std::clamp(dot(from, along) / dot(along, along), 0.0f, 1.0f);
    return length({from.x - along.x * t, from.y - along.y * t});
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

// What is inside some corners, with round ones.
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
Shape both(Shape a, Shape b) {
    return [a = std::move(a), b = std::move(b)](Point p) { return std::min(a(p), b(p)); };
}
// 0 is up, and each one more is a quarter of a turn to the right.
Point turned(Point p, int quarters) {
    for (int i = 0; i < quarters; ++i) p = {-p.y, p.x};
    return p;
}

// ---- Letters ----

struct Letter {
    std::vector<Line> lines;  // as if they were 1 tall
    float width;
};

// Part of a circle. 0 degrees is to the right, and 90 down.
void add_arc(Line& line, Point middle, float radius, float from, float to) {
    constexpr int kSteps = 10;
    for (int i = 0; i <= kSteps; ++i) {
        const float angle = (from + (to - from) * static_cast<float>(i) / kSteps) * std::numbers::pi_v<float> / 180;
        line.push_back({middle.x + radius * std::cos(angle), middle.y + radius * std::sin(angle)});
    }
}

Letter letter(char which) {
    switch (which) {
    case 'A': return {{{{0, 1}, {0.4f, 0}, {0.8f, 1}}, {{0.15f, 0.66f}, {0.65f, 0.66f}}}, 0.8f};
    case 'B': {
        Line top{{0, 0}}, bottom{{0, 0.48f}};
        add_arc(top, {0.32f, 0.24f}, 0.24f, -90, 90);
        top.push_back({0, 0.48f});
        add_arc(bottom, {0.36f, 0.74f}, 0.26f, -90, 90);
        bottom.push_back({0, 1});
        return {{{{0, 0}, {0, 1}}, top, bottom}, 0.62f};
    }
    case 'L': return {{{{0, 0}, {0, 1}, {0.55f, 1}}}, 0.55f};
    case 'R': {
        Line top{{0, 0}};
        add_arc(top, {0.34f, 0.27f}, 0.27f, -90, 90);
        top.push_back({0, 0.54f});
        return {{{{0, 0}, {0, 1}}, top, {{0.34f, 0.54f}, {0.64f, 1}}}, 0.62f};
    }
    case 'T': return {{{{0, 0}, {0.7f, 0}}, {{0.35f, 0}, {0.35f, 1}}}, 0.7f};
    case 'X': return {{{{0, 0}, {0.7f, 1}}, {{0.7f, 0}, {0, 1}}}, 0.7f};
    case 'Y': return {{{{0, 0}, {0.37f, 0.5f}, {0.74f, 0}}, {{0.37f, 0.5f}, {0.37f, 1}}}, 0.74f};
    case 'Z': return {{{{0, 0}, {0.65f, 0}, {0, 1}, {0.65f, 1}}}, 0.65f};
    case '1': return {{{{0, 0.24f}, {0.26f, 0}, {0.26f, 1}}}, 0.3f};
    case '2': {
        Line line;
        add_arc(line, {0.3f, 0.29f}, 0.29f, -170, 35);
        line.push_back({0, 1});
        line.push_back({0.6f, 1});
        return {{line}, 0.6f};
    }
    default: return {{}, 0};
    }
}

Shape word(std::string_view text, float height, Point middle = {}) {
    constexpr float kGap = 0.36f;
    float width = -kGap;
    for (const char c : text) width += letter(c).width + kGap;
    std::vector<Line> lines;
    float x = -width / 2;
    for (const char c : text) {
        const Letter one = letter(c);
        for (Line line : one.lines) {
            for (Point& p : line) p = {middle.x + (x + p.x) * height, middle.y + (p.y - 0.5f) * height};
            lines.push_back(std::move(line));
        }
        x += one.width + kGap;
    }
    return strokes(std::move(lines), height * 0.22f);
}

// ---- Painting ----

struct Colour {
    float r, g, b;
};
constexpr Colour kWhite{0.97f, 0.97f, 0.97f}, kDark{0.02f, 0.02f, 0.03f}, kCharcoal{0.31f, 0.32f, 0.37f},
    kGrey{0.40f, 0.41f, 0.45f};

class Canvas {
public:
    Canvas(Image& image, const ButtonIcon& place)
        : image_(image), left_(static_cast<int>(place.x) * kScale), top_(static_cast<int>(place.y) * kScale),
          width_(static_cast<int>(place.width) * kScale), height_(static_cast<int>(kIconHeight) * kScale) {}

    // As if it were flat.
    void fill(const Shape& shape, Colour colour, float alpha = 1) { paint(shape, colour, alpha, 0); }
    // As if its edges went down, in the last `slope`, and light came from the top left. With all its radius, a circle
    // is a ball.
    void mould(const Shape& shape, Colour colour, float slope) { paint(shape, colour, 1, slope); }
    // Something that can be seen over any picture.
    void button(const Shape& shape, Colour colour, float slope) {
        fill(larger(shape, 1), kDark, 0.9f);
        mould(shape, colour, slope);
    }
    void mark(const Shape& shape, Colour colour) {
        fill(larger(shape, 0.7f), kDark, 0.45f);
        fill(shape, colour);
    }

private:
    static constexpr int kScale = static_cast<int>(kLarger);

    void paint(const Shape& shape, Colour colour, float alpha, float slope) {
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

    // `away` points to the nearest edge, and `up` is 0 there and 1 where it is flat.
    static Colour light(Colour colour, Point away, float up) {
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

    void blend(int x, int y, Colour colour, float alpha) {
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

    Image& image_;
    int left_, top_, width_, height_;
    std::vector<float> distances_;
};

// ---- Buttons ----

constexpr float kRadius = 15;  // of a round button

enum class Side { Left, Right };
enum class Which { Bottom, Left, Right, Top };  // of the four round ones

void draw_face(Canvas& canvas, PadKind kind, Which which) {
    const auto pick = [&](auto bottom, auto left, auto right, auto top) {
        return which == Which::Bottom ? bottom : which == Which::Left ? left : which == Which::Right ? right : top;
    };
    if (kind == PadKind::PlayStation) {
        constexpr float kThick = 2.6f;
        canvas.button(circle(kRadius), kCharcoal, kRadius);
        if (which == Which::Bottom) {
            canvas.mark(strokes({{{-6, -6}, {6, 6}}, {{6, -6}, {-6, 6}}}, kThick), {0.56f, 0.72f, 1.0f});
        } else if (which == Which::Left) {
            canvas.mark(edge_of(box(13, 13, {0.5f, 0.5f, 0.5f, 0.5f}), kThick), {1.0f, 0.58f, 0.86f});
        } else if (which == Which::Right) {
            canvas.mark(edge_of(circle(7.2f), kThick), {1.0f, 0.42f, 0.42f});
        } else {
            canvas.mark(strokes({{{0, -8.2f}, {7.6f, 5}, {-7.6f, 5}, {0, -8.2f}}}, kThick), {0.35f, 0.92f, 0.76f});
        }
        return;
    }
    const bool xbox = kind == PadKind::Xbox;
    const Colour colour = !xbox ? kCharcoal
                                : pick(Colour{0.30f, 0.66f, 0.14f}, Colour{0.08f, 0.38f, 0.88f},
                                       Colour{0.86f, 0.13f, 0.11f}, Colour{0.95f, 0.66f, 0.03f});
    canvas.button(circle(kRadius), colour, kRadius);
    canvas.mark(word(xbox ? pick("A", "X", "B", "Y") : pick("B", "Y", "A", "X"), 14), kWhite);
}

void draw_shoulder(Canvas& canvas, float width, std::string_view text, Side side) {
    const bool left = side == Side::Left;
    canvas.button(box(width, 20, {left ? 11.0f : 5.0f, left ? 5.0f : 11.0f, 5, 5}), kGrey, 4);
    canvas.mark(word(text, 11), kWhite);
}

void draw_trigger(Canvas& canvas, float width, std::string_view text, Side side) {
    const bool left = side == Side::Left;
    canvas.button(box(width, 30, {left ? 17.0f : 6.0f, left ? 6.0f : 17.0f, 5, 5}), kGrey, 5);
    canvas.mark(word(text, 11, {left ? 1.0f : -1.0f, 3}), kWhite);
}

void draw_stick(Canvas& canvas, std::string_view text) {
    canvas.button(circle(kRadius), {0.16f, 0.17f, 0.20f}, 3);
    for (int i = 0; i < 4; ++i) {
        const Shape arrow = polygon({{0, -13.4f}, {2.2f, -11.2f}, {-2.2f, -11.2f}}, 0.2f);
        canvas.fill([=](Point p) { return arrow(turned(p, i)); }, kWhite);
    }
    canvas.fill(circle(10.2f), kDark);
    canvas.mould(circle(9.6f), kGrey, 4);
    canvas.mark(word(text, 9.5f), kWhite);
}

Shape pointing(Shape up, int quarters) {
    // Instead of turning it, we turn each point back.
    return [up = std::move(up), back = (4 - quarters) % 4](Point p) { return up(turned(p, back)); };
}

void draw_cross(Canvas& canvas, PadKind kind) {
    if (kind == PadKind::PlayStation) {  // four keys
        const Shape key = polygon({{-3.9f, -13.8f}, {3.9f, -13.8f}, {3.9f, -7.6f}, {0, -3.9f}, {-3.9f, -7.6f}}, 1.1f);
        for (int i = 0; i < 4; ++i) canvas.button(pointing(key, i), kGrey, 2);
        return;
    }
    canvas.button(both(box(10, 30, {2, 2, 2, 2}), box(30, 10, {2, 2, 2, 2})), kGrey, 2);
    canvas.mould(circle(3.4f), {0.30f, 0.31f, 0.34f}, 3.4f);
}

// One of its four directions. The game's menus show two together, so it is a key on its own: four small crosses could
// not be told apart.
void draw_direction(Canvas& canvas, int quarters) {
    canvas.button(box(26, 26, {5, 5, 5, 5}), kGrey, 3.5f);
    canvas.mark(pointing(polygon({{0, -6.2f}, {6.6f, 4.4f}, {-6.6f, 4.4f}}, 1), quarters), kWhite);
}

void draw_start(Canvas& canvas, PadKind kind) {
    if (kind == PadKind::Switch) {
        canvas.button(circle(12), kCharcoal, 12);
        canvas.mark(strokes({{{-5.5f, 0}, {5.5f, 0}}, {{0, -5.5f}, {0, 5.5f}}}, 3), kWhite);
        return;
    }
    if (kind == PadKind::Xbox) canvas.button(circle(12), kCharcoal, 12);
    else canvas.button(box(17, 29, {8.5f, 8.5f, 8.5f, 8.5f}), kCharcoal, 6);
    const float half = kind == PadKind::Xbox ? 5.5f : 4.2f;
    canvas.mark(strokes({{{-half, -4.5f}, {half, -4.5f}}, {{-half, 0}, {half, 0}}, {{-half, 4.5f}, {half, 4.5f}}}, 2), kWhite);
}

void draw_dot(Canvas& canvas, float y) {
    canvas.fill([=](Point p) { return length(p - Point{0, y}) - 2; }, kWhite);
}

struct Drawn {
    char letter;
    float width;
    std::function<void(Canvas&)> draw;
};

std::vector<Drawn> buttons_of(PadKind kind) {
    const auto pick = [&](std::string_view xbox, std::string_view playstation, std::string_view nintendo) {
        return kind == PadKind::Xbox ? xbox : kind == PadKind::PlayStation ? playstation : nintendo;
    };
    const auto face = [=](char c, Which which) {
        return Drawn{c, 33, [=](Canvas& canvas) { draw_face(canvas, kind, which); }};
    };
    const auto direction = [=](char c, int quarters) {
        return Drawn{c, 29, [=](Canvas& canvas) { draw_direction(canvas, quarters); }};
    };
    const std::string_view z = pick("RB", "R1", "R"), l = pick("LT", "L2", "ZL"), r = pick("RT", "R2", "ZR");
    return {
        face(')', Which::Bottom),  // A
        face('*', Which::Left),    // B
        face('(', Which::Right),   // X
        face('\'', Which::Top),    // Y
        {'0', 33, [](Canvas& canvas) { draw_stick(canvas, "L"); }},
        {'1', 33, [](Canvas& canvas) { draw_stick(canvas, "R"); }},
        {',', 38, [=](Canvas& canvas) { draw_shoulder(canvas, 36, z, Side::Right); }},
        {'!', 34, [=](Canvas& canvas) { draw_trigger(canvas, 32, l, Side::Left); }},
        {'+', 34, [=](Canvas& canvas) { draw_trigger(canvas, 32, r, Side::Right); }},
        {'/', 31, [=](Canvas& canvas) { draw_start(canvas, kind); }},
        {'2', 33, [=](Canvas& canvas) { draw_cross(canvas, kind); }},
        direction('#', 0),
        direction('$', 1),
        direction('%', 2),
        direction('&', 3),
        // The game's font also has these. We have not seen them used.
        {'-', 5, [](Canvas& canvas) { draw_dot(canvas, 11); }},
        {'.', 5, [](Canvas& canvas) { draw_dot(canvas, 11); }},
        {'"', 5, [](Canvas& canvas) { draw_dot(canvas, -5); draw_dot(canvas, 5); }},
    };
}

}  // namespace

ButtonIcons draw_button_icons(PadKind kind) {
    ButtonIcons out;
    out.picture = {kIconsWidth * kLarger, kIconsHeight * kLarger, {}};
    out.picture.rgba.resize(std::size_t{4} * out.picture.width * out.picture.height);
    if (kind == PadKind::GameCube) return out;
    constexpr float kGap = 2;
    float x = kGap, y = kGap;
    for (const Drawn& button : buttons_of(kind)) {
        if (x + button.width + kGap > kIconsWidth) {
            x = kGap;
            y += kIconHeight + kGap;
        }
        const ButtonIcon place{button.letter, x, y, button.width};
        Canvas canvas(out.picture, place);
        button.draw(canvas);
        out.places.push_back(place);
        x += button.width + kGap;
    }
    return out;
}

}  // namespace purple
