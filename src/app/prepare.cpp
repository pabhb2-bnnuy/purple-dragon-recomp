#include "app/prepare.h"

#define NOMINMAX
#include <windows.h>
//
#include <io.h>

#include <chrono>
#include <cstdio>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>

#include "app/texture_maker.h"
#include "app/video_maker.h"

namespace purple {
namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) { return std::chrono::duration<double>(Clock::now() - start).count(); }

// The PC does not go to sleep meanwhile. And if the window is closed, the programs that we have started go with us.
class LongWork {
public:
    LongWork() : group_(CreateJobObjectW(nullptr, nullptr)) {
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION how{};
        how.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!group_) return;
        SetInformationJobObject(group_, JobObjectExtendedLimitInformation, &how, sizeof how);
        AssignProcessToJobObject(group_, GetCurrentProcess());
    }
    // The group is left open on purpose: closing it would end this program.
    ~LongWork() { SetThreadExecutionState(ES_CONTINUOUS); }
    LongWork(const LongWork&) = delete;
    LongWork& operator=(const LongWork&) = delete;

private:
    HANDLE group_;
};

// How far it is, always in the same line, if it is a window and not a file.
class Teller {
public:
    explicit Teller(std::string what) : what_(std::move(what)) {}
    void tell(std::size_t done, std::size_t all) {
        was_told_ = true;
        if (!first_) {
            first_ = done;
            start_ = Clock::now();
        }
        const double seconds = seconds_since(start_);
        std::string text = what_ + ": " + std::to_string(done * 100 / all) + "%";
        if (seconds > 5 && done > *first_) {  // before, it would be a guess
            const double left = static_cast<double>(all - done) * seconds / static_cast<double>(done - *first_);
            const int minutes = static_cast<int>(left / 60 + 0.5);
            text += minutes < 1 ? ", less than a minute left" : ", about " + std::to_string(minutes) + " min left";
        }
        if (_isatty(_fileno(stdout))) std::printf("\r  %-60s", text.c_str());
    }
    void end() const {
        if (was_told_) std::printf("\r  %-60s\n", (what_ + ": ready").c_str());
    }

private:
    std::string what_;
    bool was_told_ = false;
    std::optional<std::size_t> first_;
    Clock::time_point start_;
};

bool make(const char* what, const std::function<void(const Progress&)>& work) {
    Teller teller(what);
    try {
        work([&](std::size_t done, std::size_t all) { teller.tell(done, all); });
        teller.end();
        return true;
    } catch (const std::exception& error) {
        std::printf("\n  %s: %s. The game will use its own.\n", what, error.what());
        return false;
    }
}

}  // namespace

bool make_hd_files(const std::filesystem::path& disc, const std::filesystem::path& folder) {
    const LongWork long_work;
    const Clock::time_point start = Clock::now();
    std::filesystem::create_directories(folder);
    TexturePack pack(folder / "hd-textures.bin");
    const bool has_textures = make("HD textures", [&](const Progress& progress) {
        make_textures(disc, pack, folder / "making-textures", progress);
    });
    const bool has_videos = make("HD videos", [&](const Progress& progress) {
        make_videos(disc, VideoFolder(folder / "hd-videos"), progress);
    });
    std::printf("  HD textures and videos: %.0f s\n", seconds_since(start));
    return has_textures && has_videos;
}

}  // namespace purple
