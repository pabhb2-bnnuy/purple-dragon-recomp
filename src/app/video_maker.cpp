#include "app/video_maker.h"

#include <SDL3/SDL.h>
#include <share.h>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <functional>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "formats/ciso.h"
#include "formats/gamecube_disc.h"
#include "formats/safe_path.h"
#include "video/enlarge_video.h"
#include "video/thp_file.h"
#include "video/video_enlarger.h"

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

fs::path program_folder() {
    const std::string_view folder = SDL_GetBasePath() ? SDL_GetBasePath() : "";
    return std::u8string(folder.begin(), folder.end());
}
fs::path model_file() { return program_folder() / "upscaler" / "models" / "realesr-animevideov3-x3.bin"; }

constexpr std::uintmax_t kNeededSpace = 4'000'000'000;

// Some threads leave things here, in any order, and another takes them in theirs. There is only room for a few.
template <typename Thing>
class Line {
public:
    explicit Line(std::size_t room) : room_(room) {}
    // Both wait if they have to, and are false if everything has to stop.
    bool put(std::size_t place, Thing thing) {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [&] { return is_closed_ || place < taken_ + room_; });
        if (is_closed_) return false;
        things_.emplace(place, std::move(thing));
        changed_.notify_all();
        return true;
    }
    bool take(Thing& thing) {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [&] { return is_closed_ || things_.contains(taken_); });
        if (is_closed_) return false;
        thing = std::move(things_.extract(taken_++).mapped());
        changed_.notify_all();
        return true;
    }
    void close() {
        const std::scoped_lock lock(mutex_);
        is_closed_ = true;
        changed_.notify_all();
    }

private:
    std::size_t room_, taken_ = 0;
    std::map<std::size_t, Thing> things_;
    bool is_closed_ = false;
    std::mutex mutex_;
    std::condition_variable changed_;
};

struct Video {
    std::string name;
    ThpFile file;
};
// Some pictures, one after another, which go to one file.
struct Part {
    const ThpFile* video;
    std::uint32_t first, count;
    fs::path to;
};
// Each picture that is missing. There is nothing in it if it is the same as the one before.
struct Place {
    const Part* part;
    std::uint32_t number;
};
using Small = std::optional<Image>;
using Large = std::shared_ptr<const VideoPicture>;

// Nobody sees the file until it is whole.
class PartWriter {
public:
    PartWriter(const Part& part, std::uint32_t width, std::uint32_t height) : part_(part), making_(part.to) {
        making_ += ".making";
        fs::create_directories(part.to.parent_path());
        writer_.emplace(making_, width, height);
    }
    ~PartWriter() {
        writer_.reset();
        std::error_code ignored;
        if (!is_whole_) fs::remove(making_, ignored);  // ours
    }
    PartWriter(const PartWriter&) = delete;
    PartWriter& operator=(const PartWriter&) = delete;

    void add(const VideoPicture& picture) { writer_->add(picture); }
    void finish() {
        writer_->finish();
        writer_.reset();
        fs::rename(making_, part_.to);
        is_whole_ = true;
    }

private:
    const Part& part_;
    fs::path making_;
    std::optional<VideoWriter> writer_;
    bool is_whole_ = false;
};

}  // namespace

