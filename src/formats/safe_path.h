#pragma once

#include <filesystem>
#include <string_view>

namespace purple {

// Joins a name found inside a disc or archive to a folder. Throws FormatError if the name
// could land outside it ("../x", "C:x") or is not a valid file name on Windows.
std::filesystem::path safe_join(const std::filesystem::path& folder, std::string_view name);

// Matches '*' (any run of characters) and '?' (any one), ignoring case.
bool matches_pattern(std::string_view pattern, std::string_view name);

}  // namespace purple
