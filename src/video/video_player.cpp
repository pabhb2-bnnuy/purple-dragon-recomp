#include "video/video_player.h"

#include <chrono>
#include <cstdio>
#include <optional>
#include <stdexcept>

namespace purple {
namespace {

constexpr std::size_t kAhead = 12;          // pictures that wait until they are needed
constexpr std::uint32_t kCatchUp = 45;      // how much later it starts when the video has already started
constexpr auto kLongestWait = std::chrono::milliseconds(300);

}  // namespace

std::filesystem::path VideoFolder::part(const std::string& video, std::uint32_t number) const {
    char name[16];
    std::snprintf(name, sizeof name, "%03u.mp4", number);
    return folder_ / video / name;
}

bool VideoFolder::has_part(const std::string& video, std::uint32_t number) const {
    std::error_code ignored;
    return std::filesystem::exists(part(video, number), ignored);
}

VideoPlayer::VideoPlayer(VideoFolder folder) : folder_(std::move(folder)) {}

VideoPlayer::~VideoPlayer() {
    {
        const std::scoped_lock lock(mutex_);
        ended_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void VideoPlayer::start(std::uint32_t number) {
    ready_.clear();
    first_ = next_ = number;
    ++start_count_;
    changed_.notify_all();
}

void VideoPlayer::stop() {
    const std::scoped_lock lock(mutex_);
    video_.clear();
    ready_.clear();
    ++start_count_;
}

std::shared_ptr<const VideoPicture> VideoPlayer::picture(const std::string& video, std::uint32_t pictures,
                                                         std::uint32_t number) {
    std::unique_lock lock(mutex_);
    if (video != video_ || number + kCatchUp < first_) {
        if (!has_video_files() || pictures == 0) return nullptr;
        video_ = video;
        pictures_ = pictures;
        start(number == 0 ? 0 : number + kCatchUp);
        if (!thread_.joinable()) thread_ = std::thread([this] { work(); });
    }
    if (number < first_) return nullptr;
    const auto has_come = [&] {
        while (!ready_.empty() && ready_.front().number < number) ready_.pop_front();
        changed_.notify_all();
        return !ready_.empty();
    };
    if (!has_come() && !changed_.wait_for(lock, kLongestWait, has_come)) {
        start(number + kCatchUp);  // too slow for this one
        return nullptr;
    }
    return ready_.front().number == number ? ready_.front().picture : nullptr;
}

void VideoPlayer::work() {
    std::optional<VideoReader> reader;  // of the part where we are, if it is there
    std::uint64_t start_count = 0;      // 0 if we are nowhere
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [&] {
            return ended_ || (video_.empty() && start_count != 0) || (!video_.empty() && ready_.size() < kAhead);
        });
        if (ended_) return;
        if (video_.empty()) {
            lock.unlock();
            reader.reset();
            start_count = 0;
            lock.lock();
            continue;
        }
        const std::uint64_t wanted = start_count_;
        const std::uint32_t at = next_ % pictures_, place = at % VideoFolder::kPart;
        const std::filesystem::path path = folder_.part(video_, at / VideoFolder::kPart);
        lock.unlock();
        std::shared_ptr<VideoPicture> picture;
        try {
            if (start_count != wanted || place == 0) {
                start_count = wanted;
                reader.reset();
                if (std::error_code ignored; std::filesystem::exists(path, ignored)) reader.emplace(path);
                for (std::uint32_t i = 0; reader && i < place; ++i) reader->skip();
            }
            if (reader) {
                picture = std::make_shared<VideoPicture>();
                if (!reader->read(*picture)) throw std::runtime_error("one ends too soon");
            }
        } catch (const std::exception& error) {
            std::printf("large videos: %s\n", error.what());
            // It is damaged: without it, it is made again the next time.
            picture.reset();
            reader.reset();
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
        lock.lock();
        if (wanted != start_count_) continue;
        ready_.push_back({next_++, std::move(picture)});
        changed_.notify_all();
    }
}

}  // namespace purple
