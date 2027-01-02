#pragma once

#include <filesystem>

#include "app/progress.h"
#include "textures/texture_pack.h"

namespace purple {

// Makes the large textures that are missing in the pack, from the player's own disc. The detail comes from a model
// trained with the textures of other games, which another program (upscaler/, next to ours) runs on the graphics card.
// What is made stays made, so it can be interrupted and go on another day. `work_folder` is only for it, and is gone
// at the end. Throws std::runtime_error if something goes wrong.
void make_textures(const std::filesystem::path& disc, TexturePack& pack, const std::filesystem::path& work_folder,
                   const Progress& progress);

}  // namespace purple
