#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "video/video_file.h"

namespace purple {

// A folder with large copies of the game's videos. They are made on the player's PC from their own disc, in parts of
// ten seconds, and each part is used from when it is there. It can be deleted: they are made again.
class VideoFolder {
public:
    static constexpr std::uint32_t kPart = 300;  // pictures
    explicit VideoFolder(std::filesystem::path folder) : folder_(std::move(folder)) {}

    [[nodiscard]] const std::filesystem::path& folder() const { return folder_; }
    [[nodiscard]] std::filesystem::path part(const std::string& video, std::uint32_t number) const;
    [[nodiscard]] bool has_part(const std::string& video, std::uint32_t number) const;

private:
    std::filesystem::path folder_;
};

// Gives the pictures of those videos when the game asks for them. Another thread reads them before.
class VideoPlayer {
public:
    explicit VideoPlayer(VideoFolder folder);
    ~VideoPlayer();
    VideoPlayer(const VideoPlayer&) = delete;
    VideoPlayer& operator=(const VideoPlayer&) = delete;

    // `number` goes on counting when the video starts again. Null if that part is not there, or if it is not ready and
    // waiting for it would be noticed.
    std::shared_ptr<const VideoPicture> picture(const std::string& video, std::uint32_t pictures, std::uint32_t number);
    // Nobody is going to ask for more.
    void stop();

private:
    struct Ready {
        std::uint32_t number;
        std::shared_ptr<const VideoPicture> picture;  // null if that part is not there
    };
    void work();
    void start(std::uint32_t number);  // only with the lock, like all that follows

    VideoFolder folder_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::string video_;             // empty if none
    std::uint32_t pictures_ = 0;    // in it
    std::uint32_t first_ = 0;       // where we started
    std::uint32_t next_ = 0;        // the one to read
    std::uint64_t start_count_ = 0;  // so that the thread knows that it has to go to another place
    std::deque<Ready> ready_;
    bool ended_ = false;
    std::thread thread_;
};

}  // namespace purple
