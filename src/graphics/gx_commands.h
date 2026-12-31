#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace ember {

// The console's graphics chip, "GX", takes a stream of bytes: settings and shapes. This reads it.
// It knows nothing about how things are drawn; GxRenderer does that.
struct GxVertex {
    std::array<float, 3> position{};
    std::array<float, 3> normal{};
    std::array<std::array<std::uint8_t, 4>, 2> colour{{{255, 255, 255, 255}, {255, 255, 255, 255}}};
    std::array<std::array<float, 2>, 8> uv{};
    // Which matrix moves the position, and which each texture coordinate.
    std::array<std::uint8_t, 12> matrices{};
};

enum class GxShape { Triangles, Lines };

struct GxDraw {
    GxShape shape = GxShape::Triangles;
    std::vector<GxVertex> vertices;
    std::vector<std::uint32_t> indices;
    bool opaque_colours = true;  // no vertex colour is see-through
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
    unsigned colour_type[2]{};
    unsigned uv_count[8]{}, uv_type[8]{}, uv_shift[8]{};
};

class GxListener {
public:
    virtual ~GxListener() = default;
    virtual void draw(const GxState& state, const GxDraw& draw) = 0;
    // The picture drawn so far is copied to memory, and maybe cleared.
    virtual void copy(const GxState& state) = 0;
};

class GxCommands {
public:
    // `memory` returns the bytes at a physical address, or as many as there are.
    using Memory = std::function<std::span<const std::uint8_t>(std::uint32_t address)>;
    GxCommands(Memory memory, GxListener& listener);

    // Adds to the stream. Commands run as soon as they are complete.
    void write(std::uint32_t size, std::uint32_t value);
    void run(std::span<const std::uint8_t> list);

    [[nodiscard]] const GxState& state() const { return state_; }

private:
    // Returns how many bytes the first command takes, or 0 if it is not complete.
    std::size_t step(std::span<const std::uint8_t> in);
    void set_xf(std::size_t at, std::uint32_t value);
    void set_cp(std::uint8_t reg, std::uint32_t value);
    void set_bp(std::uint32_t value);
    const GxLayout& layout(unsigned format);
    void read_vertices(const GxLayout& layout, std::span<const std::uint8_t> in, std::size_t count);
    void draw_shape(std::uint8_t command, std::uint32_t count);

    Memory memory_;
    GxListener& listener_;
    GxState state_;
    GxDraw draw_;  // kept to reuse its memory
    std::array<GxLayout, 8> layouts_;
    std::vector<std::uint8_t> waiting_;  // only the first `filled_` bytes count
    std::size_t filled_ = 0;
    std::size_t needed_ = 1;  // no point in looking again before there are this many bytes
};

}  // namespace ember
