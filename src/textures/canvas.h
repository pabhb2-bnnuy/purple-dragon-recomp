#pragma once

#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include "formats/texture.h"
#include "textures/enlarge.h"

namespace purple {

// Everything is drawn from shapes that say how far each point is from their edge: less than 0 is inside. From that
// come the smooth edges, the outlines and the light. The unit is a pixel of the game's texture, and the middle of each
// icon is 0, 0.
struct Point {
    float x = 0, y = 0;
};
inline Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
inline float dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
inline float length(Point p) { return std::hypot(p.x, p.y); }

using Shape = std::function<float(Point)>;
using Line = std::vector<Point>;

Shape circle(float radius);
// A box with a radius for each corner: top left, top right, bottom right and bottom left.
Shape box(float width, float height, std::array<float, 4> corners);
Shape strokes(std::vector<Line> lines, float thickness);
// What is inside some corners, with round ones.
Shape polygon(Line corners, float round);
Shape edge_of(Shape shape, float thickness);
Shape larger(Shape shape, float by);
Shape moved(Shape shape, Point to);
Shape both(Shape a, Shape b);

struct Colour {
    float r, g, b;
};
constexpr Colour kDark{0.02f, 0.02f, 0.03f};

// A part of a picture that is kLarger times larger than these units.
class Canvas {
public:
    Canvas(Image& image, int left, int top, int width, int height)
        : image_(image), left_(left * kScale), top_(top * kScale), width_(width * kScale), height_(height * kScale) {}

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

    void paint(const Shape& shape, Colour colour, float alpha, float slope);
    void blend(int x, int y, Colour colour, float alpha);

    Image& image_;
    int left_, top_, width_, height_;
    std::vector<float> distances_;
};

}  // namespace purple
