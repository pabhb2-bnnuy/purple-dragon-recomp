#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace purple {

// The console's graphics chip, "GX", takes a stream of bytes: settings and shapes. This reads it.
// It knows nothing about how things are drawn; GxRenderer does that.
struct GxVertex {
    std::array<float, 3> position{};
    std::array<float, 3> normal{};
    std::array<std::array<std::uint8_t, 4>, 2> colour{{{255, 255, 255, 255}, {255, 255, 255, 255}}};
    // Which matrix moves the position, and which each texture coordinate. The last two are always 0.
    std::array<std::uint8_t, 12> matrices{};
    std::array<float, 2> uv{};
};
// With all the texture coordinates there can be. Nearly every shape has one or none.
struct GxWideVertex : GxVertex {
    std::array<std::array<float, 2>, 7> more_uv{};
};

// A list that grows without giving new elements a value first, and without copies when it is
// emptied: it is filled again in every frame.
template <typename T>
class GxList {
public:
    // Returns where to write them.
    T* add(std::size_t count) {
        if (size_ + count > room_) {
            const std::size_t room = std::max(room_ * 2, size_ + count);
            auto items = std::make_unique_for_overwrite<std::byte[]>(room * sizeof(T));
            if (size_ > 0) std::memcpy(items.get(), items_.get(), size_ * sizeof(T));
            items_ = std::move(items);
            room_ = room;
        }
        size_ += count;
        return data() + size_ - count;
    }
    void shorten(std::size_t size) { size_ = std::min(size_, size); }
    [[nodiscard]] T* data() const { return reinterpret_cast<T*>(items_.get()); }
    [[nodiscard]] std::size_t size() const { return size_; }
    [[nodiscard]] std::size_t bytes() const { return size_ * sizeof(T); }

private:
    std::unique_ptr<std::byte[]> items_;
    std::size_t size_ = 0, room_ = 0;
};

// Shapes, one after another. Each index is a place in one of the lists of vertices.
struct GxShapes {
    GxList<GxVertex> vertices;
    GxList<GxWideVertex> wide_vertices;
    GxList<std::uint32_t> indices;
    // Those of models that do not change. They stay in the graphics card: these are only the new
    // ones, and there were as many as the other two numbers say when the picture started.
    GxList<GxVertex> kept;
    GxList<std::uint32_t> kept_indices;
    std::size_t kept_before = 0, kept_indices_before = 0;
};

enum class GxShape { Triangles, Lines };
enum class GxVertices { Plain, Wide, Kept };  // in which list they are

// How many rows of the matrices something uses, from the first one. The first four are the numbers
// 60 to 63, because games keep there the matrix that changes nothing: most shapes use that one and
// the one of number 0.
struct GxRows {
    unsigned positions = 0, normals = 0;
    static constexpr std::size_t kCount = 64, kNormals = 32, kMoved = 4;

    void add_position(unsigned matrix) {
        add_texture(matrix);
        normals = std::max(normals, std::min<unsigned>(matrix % kNormals + 3, kNormals));
    }
    void add_texture(unsigned matrix) {
        positions = std::max(positions, std::min<unsigned>((matrix + kMoved) % kCount + 3, kCount));
    }
};

// The last thing added to the shapes.
struct GxDraw {
    GxShape shape = GxShape::Triangles;
    GxVertices vertices = GxVertices::Plain;
    bool opaque_colours = true;  // no vertex colour is see-through
    GxRows rows;  // of the matrices that it uses
    // In the lists. If they are kept, the first vertex does not matter, and the index is one of the kept.
    std::size_t first_vertex = 0, first_index = 0;
    std::size_t index_count = 0;
    float reach = 0;  // if they are kept: none is farther than this from the origin of the model
    std::array<float, 3> lowest{}, highest{};  // and all are in this box
};

// The settings, as the chip keeps them. The meaning of each number is in Dolphin's and YAGCD's
// public documentation; the names here say what we use them for.
struct GxState {
    std::array<std::uint32_t, 256> cp{};   // how vertices are laid out in memory
    std::array<std::uint32_t, 256> bp{};   // pixels: textures, colour stages, blending, copies
    std::array<std::uint32_t, 0x1100> xf{};  // matrices, lights, projection
    // The colour stages' registers share numbers with their constants, so they are kept apart.
    std::array<std::array<std::int32_t, 4>, 4> tev_colour{};
    std::array<std::array<std::int32_t, 4>, 4> tev_constant{};

    // Each grows when something in its part changes, so that nobody has to compare it all.
    std::uint32_t matrices_version = 1;   // xf up to 0x3FF
    std::uint32_t normals_version = 1;    // xf from 0x400
    std::uint32_t finals_version = 1;     // xf from 0x500 to 0x5FF. These also count as the next one
    std::uint32_t transform_version = 1;  // the rest of xf
    std::uint32_t pixels_version = 1;     // bp

