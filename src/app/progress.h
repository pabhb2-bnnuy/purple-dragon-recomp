#pragma once

#include <cstddef>
#include <functional>

namespace purple {

// Called every now and then by something that takes long: how many are done, of how many.
using Progress = std::function<void(std::size_t done, std::size_t all)>;

}  // namespace purple
