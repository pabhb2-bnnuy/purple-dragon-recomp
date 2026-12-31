#include "bytes.h"
#include "check.h"
#include "formats/byte_source.h"
#include "formats/material.h"
#include "formats/model.h"
#include "formats/texture.h"

using namespace purple;

namespace {

using Pixel = std::vector<int>;

Pixel pixel(const Image& image, std::size_t x, std::size_t y) {
    const auto at = image.rgba.begin() + static_cast<std::ptrdiff_t>((y * image.width + x) * 4);
    return {at, at + 4};
}

Bytes texture_header(std::uint32_t format, std::uint32_t width, std::uint32_t height, std::size_t size) {
    Bytes b(0x20 + size);
    put_be(b, 0, format);
    put_be(b, 4, width);
    put_be(b, 8, height);
    return b;
}

void test_cmpr() {
    auto file = texture_header(2, 8, 8, 32);
    // Top left block: red and blue, four colours. Pixels 0 to 3 of the first row use each one.
    put_be16(file, 0x20, 0xF800);
    put_be16(file, 0x22, 0x001F);
    file[0x24] = 0b00'01'10'11;
    // Top right block: the same two the other way round, so the last colour is transparent.
    put_be16(file, 0x28, 0x001F);
    put_be16(file, 0x2A, 0xF800);
    file[0x2C] = 0b00'01'10'11;
    // Bottom left block: solid green.
    put_be16(file, 0x30, 0x07E0);

    const Image image = decode_texture(file);
    CHECK(image.width == 8 && image.height == 8);
    CHECK((pixel(image, 0, 0) == Pixel{255, 0, 0, 255}));
    CHECK((pixel(image, 1, 0) == Pixel{0, 0, 255, 255}));
    CHECK((pixel(image, 2, 0) == Pixel{159, 0, 95, 255}));
    CHECK((pixel(image, 3, 0) == Pixel{95, 0, 159, 255}));
    CHECK((pixel(image, 4, 0) == Pixel{0, 0, 255, 255}));
    CHECK((pixel(image, 6, 0) == Pixel{127, 0, 127, 255}));
    CHECK((pixel(image, 7, 0) == Pixel{127, 0, 127, 0}));
    CHECK((pixel(image, 0, 4) == Pixel{0, 255, 0, 255}));
}

void test_rgb5a3() {
    auto file = texture_header(0, 5, 4, 64);  // two tiles, the second mostly outside
    put_be16(file, 0x20, 0xFC00);             // opaque red
    put_be16(file, 0x22, 0x30F0);             // 3 of 7 alpha, green
    put_be16(file, 0x40, 0x801F);             // opaque blue, start of the second tile
    const Image image = decode_texture(file);
    CHECK((pixel(image, 0, 0) == Pixel{255, 0, 0, 255}));
    CHECK((pixel(image, 1, 0) == Pixel{0, 255, 0, 109}));
    CHECK((pixel(image, 4, 0) == Pixel{0, 0, 255, 255}));
    CHECK(image.rgba.size() == 5 * 4 * 4);
}

void test_bad_textures() {
    CHECK_THROWS(decode_texture(Bytes(8)), FormatError);
    CHECK_THROWS(decode_texture(texture_header(2, 16, 16, 32)), FormatError);
    CHECK_THROWS(decode_texture(texture_header(9, 8, 8, 32)), FormatError);
    CHECK_THROWS(decode_texture(texture_header(2, 0xFFFFFFFF, 8, 32)), FormatError);
}

void test_material() {
    const Material plain = parse_material("rock", Bytes(0x1E8));
    CHECK(plain.texture == "rock");
    CHECK(plain.blend == Blend::Alpha && plain.cull == Cull::Back && plain.depth_write);

    Bytes file(0x1E8);
    put_le(file, 0x24, 1);
    put_le(file, 0x2C, std::bit_cast<std::uint32_t>(0.5f));
    put(file, 0xE8, "shiny");
    file[0xE2] = 1;  // present, but its bit is not set, so it must be ignored
    put_le(file, 0x1E0, 1u << 1 | 1u << 7 | 1u << 8 | 1u << 11 | 1u << 15);
    const Material glow = parse_material("rock", file);
    CHECK(glow.texture == "shiny");
    CHECK(glow.blend == Blend::Add);
    CHECK(glow.alpha_cutoff == 0.5f);
    CHECK(glow.cull == Cull::None);
    CHECK(!glow.depth_write && glow.depth_test && !glow.clamp_u);

    CHECK_THROWS(parse_material("rock", Bytes(10)), FormatError);
}

// One part with bones, one material and one strip of four vertices.
Bytes make_mdl() {
    Bytes b(0x100);
    put(b, 0, "MDL3");
    put_be16(b, 0x04, 1);
    put_be16(b, 0x06, 1);
    put_be_float(b, 0x40, 2.0f);
    put_be(b, 0x50, 0x70);
    put_be(b, 0x54, 0xB0);
    put_be(b, 0x68, 0xB4);
    put_be(b, 0x70 + 0x30, 0xC0);
    b[0x70 + 0x38] = 2;
    put_be16(b, 0x70 + 0x3A, 0xFFFF);
    put_be(b, 0xB0, 0xC8);
    put_be(b, 0xB4, 0x20);
    put(b, 0xC0, "body");
    put(b, 0xC8, "skin");
    return b;
}

Bytes make_mdg() {
    Bytes b(0x200);
    put(b, 0, "MDG3");
    const std::size_t mesh = 0x20, strip = mesh + 0x20;
    put_be16(b, mesh + 6, 1);
    put_be(b, mesh + 0x10, 0x40);  // colours start this far after the strips do
    put_be(b, mesh + 0x14, 0x20);
    put_be(b, mesh + 0x18, 0x60);
    b[strip] = 0x98;
    put_be16(b, strip + 1, 4);
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t v = strip + 3 + 9 * i;
        put_be16(b, v, static_cast<unsigned>(i));
        b[v + 3] = 0xC0;  // normal pointing down
        put_be16(b, v + 5, 1);
        put_be16(b, v + 7, 2);
        put_be_float(b, strip + 0x60 + 20 * i, static_cast<float>(i));
    }
    b[strip + 0x40 + 4] = 200;                   // colour 1
    b[strip + 0x60 + 20 + 12] = 7;               // bones of vertex 1
    b[strip + 0x60 + 20 + 13] = 8;
    b[strip + 0x60 + 20 + 14] = 100;
    put_be16(b, strip + 0xC0 + 8, 0x1000);       // uv 2 = (1, -0.5)
    put_be16(b, strip + 0xC0 + 10, 0xF800);
    return b;
}

