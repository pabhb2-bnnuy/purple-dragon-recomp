#include "formats/model.h"

#include <algorithm>
#include <bit>
#include <string_view>

#include "formats/byte_source.h"
#include "formats/endian.h"
#include "formats/text.h"

namespace purple {
namespace {

constexpr std::size_t kHeaderSize = 0x70;
constexpr std::size_t kPartSize = 0x40;
constexpr std::size_t kMeshHeaderSize = 0x20;
constexpr std::size_t kStripVertexSize = 9;
constexpr std::uint8_t kTriangleStrip = 0x98;  // the GameCube's drawing command

// Bounds-checked big-endian reads. Every offset in these files is untrusted.
class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> data) : data_(data) {}

    [[nodiscard]] std::span<const std::uint8_t> bytes(std::uint64_t at, std::uint64_t size) const {
        if (at > data_.size() || size > data_.size() - at) {
            throw FormatError("model data lies outside its file");
        }
        return data_.subspan(static_cast<std::size_t>(at), static_cast<std::size_t>(size));
    }
    [[nodiscard]] std::uint8_t u8(std::uint64_t at) const { return bytes(at, 1)[0]; }
    [[nodiscard]] std::uint16_t u16(std::uint64_t at) const {
        const auto b = bytes(at, 2);
        return static_cast<std::uint16_t>(b[0] << 8 | b[1]);
    }
    [[nodiscard]] std::int16_t s16(std::uint64_t at) const {
        return static_cast<std::int16_t>(u16(at));
    }
    [[nodiscard]] std::uint32_t u32(std::uint64_t at) const { return load_be32(bytes(at, 4), 0); }
    [[nodiscard]] float f32(std::uint64_t at) const { return std::bit_cast<float>(u32(at)); }
    [[nodiscard]] Float3 float3(std::uint64_t at) const {
        return {f32(at), f32(at + 4), f32(at + 8)};
    }
    [[nodiscard]] std::string text(std::uint32_t at) const { return read_c_string(data_, at); }
    [[nodiscard]] bool starts_with(std::string_view magic) const {
        return data_.size() >= magic.size() && std::equal(magic.begin(), magic.end(), data_.begin());
    }

private:
    std::span<const std::uint8_t> data_;
};

std::size_t count_at(const Reader& mdl, std::size_t at) {
    const std::int16_t count = mdl.s16(at);
    if (count < 0) {
        throw FormatError("model has a negative count");
    }
    return static_cast<std::size_t>(count);
}

void read_mesh(const Reader& mdg, std::uint64_t start, bool has_bones, ModelMesh& mesh) {
    const std::size_t strips = mdg.u16(start + 0x06);
    const std::uint64_t colours = start + kMeshHeaderSize + mdg.u32(start + 0x10);
    const std::uint64_t positions = colours + mdg.u32(start + 0x14);
    const std::uint64_t uvs = positions + mdg.u32(start + 0x18);
    const std::uint64_t position_size = has_bones ? 20 : 12;

    std::uint64_t at = start + kMeshHeaderSize;
    for (std::size_t strip = 0; strip < strips; ++strip) {
        if (mdg.u8(at) != kTriangleStrip) {
            throw FormatError("model uses an unknown drawing command");
        }
        const std::uint32_t count = mdg.u16(at + 1);
        at += 3;
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        for (std::uint32_t i = 0; i < count; ++i, at += kStripVertexSize) {
            ModelVertex vertex;
            const std::uint64_t position = positions + mdg.u16(at) * position_size;
            vertex.position = mdg.float3(position);
            for (std::size_t axis = 0; axis < 3; ++axis) {
                vertex.normal[axis] = static_cast<std::int8_t>(mdg.u8(at + 2 + axis)) / 64.0f;
            }
            const auto colour = mdg.bytes(colours + mdg.u16(at + 5) * 4ull, 4);
            std::copy(colour.begin(), colour.end(), vertex.colour.begin());
            const std::uint64_t uv = uvs + mdg.u16(at + 7) * 4ull;
            vertex.uv = {mdg.s16(uv) / 4096.0f, mdg.s16(uv + 2) / 4096.0f};
            if (has_bones) {
                vertex.bones = {mdg.u8(position + 12), mdg.u8(position + 13)};
                vertex.weight = mdg.u8(position + 14);
            }
            mesh.vertices.push_back(vertex);
            if (i >= 2) {
                // Every other triangle of a strip is wound the other way.
                const std::uint32_t v = first + i;
                const std::uint32_t odd = i & 1;
                mesh.indices.insert(mesh.indices.end(), {v - 2 + odd, v - 1 - odd, v});
            }
        }
    }
}

}  // namespace

Model parse_model(std::span<const std::uint8_t> mdl_file, std::span<const std::uint8_t> mdg_file) {
    const Reader mdl(mdl_file), mdg(mdg_file);
    if (!mdl.starts_with("MDL3") || !mdg.starts_with("MDG3") || mdl_file.size() < kHeaderSize) {
        throw FormatError("not a model");
    }
    Model model;
    const std::size_t part_count = count_at(mdl, 0x04);
    const std::size_t material_count = count_at(mdl, 0x06);
    model.bounds_min = mdl.float3(0x30);
    model.bounds_size = mdl.float3(0x40);

    const std::uint64_t parts = mdl.u32(0x50);
    for (std::size_t i = 0; i < part_count; ++i) {
        const std::uint64_t at = parts + i * kPartSize;
        model.parts.push_back({mdl.text(mdl.u32(at + 0x30)), mdl.u8(at + 0x38), mdl.s16(at + 0x3A)});
    }
    const std::uint64_t materials = mdl.u32(0x54);
    for (std::size_t i = 0; i < material_count; ++i) {
        model.materials.push_back(mdl.text(mdl.u32(materials + i * 4)));
    }

    // One optional mesh for each pair of material and part.
    const std::uint64_t table = mdl.u32(0x68);
    for (std::size_t i = 0; i < part_count * material_count; ++i) {
        if (const std::uint32_t offset = mdl.u32(table + i * 4); offset != 0) {
            ModelMesh mesh;
            mesh.part = i % part_count;
            mesh.material = i / part_count;
            read_mesh(mdg, offset, model.parts[mesh.part].has_bones(), mesh);
            model.meshes.push_back(std::move(mesh));
        }
    }
    return model;
}

}  // namespace purple