    [[nodiscard]] float xf_float(std::size_t at) const { return std::bit_cast<float>(xf[at]); }
};

// How the chip is told to read one vertex: the registers that say it, unpacked.
struct GxLayout {
    bool ready = false;  // whether the rest is up to date
    std::size_t size = 0;  // bytes in the stream for each vertex
    unsigned matrices = 0;  // one bit each: position, then the eight texture coordinates
    unsigned position = 0, normal = 0, colour[2]{}, uv[8]{};
    unsigned position_count = 0, position_type = 0, position_shift = 0;
    unsigned normal_count = 0, normal_type = 0;
    bool normal_index3 = false;
    bool wide = false;  // more than one texture coordinate
    unsigned colour_type[2]{};
    unsigned uv_count[8]{}, uv_type[8]{}, uv_shift[8]{};
};

class GxListener {
public:
    virtual ~GxListener() = default;
    // Everything to draw is added here. The listener takes it away when it is done with it.
    GxShapes shapes;
    virtual void draw(const GxState& state, const GxDraw& draw) = 0;
    // The picture drawn so far is copied to memory, and maybe cleared.
    virtual void copy(const GxState& state) = 0;
};

class GxCommands {
public:
    // `memory` returns the bytes at a physical address, or as many as there are.
    using Memory = std::function<std::span<const std::uint8_t>(std::uint32_t address)>;
    GxCommands(Memory memory, GxListener& listener);

    // Runs the next part of the stream. It may end in the middle of a command.
    void read(std::span<const std::uint8_t> stream);

    [[nodiscard]] const GxState& state() const { return state_; }

private:
    // Runs as many commands as there are, and returns how many bytes they take.
    std::size_t run(std::span<const std::uint8_t> list);
    // Returns how many bytes the first command takes, or 0 if it is not complete.
    std::size_t step(std::span<const std::uint8_t> in);
    void set_xf(std::size_t at, std::uint32_t value);
    void set_cp(std::uint8_t reg, std::uint32_t value);
    void set_bp(std::uint32_t value);
    const GxLayout& layout(unsigned format);
    // What is worth knowing about some vertices.
    struct About {
        bool opaque_colours = true;
        GxRows rows;  // of the matrices that each one chooses
    };
    // Reads vertices to a place for them.
    template <typename Vertex>
    About read_vertices(const GxLayout& layout, std::span<const std::uint8_t> in, std::size_t count, Vertex* to);
    // Tells the listener about shapes that have just been added.
    void draw(const About& vertices);
    // Both add to the listener's shapes.
    void draw_shape(const GxLayout& layout, std::uint8_t command, std::span<const std::uint8_t> in, std::uint32_t count);
    // Draws a list with vertices that are kept, if it is of those that do not change.
    bool draw_kept(std::uint32_t address, std::span<const std::uint8_t> list);

    // The game's models are lists of commands that it made once, and most never change. The first
    // times, a list is read like any others. Then its vertices are kept in the graphics card, and
    // only the indices that join them are needed each time.
    struct ListKey {  // everything that says what a list means, besides what is in memory
        std::uint32_t address = 0, size = 0;
        std::array<std::uint32_t, 7> settings{};
        std::array<std::uint32_t, 12> arrays{}, steps{};  // 0 for those that it does not use
        bool operator==(const ListKey&) const = default;
    };
    struct ListHash {
        std::size_t operator()(const ListKey& key) const;
    };
    struct KeptList {
        enum { New, Seen, Ready, Useless } state = New;
        std::uint64_t hash = 0;  // of the list, and of the parts of the arrays that it uses
        struct Part {
            std::uint32_t address, size;
        };
        std::vector<Part> parts;
        std::size_t first_index = 0, index_count = 0;  // of those that are kept
        About about;
        float reach = 0;
        std::array<float, 3> lowest{}, highest{};
        unsigned changes = 0;  // times that the game wrote something else there
    };
    [[nodiscard]] ListKey key_of(std::uint32_t address, std::uint32_t size, const GxLayout& layout, unsigned format) const;
    [[nodiscard]] std::uint64_t hash_of(std::span<const std::uint8_t> list, const KeptList& kept) const;
    // Returns false if there is something in the list that cannot be kept.
    bool keep(std::span<const std::uint8_t> list, const GxLayout& layout, KeptList& kept);

    // The elements of an array that some vertices use.
    struct Used {
        std::uint32_t first = 0xFFFFFFFF, last = 0;
        std::size_t size = 0;
    };

    Memory memory_;
    GxListener& listener_;
    GxState state_;
    GxDraw draw_;
    std::array<GxLayout, 8> layouts_;
    std::unordered_map<ListKey, KeptList, ListHash> kept_lists_;
    std::array<Used, 12>* used_ = nullptr;  // where to write it down, if someone wants to know
    std::vector<std::uint8_t> incomplete_;  // the start of a command, at the end of the stream
};

}  // namespace purple