void test_model() {
    const Model model = parse_model(make_mdl(), make_mdg());
    CHECK(model.bounds_size[0] == 2.0f);
    CHECK(model.parts.size() == 1 && model.parts[0].name == "body" && model.parts[0].bone == -1);
    CHECK(model.materials == std::vector<std::string>{"skin"});
    CHECK(model.meshes.size() == 1);
    const ModelMesh& mesh = model.meshes.at(0);
    CHECK(mesh.vertices.size() == 4);
    CHECK((mesh.indices == std::vector<std::uint32_t>{0, 1, 2, 2, 1, 3}));
    const ModelVertex& vertex = mesh.vertices.at(1);
    CHECK((vertex.position == Float3{1, 0, 0}));
    CHECK((vertex.normal == Float3{0, -1, 0}));
    CHECK(vertex.colour[0] == 200);
    CHECK((vertex.uv == std::array<float, 2>{1.0f, -0.5f}));
    CHECK(vertex.bones[0] == 7 && vertex.bones[1] == 8 && vertex.weight == 100);
}

void test_bad_models() {
    CHECK_THROWS(parse_model(Bytes(0x100), make_mdg()), FormatError);
    CHECK_THROWS(parse_model(make_mdl(), Bytes(4)), FormatError);
    auto mdl = make_mdl();
    put_be(mdl, 0xB4, 0xFFFFFFF0);  // mesh outside the file
    CHECK_THROWS(parse_model(mdl, make_mdg()), FormatError);
    mdl = make_mdl();
    put_be16(mdl, 0x04, 0xFFFF);  // -1 parts
    CHECK_THROWS(parse_model(mdl, make_mdg()), FormatError);
    auto mdg = make_mdg();
    mdg[0x40] = 0x90;  // not a strip
    CHECK_THROWS(parse_model(make_mdl(), mdg), FormatError);
    mdg = make_mdg();
    put_be16(mdg, 0x43, 0xFFFF);  // vertex outside the file
    CHECK_THROWS(parse_model(make_mdl(), mdg), FormatError);
}

}  // namespace

int main() {
    test_cmpr();
    test_rgb5a3();
    test_bad_textures();
    test_material();
    test_model();
    test_bad_models();
    return check::finish();
}
