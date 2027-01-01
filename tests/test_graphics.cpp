// The reader of the console's drawing commands, fed by hand, and the decoder of its pictures.
#include <bit>
#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <vector>

#include "check.h"
#include "formats/byte_source.h"
#include "formats/texture.h"
#include "graphics/gx_commands.h"
#include "graphics/gx_thread.h"

using namespace purple;

namespace {

class Recorder final : public GxListener {
public:
    void draw(const GxState&, const GxDraw& draw) override { draws.push_back(draw); }
    void copy(const GxState& state) override { copies.push_back(state.bp[0x4B]); }
    [[nodiscard]] const GxVertex& vertex(std::size_t draw, std::size_t i) const {
        const std::size_t at = draws[draw].first_vertex + i;
        return draws[draw].vertices == GxVertices::Wide ? shapes.wide_vertices.data()[at] : shapes.vertices.data()[at];
    }
    // Counting from the draw's first vertex.
    [[nodiscard]] std::vector<std::size_t> indices(std::size_t draw) const {
        std::vector<std::size_t> found(draws[draw].index_count);
        for (std::size_t i = 0; i < found.size(); ++i) {
            found[i] = shapes.indices.data()[draws[draw].first_index + i] - draws[draw].first_vertex;
        }
        return found;
    }
    std::vector<GxDraw> draws;
    std::vector<std::uint32_t> copies;
};

struct Chip {
    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(256);
    Recorder seen;
    GxCommands commands{[this](std::uint32_t at) {
                            return std::span<const std::uint8_t>(memory).subspan(
                                std::min<std::size_t>(at, memory.size()));
                        },
                        seen};

