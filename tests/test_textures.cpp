#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

#include "check.h"
#include "core/hash_bytes.h"
#include "textures/bc7.h"
#include "textures/enlarge.h"
#include "textures/texture_pack.h"

using namespace purple;

namespace {

using Rgba = std::array<std::uint8_t, 4>;

template <class Draw>
Image draw(std::uint32_t width, std::uint32_t height, const Draw& colour) {
    Image image{width, height, {}};
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const Rgba c = colour(static_cast<int>(x), static_cast<int>(y));
            image.rgba.insert(image.rgba.end(), c.begin(), c.end());
        }
    }
    return image;
}

std::uint8_t byte(double value) { return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0l, 255l)); }

// Reads the way of BC7 that we write, as its specification says.
std::array<Rgba, 16> unpack(const std::uint8_t* block) {
    constexpr std::array<int, 16> kWeights{0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
    int at = 0;
    const auto read = [&](int count) {
        int value = 0;
        for (int i = 0; i < count; ++i, ++at) value |= (block[at / 8] >> at % 8 & 1) << i;
        return value;
    };
    CHECK(read(7) == 64);
    std::array<std::array<int, 4>, 2> ends{};
    for (std::size_t i = 0; i < 4; ++i) {
        for (auto& end : ends) end[i] = read(7) << 1;
    }
    for (auto& end : ends) {
        const int shared = read(1);
        for (int& value : end) value |= shared;
    }
    std::array<Rgba, 16> out{};
    for (std::size_t p = 0; p < 16; ++p) {
        const int weight = kWeights[static_cast<std::size_t>(read(p == 0 ? 3 : 4))];
        for (std::size_t i = 0; i < 4; ++i) {
            out[p][i] = static_cast<std::uint8_t>((ends[0][i] * (64 - weight) + ends[1][i] * weight + 32) >> 6);
        }
    }
    return out;
}

double worst_error(const Image& image) {
    const std::vector<std::uint8_t> blocks = pack_bc7(image);
    int worst = 0;
    for (std::size_t y = 0; y < image.height; ++y) {
        for (std::size_t x = 0; x < image.width; ++x) {
            const auto block = unpack(&blocks[(y / 4 * (image.width / 4) + x / 4) * 16]);
            for (std::size_t i = 0; i < 4; ++i) {
                worst = std::max(worst, std::abs(block[y % 4 * 4 + x % 4][i] - image.rgba[(y * image.width + x) * 4 + i]));
            }
        }
    }
    return worst;
}

void test_bc7() {
    CHECK(worst_error(draw(16, 8, [](int, int) { return Rgba{200, 30, 90, 255}; })) <= 1);
    CHECK(worst_error(draw(32, 32, [](int x, int y) { return Rgba{byte(x * 8), byte(x * 4 + y), byte(255 - x * 6), 255}; })) <= 4);
    CHECK(worst_error(draw(16, 16, [](int x, int y) { return Rgba{255, 255, 255, byte((x + y) * 8)}; })) <= 3);
    // What is opaque has to stay so.
    const Image noise = draw(64, 64, [](int x, int y) { return Rgba{byte(x * 37 % 256), byte(y * 91 % 256), byte(x * y % 256), 255}; });
    const std::vector<std::uint8_t> blocks = pack_bc7(noise);
    for (std::size_t i = 0; i < std::size_t{64} * 64; i += 16) {
        for (const Rgba& c : unpack(&blocks[i])) CHECK(c[3] == 255);
    }
    CHECK(bc7_levels(64, 64) == 5 && blocks.size() == 64 * 64 + 32 * 32 + 16 * 16 + 8 * 8 + 4 * 4);
    CHECK(bc7_levels(256, 32) == 4);
    CHECK(pack_bc7(draw(256, 32, [](int, int) { return Rgba{}; })).size() == 256 * 32 + 128 * 16 + 64 * 8 + 32 * 4);
}

// As the model would make it, if it only repeated points.
Image repeat(const Image& image) {
    return draw(image.width * kLarger, image.height * kLarger, [&](int x, int y) {
        const auto scale = static_cast<int>(kLarger);
        const std::size_t at = (static_cast<std::size_t>(y / scale) * image.width + static_cast<std::size_t>(x / scale)) * 4;
        return Rgba{image.rgba[at], image.rgba[at + 1], image.rgba[at + 2], image.rgba[at + 3]};
    });
}

Rgba point(const Image& image, std::uint32_t x, std::uint32_t y) {
    const std::size_t at = (std::size_t{y} * image.width + x) * 4;
    return {image.rgba[at], image.rgba[at + 1], image.rgba[at + 2], image.rgba[at + 3]};
}

void test_margins() {
    // Goes on across, but not from top to bottom.
    const Image waves = draw(32, 32, [](int x, int y) {
        return Rgba{byte(128 + 100 * std::sin(x * 6.2831853 / 32)), byte(y * 8), 0, 255};
    });
    const Image margin = prepare_to_enlarge(waves).colours;
    CHECK(margin.width == 64 && margin.height == 64);
    CHECK(point(margin, 15, 20) == point(waves, 31, 4));  // the other side
    CHECK(point(margin, 48, 20) == point(waves, 0, 4));
    CHECK(point(margin, 20, 15) == point(waves, 4, 0));  // the same side
    CHECK(point(margin, 20, 48) == point(waves, 4, 31));
}

void test_enlarging() {
    const Image plain = draw(16, 8, [](int x, int y) { return Rgba{byte(x * 10), byte(y * 20), 77, 255}; });
    ToEnlarge parts = prepare_to_enlarge(plain);
    CHECK(!parts.alpha);
    Image made = repeat(parts.colours);
    // The model changes the colours a little. We do not want that.
    for (std::uint8_t& value : made.rgba) value = static_cast<std::uint8_t>(std::min(value + 9, 255));
    const Image large = finish_enlarging(plain, made, nullptr);
    CHECK(large.width == 64 && large.height == 32);
    int worst = 0;
    const Image wanted = repeat(plain);
    for (std::size_t i = 0; i < wanted.rgba.size(); ++i) worst = std::max(worst, std::abs(wanted.rgba[i] - large.rgba[i]));
    CHECK(worst <= 2);
    CHECK_THROWS(finish_enlarging(plain, plain, nullptr), std::runtime_error);

    // What is not seen takes the colour of what is, and yes or no needs nothing from the model.
    const Image leaf = draw(16, 16, [](int x, int) { return x < 8 ? Rgba{40, 200, 40, 255} : Rgba{0, 0, 0, 0}; });
    parts = prepare_to_enlarge(leaf);
    CHECK(!parts.alpha);
    CHECK((point(parts.colours, 16 + 12, 20) == Rgba{40, 200, 40, 255}));
    const Image large_leaf = finish_enlarging(leaf, repeat(parts.colours), nullptr);
    CHECK(point(large_leaf, 16, 16)[3] == 255 && point(large_leaf, 48, 16)[3] == 0);

    const Image glass = draw(16, 16, [](int x, int) { return Rgba{255, 255, 255, byte(x * 17)}; });
    parts = prepare_to_enlarge(glass);
    CHECK(parts.alpha.has_value());
    CHECK_THROWS(finish_enlarging(glass, repeat(parts.colours), nullptr), std::runtime_error);
    const Image large_alpha = repeat(*parts.alpha);
    CHECK(std::abs(point(finish_enlarging(glass, repeat(parts.colours), &large_alpha), 34, 20)[3] - 8 * 17) <= 2);
}

void test_pack() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "purple_test_textures.bin";
    std::filesystem::remove(path);
    const LargeTexture first{16, 16, std::vector<std::uint8_t>(256 + 64 + 16, 3)}, second{32, 16, std::vector<std::uint8_t>(512 + 128 + 32, 9)};
    {
        TexturePack pack(path);
        CHECK(!pack.has_any() && pack.can_grow());
        CHECK(pack.add({1, 4, 4}, first) && pack.add({2, 8, 4}, second));
        CHECK(pack.read({1, 4, 4})->blocks == first.blocks);
#ifdef _MSC_VER
        TexturePack other(path);  // only one of them can write
        CHECK(!other.can_grow() && other.has({2, 8, 4}) && !other.add({3, 4, 4}, first));
#endif
    }
    {
        TexturePack pack(path);
        CHECK(pack.has({2, 8, 4}) && !pack.has({2, 4, 4}) && !pack.read({3, 4, 4}));
        const auto texture = pack.read({2, 8, 4});
        CHECK(texture && texture->width == 32 && texture->height == 16 && texture->blocks == second.blocks);
    }
    // Closed while it wrote the last one: it is written again.
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 5);
    {
        TexturePack pack(path);
        CHECK(pack.has({1, 4, 4}) && !pack.has({2, 8, 4}));
        CHECK(pack.add({2, 8, 4}, second) && pack.read({2, 8, 4})->blocks == second.blocks);
    }
    CHECK(TexturePack(path).read({2, 8, 4})->blocks == second.blocks);
    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekp(100);
        file.put(77);
    }
    CHECK(!TexturePack(path).read({1, 4, 4}));  // damaged
    {
        std::ofstream file(path, std::ios::binary);
        file << "something else";
    }
    {
        TexturePack pack(path);
        CHECK(!pack.has_any() && pack.add({1, 4, 4}, first));
    }
    std::filesystem::remove(path);
}

}  // namespace

int main() {
    test_bc7();
    test_margins();
    test_enlarging();
    test_pack();
    return check::finish();
}
