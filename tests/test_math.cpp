#include "check.h"
#include "core/math.h"

using namespace purple;

namespace {

// Applies a matrix to a point and divides by w, like the GPU does.
Vec3 project(const Mat4& m, Vec3 p) {
    const auto row = [&](std::size_t r) {
        return m.at(r, 0) * p.x + m.at(r, 1) * p.y + m.at(r, 2) * p.z + m.at(r, 3);
    };
    return Vec3{row(0), row(1), row(2)} * (1 / row(3));
}

bool near_to(Vec3 a, Vec3 b) { return length(a - b) < 1e-5f; }

}  // namespace

int main() {
    const Mat4 view = look_at({0, 0, -10}, {0, 0, 0});
    CHECK(near_to(project(view, {0, 0, 0}), {0, 0, 10}));
    CHECK(near_to(project(view, {1, 2, 0}), {1, 2, 10}));  // x stays right: left-handed

    const Mat4 from_the_right = look_at({5, 0, 0}, {0, 0, 0});
    CHECK(near_to(project(from_the_right, {0, 0, 1}), {1, 0, 5}));

    // 90 degrees tall and twice as wide: the edges of the view land on -1 and 1.
    const Mat4 lens = perspective(1.57079633f, 2, 1, 100);
    CHECK(near_to(project(lens, {20, 10, 10}), {1, 1, project(lens, {0, 0, 10}).z}));
    CHECK(near_to(project(lens, {0, 0, 1}), {0, 0, 0}));
    CHECK(near_to(project(lens, {0, 0, 100}), {0, 0, 1}));

    // Moving the point first and then projecting is the same as using the product.
    CHECK(near_to(project(lens * view, {1, 2, 3}), project(lens, project(view, {1, 2, 3}))));
    return check::finish();
}
