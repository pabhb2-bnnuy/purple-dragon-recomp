// The models that make textures and videos larger, with numbers that say what has to come out, and the sheets in which
// textures go to theirs.
#include <DirectXPackedVector.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "model/texture_enlarger.h"
#include "model/video_enlarger.h"
#include "textures/sheets.h"
#include "video/enlarge_video.h"

using namespace purple;

namespace {

namespace fs = std::filesystem;

// With a model that adds nothing, what comes out is the same picture, larger. It goes through all the steps
// on the graphics card.
void test_videos() {
    const fs::path path = fs::temp_directory_path() / "purple-test-video-model.bin";
    {
        std::ofstream file(path, std::ios::binary);
        const auto zeros = [&](std::size_t bytes) { file << std::string(bytes, '\0'); };
        for (int i = 0; i < 18; ++i) {
            const std::size_t in = i == 0 ? 3 : 64, out = i == 17 ? 48 : 64;
            file.write("\x47\x6B\x30\x01", 4);
            zeros(in * out * 9 * 2 + out * 4 + (i == 17 ? 0 : 64 * 4));
        }
    }
    constexpr std::uint32_t kWidth = 64, kHeight = 32;
    std::optional<VideoEnlarger> enlarger;
    try {
        enlarger.emplace(path, kWidth, kHeight);
    } catch (const std::exception& error) {
        std::printf("not tested: %s\n", error.what());  // a PC without a graphics card
    }
    fs::remove(path);
    if (!enlarger) return;
    // Two at once, red on the left and blue on the right, and the other way round.
    const auto draw = [](std::uint32_t width, std::uint32_t height, bool other_way) {
        Image image{width, height, {}};
        for (std::uint32_t i = 0; i < width * height; ++i) {
            const bool is_red = (i % width < width / 2) != other_way;
            image.rgba.insert(image.rgba.end(), {std::uint8_t(is_red ? 200 : 10), 60, std::uint8_t(is_red ? 30 : 220), 255});
        }
        return image;
    };
    enlarger->start(draw(kWidth, kHeight, false));
    enlarger->start(draw(kWidth, kHeight, true));
    for (const bool other_way : {false, true}) {
        const VideoPicture made = enlarger->finish();
        const VideoPicture expected = video_picture_of(draw(kWidth * VideoEnlarger::kTimes, kHeight * VideoEnlarger::kTimes, other_way));
        CHECK(made.width == expected.width && made.height == expected.height && made.y.size() == expected.y.size());
        const auto is_near = [&](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b, std::size_t width) {
            for (std::size_t i = 0; i < a.size(); ++i) {
                const std::size_t x = i % width;
                if (x + 4 > width / 2 && x < width / 2 + 4) continue;  // where they touch, it is smooth
                if (std::abs(a[i] - b[i]) > 1) return false;
            }
            return true;
        };
        CHECK(is_near(made.y, expected.y, made.width));
        CHECK(is_near(made.u, expected.u, made.width / 2));
        CHECK(is_near(made.v, expected.v, made.width / 2));
    }
}

// The layers in the blocks find nothing, but each of the 23 blocks adds a fifth of what it gets. The one after them makes
// that half of the picture, which is added to the picture itself, and the last one takes it away again.
void test_textures() {
    const fs::path path = fs::temp_directory_path() / "purple-test-texture-model.bin";
    {
        std::ofstream file(path, std::ios::binary);
        // The first three outputs are this part of the first three inputs.
        const auto layer = [&](std::size_t in, std::size_t out, double part) {
            std::vector<std::uint16_t> weights(in * out * 9);
            for (std::size_t i = 0; i < 3; ++i) {
                weights[(i * in + i) * 9 + 4] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(part));
            }
            file.write("\x47\x6B\x30\x01", 4);
            file.write(reinterpret_cast<const char*>(weights.data()), static_cast<std::streamsize>(weights.size() * 2));
            file << std::string(out * 4, '\0');
        };
        layer(3, 64, 1);
        for (int i = 0; i < 23 * 3; ++i) {
            for (std::size_t k = 0; k < 4; ++k) layer(64 + 32 * k, 32, 0);
            layer(192, 64, 0);
        }
        layer(64, 64, 0.5 / std::pow(1.2, 23));
        for (int i = 0; i < 3; ++i) layer(64, 64, 1);
        layer(64, 3, 1 / 1.5);
    }
    std::optional<TextureEnlarger> enlarger;
    try {
        enlarger.emplace(path);
    } catch (const std::exception& error) {
        std::printf("not tested: %s\n", error.what());
    }
    fs::remove(path);
    if (!enlarger) return;
    Image sheet{TextureEnlarger::kWidth, TextureEnlarger::kHeight, {}};
    for (std::uint32_t i = 0; i < sheet.width * sheet.height; ++i) {
        sheet.rgba.insert(sheet.rgba.end(), {std::uint8_t(i % sheet.width % 251), std::uint8_t(i / sheet.width % 241),
                                             std::uint8_t(i % 7 * 30), 255});
    }
    enlarger->start(sheet);
    const Image made = enlarger->finish();
    constexpr std::uint32_t kTimes = TextureEnlarger::kTimes;
    CHECK(made.width == sheet.width * kTimes && made.height == sheet.height * kTimes);
    bool is_right = true;
    for (std::size_t i = 0; i < made.rgba.size(); ++i) {
        const std::size_t x = i / 4 % made.width / kTimes, y = i / 4 / made.width / kTimes;
        is_right = is_right && std::abs(made.rgba[i] - sheet.rgba[(y * sheet.width + x) * 4 + i % 4]) <= 2;
    }
    CHECK(is_right);
}

