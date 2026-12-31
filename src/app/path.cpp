#include "app/path.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <queue>
#include <tuple>
#include <unordered_map>

namespace purple {
namespace {

constexpr float kBody = 100;   // height of the ball that looks for walls
constexpr float kLayer = 60;   // two grounds nearer than this, one above the other, are the same
constexpr float kNone = -1e9f;

struct Node {
    int x, z;
    float y;
    float cost = 0;
    int from = -1;
    bool jump = false, closed = false;
};

class Search {
public:
    Search(const Ray& ray, const Place& from, const Place& to, const Legs& legs, std::size_t most)
        : ray_(ray), from_(from), to_(to), legs_(legs), most_(most) {}

    std::vector<PathStep> run() {
        add(0, 0, from_.y, 0, -1, false);
        int best = 0;
        float nearest = left(nodes_[0]);
        while (!open_.empty() && nodes_.size() < most_) {
            const int at = std::get<1>(open_.top());
            open_.pop();
            if (nodes_[static_cast<std::size_t>(at)].closed) continue;
            nodes_[static_cast<std::size_t>(at)].closed = true;
            const Node node = nodes_[static_cast<std::size_t>(at)];
            const float distance = left(node);
            if (distance < nearest) nearest = distance, best = at;
            if (distance < legs_.cell * 1.5f) break;
            for (int dx = -1; dx <= 1; ++dx) {
                for (int dz = -1; dz <= 1; ++dz) {
                    if (dx != 0 || dz != 0) try_way(node, at, dx, dz);
                }
            }
        }
        std::vector<PathStep> path;
        for (int i = best; i >= 0; i = nodes_[static_cast<std::size_t>(i)].from) {
            const Node& node = nodes_[static_cast<std::size_t>(i)];
            path.push_back({place(node.x, node.y, node.z), node.jump});
        }
        std::ranges::reverse(path);
        return path;
    }

private:
    [[nodiscard]] Place place(int x, float y, int z) const {
        return {from_.x + static_cast<float>(x) * legs_.cell, y, from_.z + static_cast<float>(z) * legs_.cell};
    }
    [[nodiscard]] float left(const Node& node) const {
        const Place at = place(node.x, node.y, node.z);
        const float up = (to_.y - at.y) * 0.5f;
        return std::sqrt((to_.x - at.x) * (to_.x - at.x) + (to_.z - at.z) * (to_.z - at.z) + up * up);
    }

    // The first ground below a height.
    float ground(int x, int z, float below) {
        const auto key = std::tuple{x, z, static_cast<int>(std::floor(below / 20))};
        if (const auto known = grounds_.find(key); known != grounds_.end()) return known->second;
        const auto hit = ray_(place(x, below, z), place(x, below - legs_.drop - legs_.jump, z), 0);
        return grounds_[key] = hit ? hit->y : kNone;
    }
    [[nodiscard]] bool clear(const Place& a, const Place& b) const { return !ray_(a, b, legs_.body); }

    void try_way(const Node& node, int index, int dx, int dz) {
        const float length = std::sqrt(static_cast<float>(dx * dx + dz * dz)) * legs_.cell;
        // On foot.
        const Place here = place(node.x, node.y, node.z);
        const float y = ground(node.x + dx, node.z + dz, node.y + kBody);
        if (y != kNone && y > node.y - 150 && y < node.y + legs_.step) {
            const Place there = place(node.x + dx, y, node.z + dz);
            if (clear({here.x, here.y + kBody, here.z}, {there.x, there.y + kBody, there.z})) {
                add(node.x + dx, node.z + dz, y, node.cost + length + beside_wall(there), index, false);
                return;
            }
        }
        // Up, across or down in the air. Only looked at where walking ends, which is what makes this quick.
        const float top = node.y + legs_.jump + 30;
        if (!clear({here.x, here.y + kBody, here.z}, {here.x, top + kBody, here.z})) return;
        const int most = static_cast<int>(legs_.jump_long / length);
        for (int n = 1; n <= most; ++n) {
            const int x = node.x + dx * n, z = node.z + dz * n;
            const Place above = place(x, top, z);
            if (!clear({here.x, top, here.z}, above)) return;
            const float landing = ground(x, z, top);
            if (landing == kNone || landing > node.y + legs_.jump || landing < node.y - legs_.drop) continue;
            if (n == 1 && std::abs(landing - node.y) < legs_.step) continue;
            const float effort = std::abs(landing - node.y) * (landing > node.y ? 1.0f : 0.4f);
            add(x, z, landing, node.cost + length * static_cast<float>(n) * 1.5f + 250 + effort, index, true);
        }
    }

    // Keeps a little away from walls and edges, where a real body gets caught.
    float beside_wall(const Place& at) {
        const auto key = std::tuple{static_cast<int>(at.x), static_cast<int>(at.z), static_cast<int>(at.y / 20)};
        if (const auto known = walls_.find(key); known != walls_.end()) return known->second;
        float cost = 0;
        for (const auto& [x, z] : {std::pair{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}}) {
            const Place body{at.x, at.y + kBody, at.z}, side{at.x + x * 90, at.y + kBody, at.z + z * 90};
            if (!clear(body, side)) {
                cost += 60;
            } else if (!ray_(side, {side.x, side.y - 280, side.z}, 0)) {
                cost += 80;
            }
        }
        return walls_[key] = cost;
    }

    void add(int x, int z, float y, float cost, int from, bool jump) {
        const auto key = std::tuple{x, z, static_cast<int>(std::floor(y / kLayer))};
        const auto known = known_.find(key);
        if (known != known_.end()) {
            Node& node = nodes_[static_cast<std::size_t>(known->second)];
            if (node.closed || node.cost <= cost) return;
            node.cost = cost, node.from = from, node.jump = jump, node.y = y;
            open_.emplace(cost + left(node), known->second);
            return;
        }
        const int index = static_cast<int>(nodes_.size());
        nodes_.push_back({x, z, y, cost, from, jump});
        known_[key] = index;
        open_.emplace(cost + left(nodes_.back()), index);
    }

    const Ray& ray_;
    Place from_, to_;
    Legs legs_;
    std::size_t most_;
    std::vector<Node> nodes_;
    std::map<std::tuple<int, int, int>, int> known_;
    std::map<std::tuple<int, int, int>, float> grounds_, walls_;
    using Entry = std::tuple<float, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open_;
};

}  // namespace

std::vector<PathStep> find_path(const Ray& ray, const Place& from, const Place& to, const Legs& legs,
                                std::size_t most_places) {
    return Search(ray, from, to, legs, most_places).run();
}

}  // namespace purple
