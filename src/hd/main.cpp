// Makes the HD textures and videos of the game, while it is installed. It is not part of the game, and is ready long
// before it: so both can be made at once.
#define NOMINMAX
#include <windows.h>
//
#include <io.h>
#include <shlobj.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "hd/texture_maker.h"
#include "hd/video_maker.h"

using namespace purple;

namespace {

namespace fs = std::filesystem;

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) { return std::chrono::duration<double>(Clock::now() - start).count(); }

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

// Where the game keeps its things: Saved Games/Purple Dragon Recomp.
fs::path usual_folder() {
    PWSTR path = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_SavedGames, KF_FLAG_CREATE, nullptr, &path);
    const fs::path folder = SUCCEEDED(result) ? path : L"";
    CoTaskMemFree(path);
    if (folder.empty()) throw std::runtime_error("there is no folder for saved games: use --saves");
    return folder / "Purple Dragon Recomp";
}

fs::path models_folder() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return fs::path(path).parent_path() / "models";
}

int run(const fs::path& disc, const fs::path& folder) {
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);  // the PC does not go to sleep meanwhile
    const Clock::time_point start = Clock::now();
    fs::create_directories(folder);
    TexturePack pack(folder / "hd-textures.bin");
    const bool has_textures = make("HD textures", [&](const Progress& progress) {
        make_textures(disc, pack, models_folder() / "hdcube-x4.bin", progress);
    });
    const bool has_videos = make("HD videos", [&](const Progress& progress) {
        make_videos(disc, VideoFolder(folder / "hd-videos"), models_folder() / "realesr-animevideov3.bin", progress);
    });
    std::printf("  HD textures and videos: %.0f s\n", seconds_since(start));
    return has_textures && has_videos ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        const bool has_folder = argc == 4 && std::wstring_view(argv[2]) == L"--saves";
        if (argc == 2 || has_folder) return run(argv[1], has_folder ? fs::path(argv[3]) : usual_folder());
        std::printf("purple-hd-maker <disc image> [--saves <folder>]\n"
                    "Makes the HD textures and videos that are missing. The folder is that of the saved games.\n");
    } catch (const std::exception& error) {
        std::printf("  %s\n", error.what());
    }
    return 1;
}
