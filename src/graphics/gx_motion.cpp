#include "graphics/gx_motion.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace purple {
namespace {

constexpr double kExact = 0.05;  // the numbers of two things that move the same differ less than this

double distance(const Move& a, const Move& b) {
    return std::hypot(a[0][3] - b[0][3], a[1][3] - b[1][3], a[2][3] - b[2][3]);
}

// The largest difference in how they turn things.
double turn(const Move& a, const Move& b) {
    double most = 0;
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t i = 0; i < 3; ++i) most = std::max(most, std::abs(a[row][i] - b[row][i]));
    }
    return most;
}

}  // namespace

Move after(const Move& second, const Move& first) {
    Move result{};
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t n = 0; n < 3; ++n) result[row][i] += second[row][n] * first[n][i];
        }
        result[row][3] += second[row][3];
    }
    return result;
}

Move inverse(const Move& m) {
    Move result{};
    const auto minor = [&](std::size_t a, std::size_t b, std::size_t c, std::size_t d) {
        return m[a][c] * m[b][d] - m[a][d] * m[b][c];
    };
    const double size = m[0][0] * minor(1, 2, 1, 2) - m[0][1] * minor(1, 2, 0, 2) + m[0][2] * minor(1, 2, 0, 1);
    if (size == 0) return kNoMove;
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t i = 0; i < 3; ++i) {
            const std::size_t a = (i + 1) % 3, b = (i + 2) % 3, c = (row + 1) % 3, d = (row + 2) % 3;
            result[row][i] = minor(a, b, c, d) / size;
        }
        for (std::size_t i = 0; i < 3; ++i) result[row][3] -= result[row][i] * m[i][3];
    }
    return result;
}

void GxMotion::Picture::clear() {
    groups.clear();
    models.clear();
    numbers.clear();
}

// Of the matrix that most models use: the one of number 0, or if they have it no more, that of 60.
Move GxMotion::Picture::move_of(const Group& group) const {
    const float* const rows = numbers.data() + group.first + (group.count >= 28 ? 16 : 0);
    Move move{};
    for (std::size_t i = 0; i < 12; ++i) move[i / 4][i % 4] = static_cast<double>(rows[i]);
    return move;
}

void GxMotion::add(std::uint32_t model, float reach, std::size_t place, std::span<const float> matrices) {
    if (matrices.size() < 12) return;
    if (now_.groups.empty() || now_.groups.back().place != place) {
        now_.groups.push_back({place, now_.numbers.size(), matrices.size(), 0, 0});
        now_.numbers.insert(now_.numbers.end(), matrices.begin(), matrices.end());
    }
    Group& group = now_.groups.back();
    ++group.models;
    group.reach = std::max(group.reach, static_cast<double>(reach));
    now_.models.push_back({model, static_cast<std::uint32_t>(now_.groups.size() - 1)});
}

std::span<const GxMotion::Model> GxMotion::seen_before(std::uint32_t model) const {
    const auto first = std::ranges::lower_bound(before_.models, model, {}, &Model::model);
    const auto last = std::ranges::upper_bound(first, before_.models.end(), model, {}, &Model::model);
    return {first, last};
}

std::size_t GxMotion::count_still(const Move& camera) const {
    constexpr std::size_t kTried = 32;
    constexpr std::ptrdiff_t kAround = 4;  // some may have come into the picture or left it
    std::size_t still = 0;
    for (std::size_t i = 0; i < kTried; ++i) {
        const std::size_t at = i * now_.models.size() / kTried;
        const Model& model = now_.models[at];
        const std::span<const Model> same = seen_before(model.model);
        if (same.size() < 2) continue;
        const auto first = std::ranges::lower_bound(now_.models, model.model, {}, &Model::model);
        const std::ptrdiff_t place = now_.models.begin() + static_cast<std::ptrdiff_t>(at) - first;
        const Move expected = after(camera, now_.move_of(now_.groups[model.group]));
        const auto count = static_cast<std::ptrdiff_t>(same.size());
        const std::ptrdiff_t end = std::min(place + kAround + 1, count);
        for (std::ptrdiff_t n = std::max<std::ptrdiff_t>(place - kAround, 0); n < end; ++n) {
            const Group& candidate = before_.groups[same[static_cast<std::size_t>(n)].group];
            if (distance(expected, before_.move_of(candidate)) > kExact) continue;
            ++still;
            break;
        }
    }
    return still;
}

