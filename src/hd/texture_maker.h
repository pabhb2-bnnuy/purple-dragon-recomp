#pragma once

#include <filesystem>

#include "hd/progress.h"
#include "textures/texture_pack.h"

namespace purple {

// Makes the large textures that are missing in the pack, from the player's own disc. The detail comes from a model
// trained with the textures of other games, which runs on the graphics card: `model` is its file. What is made stays
// made, so it can be interrupted. Throws std::runtime_error if something goes wrong.
void make_textures(const std::filesystem::path& disc, TexturePack& pack, const std::filesystem::path& model,
                   const Progress& progress);

}  // namespace purple
