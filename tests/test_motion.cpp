#include <cmath>
#include <numbers>
#include <span>
#include <vector>

#include "check.h"
#include "graphics/gx_motion.h"

using namespace purple;

namespace {

Move turned(double angle, double x, double y, double z) {
    return {{{std::cos(angle), 0, std::sin(angle), x}, {0, 1, 0, y}, {-std::sin(angle), 0, std::cos(angle), z}}};
}

bool is_near(const Move& a, const Move& b, double most) {
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t i = 0; i < 4; ++i) {
            if (std::abs(a[row][i] - b[row][i]) > most) return false;
        }
    }
    return true;
}

// What the game sends for each model: four rows that do not matter here, and its matrix.
void add(GxMotion& motion, std::uint32_t model, std::size_t place, const Move& seen, float reach = 50) {
    std::vector<float> rows(28);
    for (std::size_t i = 0; i < 12; ++i) rows[16 + i] = static_cast<float>(seen[i / 4][i % 4]);
    motion.add(model, reach, place, rows);
}

// Some walls, a lot of grass, the sky and somebody who walks, for a camera that is there.
void draw(GxMotion& motion, const Move& camera, double walked, int first_grass = 0) {
    std::size_t place = 0;
    Move sky = camera;
    for (std::size_t row = 0; row < 3; ++row) sky[row][3] = 0;
    for (std::uint32_t i = 0; i < 3; ++i) add(motion, 900 + i, ++place, sky);
    for (std::uint32_t i = 0; i < 6; ++i) add(motion, 100 + i, ++place, after(camera, turned(i, 300.0 * i, 0, -900)));
    for (int i = first_grass; i < 400; ++i) {
        add(motion, 7, 1000 + static_cast<std::size_t>(i), after(camera, turned(i, i % 20 * 90, 0, i / 20 * -90)));
    }
    add(motion, 500, 500, after(camera, turned(0, walked, 0, -400)));
}

void test_moves() {
    const Move move = turned(0.7, 10, -20, 30);
    CHECK(is_near(after(move, inverse(move)), kNoMove, 1e-9));
    CHECK(is_near(after(inverse(move), move), kNoMove, 1e-9));
}

void test_the_first_picture_follows_nothing() {
    GxMotion motion;
    draw(motion, turned(0, 0, 0, 0), 0);
    CHECK(motion.finish(0.01).restart);
    draw(motion, turned(0, 0, 0, 0), 0);
    CHECK(!motion.finish(0.01).restart);
    motion.forget();
    draw(motion, turned(0, 0, 0, 0), 0);
    CHECK(motion.finish(0.01).restart);
}

void test_the_camera_is_found_and_who_walks_too() {
    GxMotion motion;
    const Move before = turned(0.3, 5, -100, -40), now = turned(0.305, 5.5, -100, -40.6);
    draw(motion, before, 0);
    motion.finish(0.01);
    // Two bunches of grass have left the picture.
    draw(motion, now, 4, 2);
    const GxMotion::Result result = motion.finish(0.01);
    CHECK(!result.restart);
    CHECK(is_near(result.camera, after(before, inverse(now)), 1e-2));
    // The sky does not get nearer, so it is not as still as the walls. The grass is.
    bool walker = false;
    for (const GxMotion::Found& found : result.moving) {
        CHECK(found.place < 10 || found.place == 500);
        if (found.place != 500) continue;
        walker = true;
        CHECK(found.before.size() == 28);
        const Move old = after(before, turned(0, 0, 0, -400));
        CHECK(std::abs(static_cast<double>(found.before[19]) - old[0][3]) < 1e-3);
    }
    CHECK(walker);
}

void test_another_place_is_not_a_movement() {
    GxMotion motion;
    draw(motion, turned(0, 0, 0, 0), 0);
    motion.finish(0.01);
    draw(motion, turned(std::numbers::pi, 4000, 0, 0), 0);
    CHECK(motion.finish(0.01).restart);
}

}  // namespace

int main() {
    test_moves();
    test_the_first_picture_follows_nothing();
    test_the_camera_is_found_and_who_walks_too();
    test_another_place_is_not_a_movement();
    return check::finish();
}
