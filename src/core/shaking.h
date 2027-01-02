#pragma once

namespace purple {

// How much a controller has to shake, from 0 to 1. Modern ones have a strong motor, which is slow, and a weak one, which
// is fast.
struct Shaking {
    float strong = 0, weak = 0;
    bool operator==(const Shaking&) const = default;
};

}  // namespace purple
