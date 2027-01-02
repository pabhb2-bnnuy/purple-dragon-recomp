// The large videos: what goes into them, what comes out, and how the game gets each picture.
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>

#include "check.h"
#include "video/enlarge_video.h"
#include "video/thp_file.h"
#include "video/video_enlarger.h"
#include "video/video_file.h"
#include "video/video_player.h"

using namespace purple;

namespace {

namespace fs = std::filesystem;

std::uint8_t grey_of(std::uint32_t number) { return static_cast<std::uint8_t>(20 + number * 5 % 200); }

// All of one grey, which says which one it is.
VideoPicture plain_picture(std::uint32_t number) {
    constexpr std::uint32_t kSide = 64;
    const std::vector<std::uint8_t> colour(kSide * kSide / 4, 128);
    return {kSide, kSide, std::vector<std::uint8_t>(kSide * kSide, grey_of(number)), colour, colour};
}

bool is_picture(const VideoPicture* picture, std::uint32_t number) {
    return picture && std::abs(picture->y.at(picture->y.size() / 2) - grey_of(number)) <= 2;
}

void test_colours() {
    Image image{4, 2, {}};
    for (int i = 0; i < 8; ++i) image.rgba.insert(image.rgba.end(), {200, 100, 50, 255});
    const VideoPicture picture = video_picture_of(image);
    CHECK(picture.y.size() == 8 && picture.u.size() == 2 && picture.v.size() == 2);
    const double y = picture.y[0], blue = picture.u[0] - 128.0, red = picture.v[0] - 128.0;
    CHECK(std::abs(y + 1.402 * red - 200) < 2);
    CHECK(std::abs(y - 0.344136 * blue - 0.714136 * red - 100) < 2);
    CHECK(std::abs(y + 1.772 * blue - 50) < 2);
}

// With a model that adds nothing, what comes out is the same picture, three times larger. It goes through all the steps
// on the graphics card.
void test_enlarger() {
    const fs::path path = fs::temp_directory_path() / "purple-test-model.bin";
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
        const VideoPicture expected = video_picture_of(draw(kWidth * kLargerVideo, kHeight * kLargerVideo, other_way));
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

void test_thp() {
    // A video with two pictures of 3 and 5 bytes, and nothing else.
    std::vector<std::uint8_t> file(0x50);
    const auto put = [&](std::size_t at, std::uint32_t number) {
        if (file.size() < at + 4) file.resize(at + 4);
        for (std::size_t i = 0; i < 4; ++i) file[at + i] = static_cast<std::uint8_t>(number >> (24 - 8 * i));
    };
    put(0, 0x54485000);
    put(0x14, 2);
    put(0x18, 32);
    put(0x20, 0x30);
    put(0x28, 0x50);
    put(0x30, 1);
    put(0x50, 32);
    put(0x58, 3);
    put(0x70, 0);
    put(0x78, 5);
    file.resize(0x90);
    file[0x5C] = 7;
    file[0x7C] = 9;
    const ThpFile video(std::make_shared<MemorySource>(file));
    CHECK(video.count() == 2);
    CHECK(video.read(0).size() == 3 && video.read(0)[0] == 7);
    CHECK(video.read(1).size() == 5 && video.read(1)[0] == 9);
    put(0x58, 300);  // larger than its block
    CHECK_THROWS(ThpFile(std::make_shared<MemorySource>(file)), FormatError);
    put(0, 0x12345678);
    CHECK_THROWS(ThpFile(std::make_shared<MemorySource>(file)), FormatError);
}

void test_player(const fs::path& folder) {
    const VideoFolder videos(folder);
    constexpr std::uint32_t kPictures = VideoFolder::kPart + 20;  // in two parts
    for (std::uint32_t part = 0; part < 2; ++part) {
        CHECK(!videos.has_part("one", part));
        fs::create_directories(videos.part("one", part).parent_path());
        VideoWriter writer(videos.part("one", part), 64, 64);
        for (std::uint32_t i = part * VideoFolder::kPart; i < std::min((part + 1) * VideoFolder::kPart, kPictures); ++i) {
            writer.add(plain_picture(i));
        }
        writer.finish();
        CHECK(videos.has_part("one", part));
    }

    VideoPlayer player(videos);
    CHECK(!player.picture("another", kPictures, 0));
    bool are_right = true;
    // Two times in a row, as the main menu does.
    for (std::uint32_t i = 0; i < kPictures * 2; ++i) {
        are_right = are_right && is_picture(player.picture("one", kPictures, i).get(), i % kPictures);
    }
    CHECK(are_right);
    player.stop();
    CHECK(is_picture(player.picture("one", kPictures, 0).get(), 0));
    player.stop();
    // In the middle it does not make anybody wait, and is there a moment later, in its place.
    CHECK(!player.picture("one", kPictures, 100));
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    std::uint32_t first = 101;
    while (first < 200 && !player.picture("one", kPictures, first)) ++first;
    CHECK(first == 145);
    CHECK(is_picture(player.picture("one", kPictures, first + 1).get(), first + 1));
    player.stop();
    // A damaged one is not used, and goes away to be made again. The player needs a moment to let go of the file.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::ofstream(videos.part("one", 0), std::ios::binary | std::ios::trunc) << "nothing";
    CHECK(!player.picture("one", kPictures, 0));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(!videos.has_part("one", 0));
    // The rest of the video goes on.
    bool is_rest_right = true;
    for (std::uint32_t i = 1; i < kPictures; ++i) {
        const auto picture = player.picture("one", kPictures, i);
        is_rest_right = is_rest_right && (i < VideoFolder::kPart ? !picture : is_picture(picture.get(), i));
    }
    CHECK(is_rest_right);
}

}  // namespace

int main() {
    test_colours();
    test_enlarger();
    test_thp();
    const fs::path folder = fs::temp_directory_path() / "purple-test-videos";
    fs::remove_all(folder);
    if (has_video_files()) test_player(folder);
    else std::printf("this Windows has no videos: not tested\n");
    fs::remove_all(folder);
    return check::finish();
}