// Everything goes at once: some threads take pictures from the disc, this one gives them to the graphics card, and
// another writes the large ones.
void make_videos(const fs::path& disc_image, const VideoFolder& large_videos, const Progress& progress) {
    const GameCubeDisc disc(open_disc_image(disc_image));
    std::vector<Video> videos;
    for (const DiscFile& file : disc.files()) {
        if (!matches_pattern("*.thp", file.path)) continue;
        videos.push_back({fs::path(file.path).stem().string(), ThpFile(disc.open(file))});
    }
    std::ranges::stable_sort(videos, {}, [](const Video& video) { return place_in_line(video.name); });
    std::vector<Part> parts;
    std::uint32_t all = 0, missing = 0;
    for (const Video& video : videos) {
        all += video.file.count();
        for (std::uint32_t first = 0; first < video.file.count(); first += VideoFolder::kPart) {
            const std::uint32_t count = std::min(VideoFolder::kPart, video.file.count() - first);
            const fs::path to = large_videos.part(video.name, first / VideoFolder::kPart);
            if (fs::exists(to)) continue;
            parts.push_back({&video.file, first, count, to});
            missing += count;
        }
    }
    if (parts.empty()) return;
    if (!has_video_files()) throw std::runtime_error("this Windows has no videos (N editions need the media pack)");
    const fs::path& folder = large_videos.folder();
    fs::create_directories(folder);
    // The game may be open twice, and only one of them can do this.
    std::ofstream in_use(folder / "in-use", std::ios::out, _SH_DENYRW);
    if (!in_use) throw std::runtime_error("another program is making them");
    if (fs::space(folder).available < kNeededSpace) throw std::runtime_error("they need 4 GB free on the disk");
    std::vector<Place> places;
    for (const Part& part : parts) {
        for (std::uint32_t i = 0; i < part.count; ++i) places.push_back({&part, i});
    }

    const unsigned count = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    Line<Small> small(count * 2);
    Line<Large> large(16);
    std::mutex mutex;
    std::string why;
    const auto stop = [&] {
        small.close();
        large.close();
    };
    // What goes wrong in a thread stops the others.
    const auto safely = [&](const std::function<void()>& work) {
        return std::thread([&, work] {
            try {
                work();
            } catch (const std::exception& error) {
                {
                    const std::scoped_lock lock(mutex);
                    if (why.empty()) why = error.what();
                }
                stop();
            }
        });
    };

    std::size_t next = 0;
    std::vector<std::uint8_t> last;
    const auto read = [&] {
        while (true) {
            std::size_t i = 0;
            std::vector<std::uint8_t> data;
            bool is_same = false;
            {
                const std::scoped_lock lock(mutex);  // one at a time, in order
                if (next == places.size()) return;
                i = next++;
                data = places[i].part->video->read(places[i].part->first + places[i].number);
                is_same = places[i].number > 0 && data == last;
                last = data;
            }
            if (!small.put(i, is_same ? Small{} : Small{picture_of_thp(data)})) return;
        }
    };
    const auto write = [&] {
        std::size_t done = all - missing;
        std::optional<PartWriter> writer;
        for (const Place& place : places) {
            Large picture;
            if (!large.take(picture)) return;
            if (!writer) writer.emplace(*place.part, picture->width, picture->height);
            writer->add(*picture);
            ++done;
            if (done % 30 == 0) progress(done, all);
            if (place.number + 1 < place.part->count) continue;
            writer->finish();
            writer.reset();
        }
    };
    const auto enlarge = [&] {
        std::optional<VideoEnlarger> enlarger;
        std::uint32_t width = 0, height = 0;
        std::size_t started = 0, finished = 0;  // places
        std::vector<bool> is_new(places.size());
        Large newest;
        std::size_t at_once = 0;
        // Gives the writer the first that it does not have.
        const auto pass_on = [&] {
            if (is_new[finished]) {  // or else it is the same again
                newest = std::make_shared<const VideoPicture>(enlarger->finish());
                --at_once;
            }
            return large.put(finished++, newest);
        };
        for (; started < places.size(); ++started) {
            Small picture;
            if (!small.take(picture)) return;
            if (!picture) continue;
            while (at_once == VideoEnlarger::kAtOnce) {
                if (!pass_on()) return;
            }
            if (picture->width != width || picture->height != height) {
                while (finished < started) {
                    if (!pass_on()) return;
                }
                width = picture->width;
                height = picture->height;
                enlarger.emplace(model_file(), width, height);
            }
            enlarger->start(*picture);
            is_new[started] = true;
            ++at_once;
        }
        while (finished < started) {
            if (!pass_on()) return;
        }
    };

    std::vector<std::thread> threads;
    for (unsigned i = 0; i < count; ++i) threads.push_back(safely(read));
    std::thread writer = safely(write);
    threads.push_back(safely(enlarge));
    threads.back().join();
    threads.pop_back();
    writer.join();
    stop();
    for (std::thread& thread : threads) thread.join();
    in_use.close();
    std::error_code ignored;
    fs::remove(folder / "in-use", ignored);
    if (!why.empty()) throw std::runtime_error(why);
}

}  // namespace purple
