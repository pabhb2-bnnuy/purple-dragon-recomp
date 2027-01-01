#include "graphics/round_models.h"

#include <bit>
#include <cmath>
#include <utility>

namespace purple {
namespace {

using Direction = std::array<float, 3>;

float dot(const Direction& a, const Direction& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Direction unit(const Direction& a) {
    const float length = std::sqrt(dot(a, a));
    return length > 1e-6f ? Direction{a[0] / length, a[1] / length, a[2] / length} : Direction{};
}

std::size_t hash_of(const Direction& place) {
    std::uint64_t hash = 0;
    for (const float number : place) hash = (hash ^ std::bit_cast<std::uint32_t>(number)) * 0x9E3779B97F4A7C15;
    return static_cast<std::size_t>(hash >> 32);
}

}  // namespace

// With room for twice as many places, so that they are found soon.
void RoundModels::make_table(std::size_t size) {
    table_.assign(std::bit_ceil(size * 2), 0);
    for (std::size_t i = 0; i < places_.size(); ++i) {
        std::size_t at = hash_of(places_[i].place) & (table_.size() - 1);
        while (table_[at] != 0) at = (at + 1) & (table_.size() - 1);
        table_[at] = static_cast<std::uint32_t>(i + 1);
    }
}

std::uint32_t RoundModels::find_place(const GxVertex& vertex) {
    constexpr float kEdge = 0.35f;  // the cosine between two sides of an edge
    if ((places_.size() + 1) * 2 > table_.size()) make_table(places_.size() * 2);
    std::size_t at = hash_of(vertex.position) & (table_.size() - 1);
    while (table_[at] != 0 && places_[table_[at] - 1].place != vertex.position) at = (at + 1) & (table_.size() - 1);
    const Direction normal = unit(vertex.normal);
    if (table_[at] == 0) {
        places_.push_back({vertex.position, normal, normal, false});
        table_[at] = static_cast<std::uint32_t>(places_.size());
    } else {
        Place& place = places_[table_[at] - 1];
        if (dot(place.first, normal) < kEdge) place.is_edge = true;
        for (std::size_t n = 0; n < 3; ++n) place.sum[n] += normal[n];
    }
    return table_[at];
}

void RoundModels::write(GxFrame& frame) {
    corners_.shorten(0);
    places_.clear();
    const GxShapes& shapes = frame.shapes;
    bool is_first = true;
    for (const Item& item : frame.items) {
        if (item.kind != Item::Draw || !item.round) continue;
        if (std::exchange(is_first, false)) {
            make_table(8192);
            place_of_.assign(shapes.vertices.size(), 0);
        }
        for (Uint32 i = 0; i < item.index_count; ++i) {
            const std::uint32_t vertex = shapes.indices.data()[item.first_index + i];
            if (place_of_[vertex] == 0) place_of_[vertex] = find_place(shapes.vertices.data()[vertex]);
        }
    }
    if (is_first) return;
    for (Place& place : places_) place.sum = place.is_edge ? Direction{} : unit(place.sum);
    for (const Item& item : frame.items) {
        if (item.kind != Item::Draw || !item.round) continue;
        frame.numbers.data()[item.finals.first] = static_cast<std::uint32_t>(corners_.size());
        GxRoundCorner* const to = corners_.add(item.index_count);
        for (Uint32 i = 0; i < item.index_count; ++i) {
            const std::uint32_t vertex = shapes.indices.data()[item.first_index + i];
            to[i] = {shapes.vertices.data()[vertex], places_[place_of_[vertex] - 1].sum};
        }
    }
}

}  // namespace purple
