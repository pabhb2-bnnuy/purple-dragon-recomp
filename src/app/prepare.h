#pragma once

#include <filesystem>

namespace purple {

// Makes all the large textures and videos that are missing, as part of installing the game, and tells in the console
// how far it is. False if some could not be made: the game can be played anyway, with its own.
bool make_hd_files(const std::filesystem::path& disc, const std::filesystem::path& folder);

}  // namespace purple
