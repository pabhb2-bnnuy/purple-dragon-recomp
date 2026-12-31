#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace purple {

// Compiles HLSL while the program runs, with the compiler that is part of Windows. `kind` is "vs"
// or "ps". Throws if it cannot.
std::vector<std::uint8_t> compile_shader(std::string_view source, const std::string& entry, const std::string& kind);

}  // namespace purple