    void write(std::size_t size, std::uint32_t value) {
        std::array<std::uint8_t, 4> bytes{};
        for (std::size_t i = 0; i < size; ++i) bytes[i] = static_cast<std::uint8_t>(value >> 8 * (size - 1 - i));
        commands.read(std::span(bytes).first(size));
    }
    void cp(std::uint32_t reg, std::uint32_t value) {
        write(1, 0x08);
        write(1, reg);
        write(4, value);
    }
    void bp(std::uint32_t reg, std::uint32_t value) {
        write(1, 0x61);
        write(4, reg << 24 | value);
    }
    void number(float value) { write(4, std::bit_cast<std::uint32_t>(value)); }
};

void test_shape_in_the_stream() {
    Chip chip;
    chip.cp(0x50, 1u << 9 | 1u << 13);          // a position and a colour, both in the stream
    chip.cp(0x70, 1u | 4u << 1 | 5u << 14);  // three floats; four bytes
    chip.write(1, 0x80);            // a square
    chip.write(2, 4);
    for (int i = 0; i < 4; ++i) {
        CHECK(chip.seen.draws.empty());
        chip.number(static_cast<float>(i));
        chip.number(-2.5f);
        chip.number(7);
        chip.write(4, 0x10203040);
    }
    CHECK(chip.seen.draws.size() == 1);
    if (chip.seen.draws.empty()) return;
    CHECK((chip.seen.indices(0) == std::vector<std::size_t>{0, 1, 2, 0, 2, 3}));
    CHECK((chip.seen.vertex(0, 3).position == std::array<float, 3>{3, -2.5f, 7}));
    CHECK((chip.seen.vertex(0, 1).colour[0] == std::array<std::uint8_t, 4>{0x10, 0x20, 0x30, 0x40}));
    CHECK(!chip.seen.draws[0].opaque_colours);
}

void test_shape_from_arrays() {
    Chip chip;
    // Positions as pairs of signed bytes with 4 bits after the point, 3 bytes apart, from byte 16.
    chip.memory[16 + 3 * 2] = 0x18;
    chip.memory[16 + 3 * 2 + 1] = 0xF8;
    chip.cp(0x50, 2u << 9);
    chip.cp(0x71, 1u << 1 | 4u << 4);
    chip.cp(0xA0, 16);
    chip.cp(0xB0, 3);
    // A strip of 5, from a list in memory: every triangle has to face the same way.
    const std::array<std::uint8_t, 8> list{0x99, 0, 5, 2, 2, 2, 2, 2};
    std::ranges::copy(list, chip.memory.begin() + 100);
    chip.write(1, 0x40);
    chip.write(4, 100);
    chip.write(4, static_cast<std::uint32_t>(list.size()));
    CHECK(chip.seen.draws.size() == 1);
    if (chip.seen.draws.empty()) return;
    CHECK((chip.seen.vertex(0, 0).position == std::array<float, 3>{1.5f, -0.5f, 0}));
    CHECK((chip.seen.indices(0) == std::vector<std::size_t>{0, 1, 2, 2, 1, 3, 2, 3, 4}));
    CHECK(chip.seen.draws[0].opaque_colours);

    // The next ones go behind it. Two texture coordinates need the wide vertices.
    chip.cp(0x50, 1u << 9);
    chip.cp(0x60, 1u | 1u << 2);
    chip.cp(0x70, 1u << 21 | 1u << 30);
    chip.cp(0x80, 1u);  // two coordinates, one byte each
    for (int shape = 0; shape < 2; ++shape) {
        chip.write(1, 0x90);
        chip.write(2, 3);
        for (std::uint32_t i = 0; i < 3; ++i) {
            chip.write(2, 0);
            chip.write(2, 0x0100 + i);
            chip.write(2, 0x0700 + i);
        }
    }
    CHECK(chip.seen.draws.size() == 3);
    if (chip.seen.draws.size() != 3) return;
    const GxDraw& last = chip.seen.draws[2];
    CHECK(chip.seen.draws[0].vertices == GxVertices::Plain && last.vertices == GxVertices::Wide);
    CHECK(last.first_vertex == 3 && last.first_index == 12);
    CHECK((chip.seen.indices(2) == std::vector<std::size_t>{0, 1, 2}));
    const GxWideVertex& vertex = chip.seen.shapes.wide_vertices.data()[5];
    CHECK((vertex.uv == std::array<float, 2>{1, 2}));
    CHECK((vertex.more_uv[0] == std::array<float, 2>{7, 2}));
    CHECK((vertex.more_uv[1] == std::array<float, 2>{}));
}

// A list that is drawn again and again is kept, until the game changes something in it.
void test_kept_list() {
    Chip chip;
    chip.cp(0x50, 2u << 9);
    chip.cp(0x71, 1u << 1);  // positions of two signed bytes, from byte 16
    chip.cp(0xA0, 16);
    chip.cp(0xB0, 2);
    const std::array<std::uint8_t, 13> list{0x91, 0, 3, 1, 2, 3, 0, 0x99, 0, 3, 3, 2, 4};
    std::ranges::copy(list, chip.memory.begin() + 100);
    chip.memory[16 + 2 * 2] = 5;
    const auto draw = [&] {
        chip.write(1, 0x40);
        chip.write(4, 100);
        chip.write(4, static_cast<std::uint32_t>(list.size()));
        return chip.seen.draws.back();
    };
    GxShapes& shapes = chip.seen.shapes;
    const auto x = [&](const GxDraw& of, std::size_t i) {
        if (of.vertices != GxVertices::Kept) return shapes.vertices.data()[shapes.indices.data()[of.first_index + i]].position[0];
        const std::size_t vertex = shapes.kept_indices.data()[of.first_index + i - shapes.kept_indices_before];
        return shapes.kept.data()[vertex - shapes.kept_before].position[0];
    };
    CHECK(draw().vertices == GxVertices::Plain);
    CHECK(chip.seen.draws.size() == 2 && shapes.kept.size() == 0);
    // From the second time, both of its shapes are one.
    GxDraw kept = draw();
    CHECK(chip.seen.draws.size() == 3 && kept.vertices == GxVertices::Kept);
    CHECK(kept.index_count == 6 && shapes.kept.size() == 6);
    CHECK(x(kept, 1) == 5 && x(kept, 4) == 5 && x(kept, 0) == 0);
    kept = draw();
    CHECK(chip.seen.draws.size() == 4 && shapes.kept.size() == 6 && x(kept, 1) == 5);

    // The next picture. What is behind the elements that it uses does not matter.
    shapes.kept.shorten(0);
    shapes.kept_indices.shorten(0);
    shapes.kept_before = shapes.kept_indices_before = 6;
    chip.memory[16 + 5 * 2] = 9;
    draw();
    CHECK(shapes.kept.size() == 0);
    chip.memory[16 + 2 * 2] = 7;
    kept = draw();
    CHECK(kept.vertices == GxVertices::Kept && shapes.kept.size() == 6 && x(kept, 1) == 7);
    // If it changes all the time, it is read like any others.
    for (std::uint8_t i = 0; i < 5; ++i) {
        chip.memory[16 + 2 * 2] = static_cast<std::uint8_t>(20 + i);
        CHECK(x(draw(), 1) == static_cast<float>(20 + i));
    }
    CHECK(draw().vertices == GxVertices::Plain);
}

// All kinds of attributes at once, each from a different place.
void test_mixed_attributes() {
    Chip chip;
    const auto put = [&](std::size_t at, std::initializer_list<int> values) {
        for (const int value : values) chip.memory[at++] = static_cast<std::uint8_t>(value);
    };
    put(32 + 6, {0x01, 0x80, 0xFF, 0x00, 0x00, 0x40});  // position 1: halves with 8 bits after the point
    put(128 + 9 * 2, {64, 0, -32});                     // normal 2
    chip.cp(0x50, 1u | 2u << 9 | 3u << 11 | 1u << 13);
    chip.cp(0x60, 1);
    chip.cp(0x70, 1u | 3u << 1 | 8u << 4 | 1u << 9 | 1u << 10 | 1u << 21 | 2u << 22 | 4u << 25 | 1u << 31);
    chip.cp(0xA0, 32);
    chip.cp(0xB0, 6);
    chip.cp(0xA1, 128);
    chip.cp(0xB1, 9);
    const auto triangle = [&](std::uint32_t position) {
        chip.write(1, 0x90);
        chip.write(2, 3);
        for (std::uint32_t i = 0; i < 3; ++i) {
            chip.write(1, 30 + i);     // matrix
            chip.write(1, position);
            for (int k = 0; k < 3; ++k) chip.write(2, 2);  // a position for each direction
            chip.write(2, i == 1 ? 0xF800 : 0x001F);
            chip.write(4, 0x00180000 + i);
        }
    };
    triangle(1);
    CHECK(chip.seen.draws.size() == 1);
    if (chip.seen.draws.empty()) return;
    const GxVertex& vertex = chip.seen.vertex(0, 1);
    CHECK(vertex.matrices[0] == 31);
    CHECK((vertex.position == std::array<float, 3>{1.5f, -1, 0.25f}));
    CHECK((vertex.normal == std::array<float, 3>{1, 0, -0.5f}));
    CHECK((vertex.colour[0] == std::array<std::uint8_t, 4>{255, 0, 0, 255}));
    CHECK((vertex.colour[1] == std::array<std::uint8_t, 4>{255, 255, 255, 255}));
    CHECK((vertex.uv == std::array<float, 2>{1.5f, 0.0625f}));

    // A new format has to be noticed, and what is outside memory reads as nothing.
    chip.cp(0x70, 1u | 3u << 1 | 7u << 4 | 1u << 9 | 1u << 10 | 1u << 21 | 2u << 22 | 4u << 25 | 1u << 31);
    triangle(1);
    triangle(200);
    CHECK(chip.seen.draws.size() == 3);
    if (chip.seen.draws.size() != 3) return;
    CHECK(chip.seen.vertex(1, 0).position[0] == 3);
    CHECK((chip.seen.vertex(2, 0).position == std::array<float, 3>{}));
}

// The same stream, read by another thread. It is cut anywhere, also in the middle of a command.
void test_thread() {
    Chip chip;
    std::vector<std::uint8_t> stream;
    for (int i = 0; i < 1000; ++i) {
        stream.insert(stream.end(), {0x61, 0x4B, 0, static_cast<std::uint8_t>(i >> 8), static_cast<std::uint8_t>(i),
                                     0x61, 0x52, 0, 0, 0});
    }
    GxThread drawing(chip.commands);
    for (std::size_t at = 0; at < stream.size(); at += 7) {
        drawing.send(std::span(stream).subspan(at, std::min<std::size_t>(7, stream.size() - at)));
        if (at % 700 == 0) {
            drawing.finish();
            CHECK(chip.seen.copies.size() == (at + 7) / 10);
        }
    }
    drawing.finish();
    CHECK(chip.seen.copies.size() == 1000);
    CHECK(chip.seen.copies.back() == 999);

    // What goes wrong there comes out here, once.
    const std::array<std::uint8_t, 1> wrong{0x77};
    drawing.send(wrong);
    CHECK_THROWS(drawing.finish(), std::runtime_error);
    drawing.finish();
}

void test_settings() {
    Chip chip;
    const auto version = chip.commands.state().pixels_version;
    chip.bp(0x41, 0x123456);
    CHECK(chip.commands.state().bp[0x41] == 0x123456);
    CHECK(chip.commands.state().pixels_version != version);
    const auto same = chip.commands.state().pixels_version;
    chip.bp(0x41, 0x123456);
    CHECK(chip.commands.state().pixels_version == same);
    chip.bp(0xFE, 0x0000FF);  // the next one only changes these bits
    chip.bp(0x41, 0xABCDEF);
    CHECK(chip.commands.state().bp[0x41] == 0x1234EF);

    chip.bp(0xE2, 0x7FF | 0x7Fu << 12);  // red -1 and alpha 127
    chip.bp(0xE3, 0x800000 | 5 | 6u << 12);
    CHECK((chip.commands.state().tev_colour[1] == std::array<std::int32_t, 4>{-1, 0, 0, 127}));
    CHECK((chip.commands.state().tev_constant[1] == std::array<std::int32_t, 4>{0, 6, 5, 0}));

    chip.bp(0x4B, 77);
    CHECK(chip.seen.copies.empty());
    chip.bp(0x52, 0);
    CHECK((chip.seen.copies == std::vector<std::uint32_t>{77}));

    chip.write(1, 0x10);  // two numbers for the matrices
    chip.write(2, 1);
    chip.write(2, 4);
    chip.number(1.5f);
    chip.number(2.5f);
    CHECK(chip.commands.state().xf_float(5) == 2.5f);

    CHECK_THROWS(chip.write(1, 0x77), std::runtime_error);
}

void test_pictures() {
    // Sizes are rounded up to whole tiles.
    CHECK(pixels_size(PixelFormat::I4, 9, 1) == 64);
    CHECK(pixels_size(PixelFormat::I8, 8, 5) == 64);
    CHECK(pixels_size(PixelFormat::Rgba8, 4, 4) == 64);

    std::vector<std::uint8_t> data(32);
    data[0] = 0xF1;
    Image image = decode_pixels(PixelFormat::I4, 8, 8, data);
    CHECK(image.rgba[0] == 255 && image.rgba[3] == 255 && image.rgba[4] == 0x11);

    data = std::vector<std::uint8_t>(64);
    data[2] = 9;  // the second pixel: alpha and red, and green and blue half a tile later
    data[3] = 1;
    data[34] = 2;
    data[35] = 3;
    image = decode_pixels(PixelFormat::Rgba8, 4, 4, data);
    CHECK(image.rgba[4] == 1 && image.rgba[5] == 2 && image.rgba[6] == 3 && image.rgba[7] == 9);

    CHECK_THROWS(decode_pixels(PixelFormat::Rgba8, 8, 4, data), FormatError);

    // An image that ends in the middle of a block, in both directions: 9 x 5, in blocks of 8 x 4.
    data.assign(pixels_size(PixelFormat::I8, 9, 5), 0);
    CHECK(data.size() == 4 * 32);
    data[32] = 11;      // the first of the second block
    data[2 * 32] = 22;  // and of the third, which is below
    data[3 * 32] = 33;
    image = decode_pixels(PixelFormat::I8, 9, 5, data);
    CHECK(image.rgba.size() == 9 * 5 * 4);
    CHECK(image.rgba[8 * 4] == 11);
    CHECK(image.rgba[4 * 9 * 4] == 22);
    CHECK(image.rgba[(4 * 9 + 8) * 4 + 3] == 33);
}

}  // namespace

int main() {
    test_shape_in_the_stream();
    test_shape_from_arrays();
    test_kept_list();
    test_mixed_attributes();
    test_thread();
    test_settings();
    test_pictures();
    return check::finish();
}
