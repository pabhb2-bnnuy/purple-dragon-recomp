#pragma once

#include <cstdint>
#include <span>

namespace purple {

// One picture of a .thp video, the console's format: a JPEG without the escape bytes. It is split
// into brightness, at full size, and two colours at half size, in the 8x4 tiles that the console's
// graphics chip reads.
struct ThpPicture {
    std::uint32_t width = 0, height = 0;
};

// Reads only the size. Throws std::runtime_error if this is not such a picture, or if it uses
// something that these videos never do.
[[nodiscard]] ThpPicture read_thp_size(std::span<const std::uint8_t> data);

// The console's own decoder has a mistake: in the rows of a block that only have the two lowest
// frequencies, one sign is wrong, which exchanges what makes the two middle columns different. It
// can be seen as faint vertical lines. We only repeat it to compare both decoders.
enum class ThpMistake { kFix, kKeep };

// `y` needs width x height bytes, and the others a quarter of that.
ThpPicture decode_thp(std::span<const std::uint8_t> data, std::span<std::uint8_t> y,
                      std::span<std::uint8_t> u, std::span<std::uint8_t> v,
                      ThpMistake mistake = ThpMistake::kFix);

}  // namespace purple
