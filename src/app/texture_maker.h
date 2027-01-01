#pragma once

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <thread>

#include "textures/texture_pack.h"

namespace purple {

// Makes the large textures, from the player's own disc, while the game goes on. It takes a minute or two, once. The
// detail comes from a model trained with the textures of other games, which another program (upscaler/, next to ours)
// runs on the graphics card.
class TextureMaker {
public:
    TextureMaker(std::filesystem::path disc, TexturePack& pack, std::filesystem::path work_folder);
    ~TextureMaker();
    TextureMaker(const TextureMaker&) = delete;
    TextureMaker& operator=(const TextureMaker&) = delete;

    // Whether that program is there.
    [[nodiscard]] static bool is_possible();
    // Starts, goes on or stops. What is made stays made.
    void want(bool wanted);
    // In percent, or -1 if it is not making any.
    [[nodiscard]] int progress() const { return progress_; }

private:
    struct Missing;
    void work();
    void make(const std::vector<Missing>& missing);
    [[nodiscard]] std::vector<Missing> find_missing(std::size_t& all) const;
    [[nodiscard]] bool must_stop() const { return ended_ || !wanted_; }

    std::filesystem::path disc_, folder_;
    TexturePack& pack_;
    std::atomic<bool> wanted_ = false, ended_ = false;
    std::atomic<int> progress_ = -1;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::thread thread_;
};

}  // namespace purple