bool GxMotion::find_camera(Move& camera) const {
    struct Vote {
        Move move;
        std::size_t weight;
    };
    // Only of models that there is one of, so that there is no doubt which one it was.
    constexpr std::size_t kMost = 48;
    std::vector<Vote> votes;
    std::size_t last = now_.groups.size();
    for (const Model& model : now_.models) {
        if (model.group == last) continue;
        const Group& group = now_.groups[model.group];
        const auto same = seen_before(model.model);
        if (group.count > 28 || same.empty() || same.front().group != same.back().group) continue;
        const Group& old = before_.groups[same.front().group];
        if (old.count != group.count) continue;
        last = model.group;
        votes.push_back({after(before_.move_of(old), inverse(now_.move_of(group))), group.models});
    }
    if (votes.empty()) return false;
    if (votes.size() > kMost) {
        std::ranges::partial_sort(votes, votes.begin() + kMost, std::ranges::greater{}, &Vote::weight);
        votes.resize(kMost);
    }
    // The sky turns with the rest, but does not get any nearer, so it is important to be exact.
    std::size_t most = 0;
    std::vector<Move> tried;
    const auto same = [](const Move& a, const Move& b) { return turn(a, b) < 1e-4 && distance(a, b) < kExact; };
    for (const Vote& vote : votes) {
        if (std::ranges::any_of(tried, [&](const Move& move) { return same(move, vote.move); })) continue;
        tried.push_back(vote.move);
        std::size_t agree = count_still(vote.move);
        for (const Vote& other : votes) {
            if (same(vote.move, other.move)) agree += other.weight;
        }
        if (agree <= most) continue;
        most = agree;
        camera = vote.move;
    }
    return true;
}

// There can be a thousand of the same one, like grass. They almost always come in the same order, so
// it looks first at the one that follows the last one found, and then farther from it on both sides.
const GxMotion::Group* GxMotion::find_before(const Model& model, const Move& expected, double farthest) {
    const std::span<const Model> same = seen_before(model.model);
    if (model.model != last_model_) next_ = 0;
    last_model_ = model.model;
    const auto count = static_cast<std::ptrdiff_t>(same.size());
    const std::size_t size = now_.groups[model.group].count;
    const Group* nearest = nullptr;
    std::ptrdiff_t place = next_;
    for (std::ptrdiff_t i = 0; i < 2 * count; ++i) {
        const std::ptrdiff_t at = next_ + (i % 2 ? -(i + 1) / 2 : i / 2);
        if (at < 0 || at >= count) continue;
        const Group& candidate = before_.groups[same[static_cast<std::size_t>(at)].group];
        const double far = distance(expected, before_.move_of(candidate));
        if (candidate.count != size || far >= farthest) continue;
        farthest = far;
        nearest = &candidate;
        place = at;
        if (far < 0.5) break;  // no doubt
    }
    if (nearest) next_ = place + 1;
    return nearest;
}

GxMotion::Result GxMotion::finish(double seconds) {
    std::ranges::sort(now_.models);
    Result result;
    // More than this is not moving but being somewhere else. Spyro runs about 1000 units in a second.
    constexpr double kFastest = 12000, kFastestTurn = 15;
    const double time = std::max(seconds, 1.0 / 60);
    if (find_camera(result.camera) && distance(result.camera, kNoMove) < kFastest * time &&
        turn(result.camera, kNoMove) < kFastestTurn * time) {
        result.restart = false;
        std::vector<bool> done(now_.groups.size());
        for (const Model& model : now_.models) {
            if (done[model.group]) continue;
            const Group& group = now_.groups[model.group];
            const Move expected = after(result.camera, now_.move_of(group));
            const Group* const nearest = find_before(model, expected, kFastest * time);
            if (!nearest) continue;
            done[model.group] = true;
            const Move old = before_.move_of(*nearest);
            // Numbers this large are not exact.
            const double size = std::hypot(old[0][3], old[1][3], old[2][3]);
            const double moved = distance(expected, old), turned = turn(expected, old);
            const bool still = moved < 0.03 + size * 3e-6 && turned < 2e-5;
            // Less than a twentieth of a pixel, like grass that is not near.
            constexpr double kTooLittle = 5e-5;
            const bool seems_still =
                moved + 2 * turned * group.reach < kTooLittle * std::max(size - group.reach, 0.0);
            if (group.count <= 28 && (still || seems_still)) continue;
            const auto first = before_.numbers.begin() + static_cast<std::ptrdiff_t>(nearest->first);
            result.moving.push_back({group.place, {first, first + static_cast<std::ptrdiff_t>(nearest->count)}});
        }
    }
    std::swap(now_, before_);
    now_.clear();
    return result;
}

void GxMotion::forget() {
    now_.clear();
    before_.clear();
}

}  // namespace purple
