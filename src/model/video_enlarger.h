#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>

#include "formats/texture.h"
#include "video/video_file.h"

namespace purple {

// Makes the pictures of the videos larger, with a small model (realesr-animevideov3) that has learnt from videos that
// had been made small and damaged, as those of the game are. All throw std::runtime_error if something goes wrong.
class VideoEnlarger {
public:
    static constexpr std::uint32_t kTimes = 4;  // wider and taller

    // For pictures of this size. `model` is the file with its numbers (.bin).
    VideoEnlarger(const std::filesystem::path& model, std::uint32_t width, std::uint32_t height);
    ~VideoEnlarger();
    VideoEnlarger(const VideoEnlarger&) = delete;
    VideoEnlarger& operator=(const VideoEnlarger&) = delete;

    // How many can be started before the first is finished. With two, the graphics card never has to wait.
    static constexpr std::size_t kAtOnce = 2;
    void start(const Image& picture);
    // Waits for the first one that is not finished.
    [[nodiscard]] VideoPicture finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace purple
