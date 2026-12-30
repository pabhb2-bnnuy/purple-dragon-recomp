#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ember {

using Float3 = std::array<float, 3>;

struct ModelVertex {
    Float3 position{};
    Float3 normal{};
    std::array<float, 2> uv{};
    std::array<std::uint8_t, 4> colour{};
    // Which bones move this vertex, and how much the first one counts (255: only it).
    std::array<std::uint8_t, 2> bones{};
    std::uint8_t weight = 255;
    std::uint8_t unused = 0;
};

struct ModelPart {
    std::string name;
    std::uint8_t kind = 0;   // 0: rigid; 1, 2: moved by bones; 4, 5: also changes shape
    std::int16_t bone = -1;  // for rigid parts that follow a bone

    [[nodiscard]] bool has_bones() const { return kind != 0; }
    // Variants for facial animation. They overlap the normal part.
    [[nodiscard]] bool changes_shape() const { return kind == 4 || kind == 5; }
};

struct ModelMesh {
    std::size_t part = 0;
    std::size_t material = 0;
    std::vector<ModelVertex> vertices;
    std::vector<std::uint32_t> indices;  // triangles, clockwise when seen from the front
};

struct Model {
    Float3 bounds_min{};
    Float3 bounds_size{};
    std::vector<ModelPart> parts;
    std::vector<std::string> materials;
    std::vector<ModelMesh> meshes;
};

// A model is two files: .mdl describes it and .mdg holds its geometry.
// See docs/formats/mdl.md.
Model parse_model(std::span<const std::uint8_t> mdl, std::span<const std::uint8_t> mdg);

}  // namespace ember
