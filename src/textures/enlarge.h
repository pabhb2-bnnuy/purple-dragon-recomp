#pragma once

#include <cstdint>
#include <optional>

#include "formats/texture.h"

namespace purple {

// How many times wider and taller the textures are made.
constexpr std::uint32_t kLarger = 4;

// What a model that makes pictures larger needs to know of a texture. It only understands opaque pictures, and it
// does not know that most textures go on at the other side.
struct ToEnlarge {
    Image colours;               // with a margin all around, and without alpha
    std::optional<Image> alpha;  // the same, in greys, if it has more than yes and no
};
ToEnlarge prepare_to_enlarge(const Image& texture);

// Makes the large texture from what the model has made with that. It keeps the colours of the small one: the model
// only gives the detail. Throws std::runtime_error if the sizes are not right.
Image finish_enlarging(const Image& texture, const Image& colours, const Image* alpha);

}  // namespace purple
