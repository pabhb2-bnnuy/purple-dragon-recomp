#include "app/video_maker.h"

#include <SDL3/SDL.h>
#include <share.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "app/upscaler.h"
#include "formats/ciso.h"
#include "formats/gamecube_disc.h"
#include "formats/safe_path.h"
#include "video/enlarge_video.h"

namespace purple {
namespace {

namespace fs = std::filesystem;

// First what is seen first: the logos, the main menu and the prologue.
std::size_t place_in_line(std::string_view name) {
    constexpr std::array<std::string_view, 7> kFirst{"sierra*", "krome*", "tislogo*", "menu*", "csz_8*", "csz*", "cs*"};
    return static_cast<std::size_t>(
        std::ranges::find_if(kFirst, [&](std::string_view pattern) { return matches_pattern(pattern, name); }) -
        kFirst.begin());
}

// Does things with a few threads, which only use what the game leaves. What one of them throws comes out of end().
class Helpers {
public:
    Helpers(unsigned count, const std::function<void()>& work) {
        for (unsigned i = 0; i < count; ++i) {
            threads_.emplace_back([this, work] {
                SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
                try {
                    work();
                } catch (const std::exception& error) {
                    const std::scoped_lock lock(mutex_);
                    if (!failed_) why_ = error.what();
                    failed_ = true;
                }
            });
        }
    }
    ~Helpers() { join(); }
    Helpers(const Helpers&) = delete;
    Helpers& operator=(const Helpers&) = delete;

    [[nodiscard]] bool have_failed() const { return failed_; }
    void end() {
        join();
        if (failed_) throw std::runtime_error(why_);
    }

private:
    void join() {
        for (std::thread& thread : threads_) {
            if (thread.joinable()) thread.join();
        }
    }
    std::atomic<bool> failed_ = false;
    std::mutex mutex_;
    std::string why_;
    std::vector<std::thread> threads_;
};

std::string file_of(std::uint32_t i) {
    std::array<char, 16> name{};
    std::snprintf(name.data(), name.size(), "%04u.png", i);
    return name.data();
}

constexpr std::uintmax_t kNeededSpace = 4'000'000'000;

unsigned helper_count() { return std::clamp(std::thread::hardware_concurrency() / 4, 1u, 4u); }

}  // namespace

struct VideoMaker::Part {
    const ThpFile* video;
    std::uint32_t first, count;
    fs::path to;
};

VideoMaker::VideoMaker(fs::path disc, VideoFolder videos, fs::path work_folder)
    : disc_(std::move(disc)), folder_(std::move(work_folder)), videos_(std::move(videos)) {}

VideoMaker::~VideoMaker() {
    {
        const std::scoped_lock lock(mutex_);
        ended_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

bool VideoMaker::is_possible() { return has_video_files() && Upscaler::has(EnlargeModel::Videos); }

void VideoMaker::want(bool wanted) {
    if (wanted_ == wanted) return;
    {
        const std::scoped_lock lock(mutex_);
        wanted_ = wanted;
    }
    changed_.notify_all();
    if (wanted && !thread_.joinable() && is_possible()) thread_ = std::thread([this] { work(); });
}

// What the upscaler needs: each picture, in a file.
void VideoMaker::prepare(const Part& part, const fs::path& folder) const {
    fs::remove_all(folder);  // ours, with only what is below
    fs::create_directories(folder);
    std::atomic<std::uint32_t> next = 0;
    std::mutex mutex;
    Helpers helpers(helper_count(), [&] {
        for (std::uint32_t i = next++; i < part.count && !must_stop(); i = next++) {
            std::vector<std::uint8_t> data;
            {
                const std::scoped_lock lock(mutex);
                data = part.video->read(part.first + i);
            }
            Image image = picture_of_thp(data);
            write_png(image, folder / file_of(i));
        }
    });
    helpers.end();
}

bool VideoMaker::make(const Part& part, const fs::path& from) {
    const fs::path to = folder_ / "large", making = folder_ / "making.mp4";
    fs::remove_all(to);  // ours too
    fs::create_directories(to);
    std::mutex mutex;
    Upscaler upscaler(EnlargeModel::Videos, from, to);
    constexpr std::uint32_t kAhead = 24;  // so that they do not fill the memory
    std::map<std::uint32_t, VideoPicture> ready;
    std::condition_variable changed;
    std::uint32_t written = 0;
    std::atomic<std::uint32_t> next = 0;
    std::atomic<bool> has_ended = false, is_over = false;
    Helpers readers(helper_count(), [&] {
        for (std::uint32_t i = next++; i < part.count; i = next++) {
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return is_over || i < written + kAhead; });
            }
            const fs::path path = to / file_of(i);
            while (!is_over) {
                const bool is_last_look = has_ended;
                if (is_whole_png(path)) break;
                if (is_last_look) throw std::runtime_error("the upscaler could not make it larger");
                SDL_Delay(20);
            }
            if (is_over) return;
            VideoPicture picture = video_picture_of(read_png(path));
            fs::remove(path);
            fs::remove(from / file_of(i));
            const std::scoped_lock lock(mutex);
            ready.emplace(i, std::move(picture));
            changed.notify_all();
        }
    });
    const auto give_up = [&] {
        {
            const std::scoped_lock lock(mutex);
            is_over = true;
        }
        changed.notify_all();
    };
    try {
        std::optional<VideoWriter> writer;
        while (written < part.count && !must_stop() && !readers.have_failed()) {
            has_ended = upscaler.has_ended();
            VideoPicture picture;
            {
                std::unique_lock lock(mutex);
                const auto is_ready = [&] { return ready.contains(written); };
                if (!changed.wait_for(lock, std::chrono::milliseconds(50), is_ready)) continue;
                picture = std::move(ready.extract(written).mapped());
            }
            if (!writer) writer.emplace(making, picture.width, picture.height);
            writer->add(picture);
            {
                const std::scoped_lock lock(mutex);
                ++written;
            }
            changed.notify_all();
        }
        if (written == part.count) writer->finish();
    } catch (...) {
        give_up();
        throw;
    }
    give_up();
    readers.end();
    if (written < part.count) return false;
    fs::create_directories(part.to.parent_path());
    fs::rename(making, part.to);
    return true;
}

