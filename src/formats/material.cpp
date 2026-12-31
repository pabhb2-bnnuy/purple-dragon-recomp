#include "formats/material.h"

#include <bit>

#include "formats/byte_source.h"
#include "formats/endian.h"
#include "formats/text.h"

namespace purple {
namespace {

constexpr std::size_t kFileSize = 0x1E8;

// Bits of the word at 0x1E0: which fields the file sets. The rest keep their defaults.
enum Field : std::uint32_t {
    kBlend = 1u << 1,
    kTextureMode = 1u << 2,
    kColour = 1u << 3,
    kAlphaCutoff = 1u << 7,
    kCull = 1u << 8,
    kClamp = 1u << 10,
    kDepthWrite = 1u << 11,
    kDepthTest = 1u << 12,
    kTexture = 1u << 15,
};

}  // namespace

Material default_material(std::string_view name) {
    Material material;
    material.texture = name;
    return material;
}

Material parse_material(std::string_view name, std::span<const std::uint8_t> file) {
    if (file.size() != kFileSize) {
        throw FormatError("material file has the wrong size");
    }
    // Little-endian even on GameCube: the game swaps it after loading.
    const auto number = [&](std::size_t at) { return std::bit_cast<float>(load_le32(file, at)); };
    const std::uint32_t fields = load_le32(file, 0x1E0);

    Material material = default_material(name);
    if (fields & kBlend) {
        const std::uint32_t blend = load_le32(file, 0x24);
        material.blend = blend == 1 ? Blend::Add : blend == 2 ? Blend::Subtract : Blend::Alpha;
    }
    if (fields & kTextureMode) material.environment_map = load_le32(file, 0x28) == 2;
    if (fields & kColour) {
        for (std::size_t i = 0; i < 4; ++i) material.colour[i] = number(0x30 + 4 * i);
    }
    if (fields & kAlphaCutoff) material.alpha_cutoff = number(0x2C);
    if (fields & kCull) {
        if (file[0xE0] > 2) throw FormatError("material has an unknown culling mode");
        material.cull = static_cast<Cull>(file[0xE0]);
    }
    if (fields & kClamp) {
        material.clamp_u = file[0xE2] != 0;
        material.clamp_v = file[0xE3] != 0;
    }
    if (fields & kDepthWrite) material.depth_write = file[0xE4] != 0;
    if (fields & kDepthTest) material.depth_test = file[0xE5] != 0;
    if (fields & kTexture) material.texture = read_c_string(file.subspan(0xE8, 32), 0);
    return material;
}

}  // namespace purple
