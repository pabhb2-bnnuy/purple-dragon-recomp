#pragma once

#include <filesystem>

#include "hd/progress.h"
#include "video/video_player.h"

namespace purple {

// Makes the large videos that are missing, from the player's own disc, with the model in that file. Parts of ten
// seconds stay made, so it can be interrupted and go on another day. Throws std::runtime_error if something goes wrong.
void make_videos(const std::filesystem::path& disc, const VideoFolder& videos, const std::filesystem::path& model,
                 const Progress& progress);

}  // namespace purple