// Each pixel has to come back to its place, and no piece can be over another.
void test_sheets() {
    constexpr Sheets kSheets{64, 40, 8};
    const std::vector<PictureSize> sizes{{16, 16}, {64, 40}, {150, 90}, {16, 40}, {20, 8}, {65, 12}, {16, 16}};
    std::vector<Image> pictures;
    for (const PictureSize& size : sizes) {
        Image& image = pictures.emplace_back(Image{size.width, size.height, {}});
        for (std::uint32_t i = 0; i < size.width * size.height; ++i) {
            image.rgba.insert(image.rgba.end(), {std::uint8_t(i), std::uint8_t(i >> 8), std::uint8_t(pictures.size()), 255});
        }
    }
    const std::vector<Piece> pieces = lay_out(sizes, kSheets);
    std::vector<Image> sheets(pieces.back().sheet + 1, Image{64, 40, std::vector<std::uint8_t>(64 * 40 * 4)});
    bool is_free = true, fits = true;
    for (const Piece& piece : pieces) {
        fits = fits && piece.x + piece.width <= 64 && piece.y + piece.height <= 40;
        if (!fits) break;
        for (std::uint32_t i = 0; i < piece.width * piece.height; ++i) {
            const std::size_t at = (piece.y + i / piece.width) * 64 + piece.x + i % piece.width;
            is_free = is_free && sheets[piece.sheet].rgba[at * 4 + 3] == 0;
        }
        put_in_sheet(pictures[piece.picture], piece, sheets[piece.sheet]);
    }
    CHECK(fits && is_free);
    CHECK(sheets.size() <= 12);
    if (!fits) return;
    const auto twice = [](const Image& image) {
        Image large{image.width * 2, image.height * 2, std::vector<std::uint8_t>(image.rgba.size() * 4)};
        for (std::size_t i = 0; i < large.rgba.size(); ++i) {
            const std::size_t x = i / 4 % large.width / 2, y = i / 4 / large.width / 2;
            large.rgba[i] = image.rgba[(y * image.width + x) * 4 + i % 4];
        }
        return large;
    };
    std::vector<Image> back;
    for (const Image& image : pictures) {
        back.push_back({image.width * 2, image.height * 2, std::vector<std::uint8_t>(image.rgba.size() * 4)});
    }
    for (const Piece& piece : pieces) take_from_sheet(twice(sheets[piece.sheet]), piece, kSheets.overlap, 2, back[piece.picture]);
    for (std::size_t i = 0; i < pictures.size(); ++i) CHECK(back[i].rgba == twice(pictures[i]).rgba);
}

}  // namespace

int main() {
    test_sheets();
    test_videos();
    test_textures();
    return check::finish();
}
