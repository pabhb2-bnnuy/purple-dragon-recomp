#pragma once

#include <functional>
#include <optional>
#include <vector>

namespace purple {

struct Place {
    float x = 0, y = 0, z = 0;
};

// How a character may move, in the game's units. Spyro is about 100 long.
struct Legs {
    float cell = 80;        // how finely the ground is looked at
    float step = 45;        // walks up this much
    float body = 45;        // half as wide as this
    float jump = 460;       // jumps up this much
    float jump_long = 800;  // jumps over this much
    float drop = 1200;      // dares to fall this much
};

struct PathStep {
    Place at;
    bool jump = false;  // to get here from the one before
};

// Where a ball of some radius that goes straight first touches something solid, if it does. With no
// radius, it is a line.
using Ray = std::function<std::optional<Place>(const Place& from, const Place& to, float radius)>;

// Finds a way over ground that is only known by asking `ray`. If there is none, goes as near as it can.
std::vector<PathStep> find_path(const Ray& ray, const Place& from, const Place& to, const Legs& legs,
                                std::size_t most_places = 40000);

}  // namespace purple
