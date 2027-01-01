#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "graphics/gx_frame.h"

namespace purple {

// A corner of a triangle, as round.hlsli reads it.
struct GxRoundCorner {
    GxVertex vertex;
    std::array<float, 3> round{};  // which way the surface bulges there, or zeros if it is an edge
};
static_assert(sizeof(GxRoundCorner) == 64);

// Draws characters with more and smaller triangles that follow a curve, so that they have no corners where they should
// be round. The graphics card does it from a list of its own, with the three corners of each triangle one after
// another. The game moves the skin of its characters for each picture, so this writes that list for each one too.
class RoundModels {
public:
    static constexpr std::uint32_t kSides = 4;  // in how many parts it cuts each side of a triangle

    // Writes the corners of all that is to be round in a picture that is complete, and tells each item where they are.
    void write(GxFrame& frame);
    [[nodiscard]] const GxList<GxRoundCorner>& corners() const { return corners_; }

private:
    // Somewhere with one or more vertices. If they look in very different directions, it is an edge.
    struct Place {
        std::array<float, 3> place{}, first{}, sum{};
        bool is_edge = false;
    };
    std::uint32_t find_place(const GxVertex& vertex);
    void make_table(std::size_t size);

    GxList<GxRoundCorner> corners_;
    std::vector<Place> places_;
    std::vector<std::uint32_t> table_;  // finds places by their hash. 0 is nothing, and the rest are one more
    std::vector<std::uint32_t> place_of_;  // each vertex. The same
};

}  // namespace purple
