// The large videos: what goes into them, what comes out, and how the game gets each picture.
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "check.h"
#include "video/enlarge_video.h"
#include "video/thp_file.h"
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

// What is plain stays plain, and lines stay where they are.
void test_smaller() {
    Image image{64, 32, {}};
    for (std::uint32_t i = 0; i < 64 * 32; ++i) {
        const bool is_left = i % 64 < 32;
        image.rgba.insert(image.rgba.end(), {std::uint8_t(is_left ? 200 : 10), 60, std::uint8_t(is_left ? 30 : 220), 255});
    }
    const Image small = make_smaller(image);
    CHECK(small.width == 40 && small.height == 20 && small.rgba.size() == 40 * 20 * 4);
    bool is_right = true;
    for (std::uint32_t i = 0; i < 40 * 20; ++i) {
        const std::uint32_t x = i % 40;
        if (x + 3 > 20 && x < 20 + 3) continue;  // where they touch, it is smooth
        const std::uint8_t* const p = &small.rgba[i * 4];
        is_right = is_right && p[0] == (x < 20 ? 200 : 10) && p[1] == 60 && p[2] == (x < 20 ? 30 : 220) && p[3] == 255;
    }
    CHECK(is_right);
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
    test_smaller();
    test_thp();
    const fs::path folder = fs::temp_directory_path() / "purple-test-videos";
    fs::remove_all(folder);
    if (has_video_files()) test_player(folder);
    else std::printf("this Windows has no videos: not tested\n");
    fs::remove_all(folder);
    return check::finish();
}
