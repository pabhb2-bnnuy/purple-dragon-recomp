#include "game/video_watch.h"

#include <algorithm>
#include <cctype>

namespace purple {
namespace {

VideoWatch* g_watch = nullptr;

constexpr const char* kOpen = "THPPlayerOpen";
constexpr const char* kClose = "THPPlayerClose";
constexpr const char* kGivePicture = "PushDecodedTextureSet__FPv";

// The console's own player, and offsets in it and in each of the pictures that it has ready.
constexpr std::uint32_t kPlayer = 0x80586B80;
constexpr std::uint32_t kPictures = 0x50, kWidth = 0x80, kHeight = 0x84;
constexpr std::uint32_t kNumber = 0x0C;

// "video/menu_60.thp" is menu_60.
std::string name_of(std::string path) {
    path.erase(0, path.find_last_of("/\\") + 1);
    path.erase(std::min(path.find('.'), path.size()));
    std::ranges::transform(path, path.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return path;
}

}  // namespace

VideoWatch::VideoWatch(Machine& machine)
    : machine_(machine), open_(machine.original(kOpen)), close_(machine.original(kClose)),
      give_picture_(machine.original(kGivePicture)) {
    machine.replace(kOpen, open);
    machine.replace(kClose, close);
    machine.replace(kGivePicture, give_picture);
    g_watch = this;
}

VideoWatch::~VideoWatch() { g_watch = nullptr; }

void VideoWatch::open(Cpu* c) {
    g_watch->video_ = name_of(read_text(c->r[3]));
    g_watch->open_(c);
}

void VideoWatch::close(Cpu* c) {
    g_watch->close_(c);
    if (g_watch->on_end) g_watch->on_end();
}

// Each one has the addresses of its three parts.
void VideoWatch::give_picture(Cpu* c) {
    VideoWatch& watch = *g_watch;
    const std::uint32_t from = c->r[3];
    if (watch.on_picture && from != 0) {
        Picture picture{watch.video_, load32(c, kPlayer + kPictures), load32(c, from + kNumber),
                        load32(c, kPlayer + kWidth), load32(c, kPlayer + kHeight), {}};
        const std::uint32_t size = picture.width * picture.height;
        for (std::uint32_t i = 0; i < 3; ++i) {
            picture.parts.at(i) = watch.machine_.bytes(load32(c, from + i * 4), i == 0 ? size : size / 4);
        }
        watch.on_picture(picture);
    }
    watch.give_picture_(c);
}

}  // namespace purple
