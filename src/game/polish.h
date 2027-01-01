#pragma once

#include <string_view>

namespace purple {

// How much a surface reflects, from 0 to 100, and whether it moves like water.
struct Polish {
    int amount = 0;
    bool wavy = false;
    bool operator==(const Polish&) const = default;
};

// For a material of the game, by its name.
Polish find_polish(std::string_view material);

}  // namespace purple
