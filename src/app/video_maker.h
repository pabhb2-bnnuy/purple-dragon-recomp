#pragma once

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "video/thp_file.h"
#include "video/video_player.h"

namespace purple {

// Makes the large videos, from the player's own disc, while the game goes on. It takes about half an hour, once, and
// if the game is closed it goes on the next time. The game shows its own videos until then. See Upscaler.
class VideoMaker {
public:
    VideoMaker(std::filesystem::path disc, VideoFolder videos, std::filesystem::path work_folder);
    ~VideoMaker();
    VideoMaker(const VideoMaker&) = delete;
    VideoMaker& operator=(const VideoMaker&) = delete;

    [[nodiscard]] static bool is_possible();
    // Starts, goes on or stops. The parts that are made stay made.
    void want(bool wanted);
    // In percent, or -1 if it is not making any.
    [[nodiscard]] int progress() const { return progress_; }

private:
    struct Part;
    void work();
    void make_all();
    void prepare(const Part& part, const std::filesystem::path& folder) const;
    bool make(const Part& part, const std::filesystem::path& prepared);  // false if it had to stop
    [[nodiscard]] bool must_stop() const { return ended_ || !wanted_; }

    std::filesystem::path disc_, folder_;
    VideoFolder videos_;
    std::atomic<bool> wanted_ = false, ended_ = false;
    std::atomic<int> progress_ = -1;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::thread thread_;
};

}  // namespace purple
