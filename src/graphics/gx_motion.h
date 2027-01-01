#pragma once

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace purple {

// What turns a point into another: three rows, and a fourth one that is always 0, 0, 0, 1.
using Move = std::array<std::array<double, 4>, 3>;
constexpr Move kNoMove{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
Move after(const Move& second, const Move& first);
Move inverse(const Move& move);

// Finds out how everything has moved from a picture to the next. The game does not say it: it only
// sends, for each model, the matrices that put it in front of the camera. So this looks for the same
// model in the last picture. Most of the world is still, and that says how the camera has moved.
class GxMotion {
public:
    // Something that is drawn. `model` is a number that says what it is, the same in each picture, and
    // `reach` how far it gets from its origin, and `matrices` the rows that it uses, in the order of
    // GxRows. What is drawn with the same matrices has the same `place`, and comes together.
    void add(std::uint32_t model, float reach, std::size_t place, std::span<const float> matrices);

    struct Found {
        std::size_t place = 0;
        std::vector<float> before;  // the matrices of the last picture
    };
    struct Result {
        // None of it can be followed: it is the first picture, or the camera is somewhere else.
        bool restart = true;
        Move camera = kNoMove;  // from what the camera sees now, to how it saw the same in the last picture
        std::vector<Found> moving;  // what does not go with the rest, by `place`
    };
    // The end of the picture, which has taken that long.
    Result finish(double seconds);
    // What has been added is not of this picture.
    void start_again() { now_.clear(); }
    // The next picture has nothing to do with this one.
    void forget();

private:
    struct Group {  // what has the same matrices
        std::size_t place = 0, first = 0, count = 0;  // its rows, in `numbers`
        std::size_t models = 0;
        double reach = 0;  // of the largest one
    };
    struct Model {
        std::uint32_t model = 0, group = 0;
        auto operator<=>(const Model&) const = default;
    };
    struct Picture {
        std::vector<Group> groups;
        std::vector<Model> models;
        std::vector<float> numbers;
        void clear();
        [[nodiscard]] Move move_of(const Group& group) const;
    };
    [[nodiscard]] std::span<const Model> seen_before(std::uint32_t model) const;
    // The one in the last picture that was nearest to where this one should have been.
    [[nodiscard]] const Group* find_before(const Model& model, const Move& expected, double farthest);
    // How many of some models that there are a lot of would be where they were, if the camera had moved so.
    [[nodiscard]] std::size_t count_still(const Move& camera) const;
    // How the camera has moved, if enough things agree.
    [[nodiscard]] bool find_camera(Move& camera) const;

    Picture now_, before_;
    // The model that find_before was last asked for, and which one of them should come next.
    std::uint32_t last_model_ = 0;
    std::ptrdiff_t next_ = 0;
};

}  // namespace purple
