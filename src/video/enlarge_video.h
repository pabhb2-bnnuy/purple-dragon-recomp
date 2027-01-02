#pragma once

#include <cstdint>
#include <span>

#include "formats/texture.h"
#include "video/video_file.h"

namespace purple {

// What is in a picture of a .thp video, in the usual colours, for a model that makes it larger.
Image picture_of_thp(std::span<const std::uint8_t> data);
// Five eighths as wide and tall. The pictures have less detail than pixels, and with fewer the model needs much less time.
Image make_smaller(const Image& image);
// The other way round, for the large one. The colours are those that the game expects. Its sizes have to be even.
VideoPicture video_picture_of(const Image& image);

}  // namespace purple
