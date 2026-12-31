#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "check.h"
#include "runtime/frame_steps.h"

double g_frame_length = 1;
std::uint32_t g_new_count = 1;

namespace {

constexpr double kOriginalFrame = 1.0 / 30;

// What `change` makes of `value` in some seconds, at a frame rate.
template <typename Change>
double after(double seconds, int fps, double value, Change change) {
    g_frame_length = 30.0 / fps;
    const long frames = std::lround(seconds * fps);
    for (long i = 0; i < frames; ++i) value = change(value);
    return value;
}

// Checks that it is the same as in the original at any frame rate, give or take `error`.
template <typename Change>
void check_any_rate(double seconds, double value, double error, Change change) {
    const double original = after(seconds, 30, value, change);
    for (const int fps : {60, 120, 180, 240, 1000}) {
        CHECK(std::abs(after(seconds, fps, value, change) - original) <= error);
    }
}

void test_one_step() {
    check_any_rate(2, 0, 0.001, [](double v) { return v + each_frame_step(0.25); });
    check_any_rate(2, 100, 0.01, [](double v) { return v * each_frame_keep(0.9); });
    check_any_rate(2, 100, 0.01, [](double v) { return v + (7 - v) * each_frame_blend(0.2); });
    // Something that moves 60 in each second: the original saw it move 2 in each frame.
    check_any_rate(2, 0, 0.001, [](double) {
        return each_frame_speed(60 * g_frame_length * kOriginalFrame);
    });
}

void test_original_is_the_same() {
    g_frame_length = 1;
    CHECK(each_frame_step(0.7) == static_cast<float>(0.7));
    CHECK(each_frame_keep(0.7) == static_cast<float>(0.7));
    CHECK(each_frame_ahead(kOriginalFrame) == kOriginalFrame);
    CHECK(each_frame_halfway(0.25) == 0.25);
    CHECK(each_frame_blend(1) == 1);
}

// How the game brings an angle closer to another: KDMath_SmoothToAngle.
double smooth(double from, double to, double speed, double time) {
    const double part = std::min(0.5 * speed * time, 1.0);
    from += (to - from) * part;
    return from + (to - from) * part;
}

// Spyro chooses a direction closer to the stick's, and then turns part of the way to it.
void test_turning_in_two_steps() {
    const auto turn = [](auto time_ahead) {
        return [time_ahead](double angle) {
            const double time = g_frame_length * kOriginalFrame;
            const double chosen = smooth(angle, 1, 30, time_ahead(time));
            return smooth(angle, chosen, 30, time);
        };
    };
    check_any_rate(0.1, 0, 0.05, turn([](double time) { return each_frame_ahead(time); }));
    // Without it he would take several times longer.
    const auto plain = turn([](double time) { return time; });
    CHECK(after(0.1, 30, 0, plain) > 0.9);
    CHECK(after(0.1, 240, 0, plain) < 0.4);
}

// In the air he goes half of the way in each frame, to a direction that is a little ahead.
void test_turning_in_the_air() {
    check_any_rate(0.5, 0, 0.01, [](double angle) {
        const double time = each_frame_halfway(g_frame_length * kOriginalFrame);
        return angle + (smooth(angle, 1, 2.4, time) - angle) * each_frame_blend(0.5);
    });
}

}  // namespace

int main() {
    test_one_step();
    test_original_is_the_same();
    test_turning_in_two_steps();
    test_turning_in_the_air();
    return check::finish();
}
