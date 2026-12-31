#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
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

// Shapes, one after another. Each index is a place in one of the two lists of vertices.
struct GxShapes {
    GxList<GxVertex> vertices;
    GxList<GxWideVertex> wide_vertices;
    GxList<std::uint32_t> indices;
};

enum class GxShape { Triangles, Lines };

// The last thing added to the shapes.
struct GxDraw {
    GxShape shape = GxShape::Triangles;
    bool wide = false;
    bool opaque_colours = true;  // no vertex colour is see-through
    std::size_t first_vertex = 0, first_index = 0;
    std::size_t index_count = 0;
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
    std::uint32_t matrices_version = 1;   // xf up to 0x5FF
    std::uint32_t transform_version = 1;  // the rest of xf
    std::uint32_t pixels_version = 1;     // bp

    [[nodiscard]] float xf_float(std::size_t at) const;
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
    // Both add to the listener's shapes.
    void read_vertices(const GxLayout& layout, std::span<const std::uint8_t> in, std::size_t count);
    void draw_shape(std::uint8_t command, std::uint32_t count);

    Memory memory_;
    GxListener& listener_;
    GxState state_;
    GxDraw draw_;
    std::array<GxLayout, 8> layouts_;
    std::vector<std::uint8_t> incomplete_;  // the start of a command, at the end of the stream
};

}  // namespace purple
