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

using namespace ember;

namespace {

class Recorder final : public GxListener {
public:
    void draw(const GxState&, const GxDraw& draw) override { draws.push_back(draw); }
    void copy(const GxState& state) override { copies.push_back(state.bp[0x4B]); }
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

    void cp(std::uint32_t reg, std::uint32_t value) {
        commands.write(1, 0x08);
        commands.write(1, reg);
        commands.write(4, value);
    }
    void bp(std::uint32_t reg, std::uint32_t value) {
        commands.write(1, 0x61);
        commands.write(4, reg << 24 | value);
    }
    void number(float value) { commands.write(4, std::bit_cast<std::uint32_t>(value)); }
};

void test_shape_in_the_stream() {
    Chip chip;
    chip.cp(0x50, 1u << 9 | 1u << 13);          // a position and a colour, both in the stream
    chip.cp(0x70, 1u | 4u << 1 | 5u << 14);  // three floats; four bytes
    chip.commands.write(1, 0x80);            // a square
    chip.commands.write(2, 4);
    for (int i = 0; i < 4; ++i) {
        CHECK(chip.seen.draws.empty());
        chip.number(static_cast<float>(i));
        chip.number(-2.5f);
        chip.number(7);
        chip.commands.write(4, 0x10203040);
    }
    CHECK(chip.seen.draws.size() == 1);
    if (chip.seen.draws.empty()) return;
    const GxDraw& draw = chip.seen.draws[0];
    CHECK((draw.indices == std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3}));
    CHECK((draw.vertices[3].position == std::array<float, 3>{3, -2.5f, 7}));
    CHECK((draw.vertices[1].colour[0] == std::array<std::uint8_t, 4>{0x10, 0x20, 0x30, 0x40}));
    CHECK(!draw.opaque_colours);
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
    chip.commands.write(1, 0x40);
    chip.commands.write(4, 100);
    chip.commands.write(4, static_cast<std::uint32_t>(list.size()));
    CHECK(chip.seen.draws.size() == 1);
    if (chip.seen.draws.empty()) return;
    const GxDraw& draw = chip.seen.draws[0];
    CHECK((draw.vertices[0].position == std::array<float, 3>{1.5f, -0.5f, 0}));
    CHECK((draw.indices == std::vector<std::uint32_t>{0, 1, 2, 2, 1, 3, 2, 3, 4}));
    CHECK(draw.opaque_colours);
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
        chip.commands.write(1, 0x90);
        chip.commands.write(2, 3);
        for (std::uint32_t i = 0; i < 3; ++i) {
            chip.commands.write(1, 30 + i);     // matrix
            chip.commands.write(1, position);
            for (int k = 0; k < 3; ++k) chip.commands.write(2, 2);  // a position for each direction
            chip.commands.write(2, i == 1 ? 0xF800 : 0x001F);
            chip.commands.write(4, 0x00180000 + i);
        }
    };
    triangle(1);
    CHECK(chip.seen.draws.size() == 1);
    if (chip.seen.draws.empty()) return;
    const GxVertex& vertex = chip.seen.draws[0].vertices[1];
    CHECK(vertex.matrices[0] == 31);
    CHECK((vertex.position == std::array<float, 3>{1.5f, -1, 0.25f}));
    CHECK((vertex.normal == std::array<float, 3>{1, 0, -0.5f}));
    CHECK((vertex.colour[0] == std::array<std::uint8_t, 4>{255, 0, 0, 255}));
    CHECK((vertex.colour[1] == std::array<std::uint8_t, 4>{255, 255, 255, 255}));
    CHECK((vertex.uv[0] == std::array<float, 2>{1.5f, 0.0625f}));

    // A new format has to be noticed, and what is outside memory reads as nothing.
    chip.cp(0x70, 1u | 3u << 1 | 7u << 4 | 1u << 9 | 1u << 10 | 1u << 21 | 2u << 22 | 4u << 25 | 1u << 31);
    triangle(1);
    triangle(200);
    CHECK(chip.seen.draws.size() == 3);
    if (chip.seen.draws.size() != 3) return;
    CHECK(chip.seen.draws[1].vertices[0].position[0] == 3);
    CHECK((chip.seen.draws[2].vertices[0].position == std::array<float, 3>{}));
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

    chip.commands.write(1, 0x10);  // two numbers for the matrices
    chip.commands.write(2, 1);
    chip.commands.write(2, 4);
    chip.number(1.5f);
    chip.number(2.5f);
    CHECK(chip.commands.state().xf_float(5) == 2.5f);

    CHECK_THROWS(chip.commands.write(1, 0x77), std::runtime_error);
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
}

}  // namespace

int main() {
    test_shape_in_the_stream();
    test_shape_from_arrays();
    test_mixed_attributes();
    test_settings();
    test_pictures();
    return check::finish();
}