void VideoMaker::make_all() {
    const Uint64 start = SDL_GetTicks();
    const GameCubeDisc disc(open_disc_image(disc_));
    struct Video {
        std::string name;
        ThpFile file;
    };
    std::vector<Video> videos;
    std::uint64_t all = 0, done = 0, made = 0;
    for (const DiscFile& file : disc.files()) {
        if (!matches_pattern("*.thp", file.path)) continue;
        videos.push_back({fs::path(file.path).stem().string(), ThpFile(disc.open(file))});
        all += videos.back().file.count();
    }
    std::ranges::stable_sort(videos, {}, [](const Video& video) { return place_in_line(video.name); });
    std::vector<Part> parts;
    for (const Video& video : videos) {
        for (std::uint32_t first = 0; first < video.file.count(); first += VideoFolder::kPart) {
            const std::uint32_t count = std::min(VideoFolder::kPart, video.file.count() - first);
            const fs::path to = videos_.part(video.name, first / VideoFolder::kPart);
            if (fs::exists(to)) done += count;
            else parts.push_back({&video.file, first, count, to});
        }
    }
    if (parts.empty()) return;
    if (fs::space(folder_).available < kNeededSpace) throw std::runtime_error("they need 4 GB free on the disk");
    // While one is made larger, the next one is prepared.
    const auto prepare_soon = [&](std::size_t i) {
        fs::path folder = folder_ / (i % 2 ? "small-1" : "small-0");
        return std::async(std::launch::async, [&, i, folder] {
            prepare(parts[i], folder);
            return folder;
        });
    };
    std::future<fs::path> coming = prepare_soon(0);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        progress_ = static_cast<int>((done + made) * 100 / all);
        const fs::path prepared = coming.get();
        if (must_stop()) return;
        if (i + 1 < parts.size()) coming = prepare_soon(i + 1);
        if (!make(parts[i], prepared)) return;
        made += parts[i].count;
    }
    std::printf("made %llu of %llu pictures of large videos in %.0f s\n", static_cast<unsigned long long>(made),
                static_cast<unsigned long long>(all), static_cast<double>(SDL_GetTicks() - start) / 1000);
}

void VideoMaker::work() {
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    std::error_code ignored;
    while (!ended_) {
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [this] { return ended_ || wanted_; });
        }
        if (ended_) break;
        bool is_done = false;
        // The game may be open twice, and only one of them can use this folder.
        fs::create_directories(folder_, ignored);
        std::ofstream lock_file(folder_ / "in-use", std::ios::out, _SH_DENYRW);
        if (!lock_file) break;
        try {
            make_all();
            is_done = !must_stop();
        } catch (const std::exception& error) {
            std::printf("large videos: %s\n", error.what());
            is_done = true;  // it would fail again
        }
        progress_ = -1;
        lock_file.close();
        fs::remove_all(folder_, ignored);  // ours
        if (is_done) break;
    }
}

}  // namespace purple
