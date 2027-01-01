#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace purple {

// Brightness at full size, and two colours at half size, in rows. The numbers mean the same as in a JPEG.
struct VideoPicture {
    std::uint32_t width = 0, height = 0;
    std::vector<std::uint8_t> y, u, v;
};

// Whether this Windows can write and read videos. Some editions come without that.
[[nodiscard]] bool has_video_files();

// Writes a video without sound, in H.264, 30 pictures each second. The sizes have to be multiples of 16.
// All throw std::runtime_error if something goes wrong.
class VideoWriter {
public:
    VideoWriter(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height);
    ~VideoWriter();
    VideoWriter(const VideoWriter&) = delete;
    VideoWriter& operator=(const VideoWriter&) = delete;

    void add(const VideoPicture& picture);
    // Without it, the file is not a video yet.
    void finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Reads one of those, from the start.
class VideoReader {
public:
    explicit VideoReader(const std::filesystem::path& path);
    ~VideoReader();
    VideoReader(const VideoReader&) = delete;
    VideoReader& operator=(const VideoReader&) = delete;

    // False if there are no more.
    bool read(VideoPicture& picture);
    // The next one, without giving it: faster than read.
    bool skip();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace purple
