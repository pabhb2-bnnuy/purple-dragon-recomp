#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "runtime/machine.h"

namespace purple {

// Tells which picture of which video the game has just decoded, before it is shown. There is one at most.
class VideoWatch {
public:
    struct Picture {
        std::string video;            // the name of its file, without folder or ending
        std::uint32_t pictures = 0;   // in the whole video
        std::uint32_t number = 0;     // goes on counting when the video starts again
        std::uint32_t width = 0, height = 0;
        // Its brightness, and its two colours at half size, as the console draws them.
        std::array<std::span<const std::uint8_t>, 3> parts;
    };

    explicit VideoWatch(Machine& machine);
    ~VideoWatch();
    VideoWatch(const VideoWatch&) = delete;
    VideoWatch& operator=(const VideoWatch&) = delete;

    std::function<void(const Picture&)> on_picture;
    std::function<void()> on_end;

private:
    static void open(Cpu* c);
    static void close(Cpu* c);
    static void give_picture(Cpu* c);

    Machine& machine_;
    Function open_, close_, give_picture_;
    std::string video_;
};

}  // namespace purple
