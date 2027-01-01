#include "app/texture_maker.h"

#include <SDL3/SDL.h>
#include <share.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/hash_bytes.h"
#include "formats/ciso.h"
#include "formats/gamecube_disc.h"
#include "formats/rkv.h"
#include "formats/safe_path.h"
#include "formats/texture.h"
#include "textures/bc7.h"
#include "textures/enlarge.h"

namespace purple {
namespace {

namespace fs = std::filesystem;

std::string to_text(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

fs::path tool_folder() {
    const std::string_view base = SDL_GetBasePath() ? SDL_GetBasePath() : "";
    return fs::path(std::u8string(base.begin(), base.end())) / "upscaler";
}

struct Destroy {
    void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
};
using Surface = std::unique_ptr<SDL_Surface, Destroy>;

void write_png(Image& image, const fs::path& path) {
    const Surface surface(SDL_CreateSurfaceFrom(static_cast<int>(image.width), static_cast<int>(image.height),
                                                SDL_PIXELFORMAT_RGBA32, image.rgba.data(),
                                                static_cast<int>(image.width * 4)));
    const Surface opaque(surface ? SDL_ConvertSurface(surface.get(), SDL_PIXELFORMAT_RGB24) : nullptr);
    if (!opaque || !SDL_SavePNG(opaque.get(), to_text(path).c_str())) throw std::runtime_error(SDL_GetError());
}

Image read_png(const fs::path& path) {
    const Surface file(SDL_LoadPNG(to_text(path).c_str()));
    const Surface surface(file ? SDL_ConvertSurface(file.get(), SDL_PIXELFORMAT_RGBA32) : nullptr);
    if (!surface) throw std::runtime_error(SDL_GetError());
    Image image{static_cast<std::uint32_t>(surface->w), static_cast<std::uint32_t>(surface->h), {}};
    const std::size_t row = std::size_t{image.width} * 4;
    image.rgba.resize(row * image.height);
    for (std::size_t y = 0; y < image.height; ++y) {
        std::memcpy(&image.rgba[y * row],
                    static_cast<const std::uint8_t*>(surface->pixels) + y * static_cast<std::size_t>(surface->pitch), row);
    }
    return image;
}

// The other program may still be writing it: then it cannot be opened like this. All PNG files end alike.
bool is_whole(const fs::path& path) {
    constexpr std::string_view kEnd = "IEND\xAE\x42\x60\x82";
    std::ifstream file(path, std::ios::binary, _SH_DENYWR);
    std::array<char, kEnd.size()> end{};
    return file && file.seekg(-static_cast<std::streamoff>(kEnd.size()), std::ios::end) &&
           file.read(end.data(), end.size()) && std::string_view(end.data(), end.size()) == kEnd;
}

// The program, which is gone when this is.
class Upscaler {
public:
    Upscaler(const fs::path& from, const fs::path& to) {
        const fs::path folder = tool_folder();
        const std::array<std::string, 11> words{to_text(folder / "realesrgan-ncnn-vulkan.exe"), "-i", to_text(from),
                                                "-o", to_text(to), "-m", to_text(folder / "models"), "-n", "fp16",
                                                "-s", std::to_string(kLarger)};
        std::array<const char*, words.size() + 1> arguments{};
        for (std::size_t i = 0; i < words.size(); ++i) arguments[i] = words[i].c_str();
        const SDL_PropertiesID about = SDL_CreateProperties();
        SDL_SetPointerProperty(about, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, arguments.data());
        SDL_SetBooleanProperty(about, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
        process_ = SDL_CreateProcessWithProperties(about);
        SDL_DestroyProperties(about);
        if (!process_) throw std::runtime_error(SDL_GetError());
    }
    ~Upscaler() {
        if (!has_ended()) {
            SDL_KillProcess(process_, true);
            SDL_WaitProcess(process_, true, nullptr);
        }
        SDL_DestroyProcess(process_);
    }
    Upscaler(const Upscaler&) = delete;
    Upscaler& operator=(const Upscaler&) = delete;

    [[nodiscard]] bool has_ended() {
        if (!ended_) ended_ = SDL_WaitProcess(process_, false, nullptr);
        return ended_;
    }

private:
    SDL_Process* process_ = nullptr;
    bool ended_ = false;
};

// First what is always seen: the menus, the letters, and Spyro.
int place_in_line(std::string_view name) {
    constexpr std::array<std::string_view, 7> kFirst{"font*", "ui_*", "FE*", "hud*", "A001_*", "A002_*", "FX*"};
    for (std::size_t i = 0; i < kFirst.size(); ++i) {
        if (matches_pattern(kFirst[i], name)) return static_cast<int>(i);
    }
    return static_cast<int>(kFirst.size());
}

}  // namespace

struct TextureMaker::Missing {
    int line = 0;
    std::string file;
    TextureName name;
    Image image;
};

TextureMaker::TextureMaker(fs::path disc, TexturePack& pack, fs::path work_folder)
    : disc_(std::move(disc)), folder_(std::move(work_folder)), pack_(pack) {}

TextureMaker::~TextureMaker() {
    {
        const std::scoped_lock lock(mutex_);
        ended_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

bool TextureMaker::is_possible() {
    std::error_code ignored;
    const fs::path folder = tool_folder();
    return fs::exists(folder / "realesrgan-ncnn-vulkan.exe", ignored) && fs::exists(folder / "models/fp16.bin", ignored);
}

void TextureMaker::want(bool wanted) {
    if (wanted_ == wanted) return;
    {
        const std::scoped_lock lock(mutex_);
        wanted_ = wanted;
    }
    changed_.notify_all();
    if (wanted && !thread_.joinable() && pack_.can_grow() && is_possible()) thread_ = std::thread([this] { work(); });
}

std::vector<TextureMaker::Missing> TextureMaker::find_missing(std::size_t& all) const {
    const GameCubeDisc disc(open_disc_image(disc_));
    std::set<TextureName> known;
    std::vector<Missing> missing;
    for (const DiscFile& file : disc.files()) {
        if (!matches_pattern("*.rkv", file.path)) continue;
        const RkvArchive archive(disc.open(file));
        for (const RkvEntry& entry : archive.entries()) {
            if (must_stop()) return {};
            if (!matches_pattern("*.tex", entry.name)) continue;
            const std::vector<std::uint8_t> bytes = archive.read(entry);
            const TextureFile texture = read_texture(bytes);
            const TextureName name{hash_bytes(texture.pixels), texture.width, texture.height};
            if (!known.insert(name).second || pack_.has(name)) continue;
            missing.push_back({place_in_line(entry.name), entry.name, name, decode_texture(bytes)});
        }
    }
    all = known.size();
    std::ranges::stable_sort(missing, {}, [](const Missing& one) {
        return std::pair(one.line, std::size_t{one.image.width} * one.image.height);
    });
    return missing;
}

void TextureMaker::make(const std::vector<Missing>& missing) {
    const fs::path from = folder_ / "small", to = folder_ / "large";
    fs::create_directories(from);
    fs::create_directories(to);
    const auto file_of = [](std::size_t i, bool alpha) {
        std::array<char, 24> name{};
        std::snprintf(name.data(), name.size(), "%05zu%s.png", i, alpha ? "_alpha" : "");
        return std::string(name.data());
    };
    std::vector<bool> has_alpha;
    for (std::size_t i = 0; i < missing.size(); ++i) {
        if (must_stop()) return;
        ToEnlarge parts = prepare_to_enlarge(missing[i].image);
        write_png(parts.colours, from / file_of(i, false));
        has_alpha.push_back(parts.alpha.has_value());
        if (parts.alpha) write_png(*parts.alpha, from / file_of(i, true));
    }

    Upscaler upscaler(from, to);
    std::atomic<std::size_t> next = 0, done = 0;
    std::atomic<bool> failed = false;
    std::mutex mutex;
    std::string why;
    std::atomic<bool> ended = false;
    const auto finish = [&](std::size_t i) {
        const fs::path colours = to / file_of(i, false), alpha = to / file_of(i, true);
        while (!is_whole(colours) || (has_alpha[i] && !is_whole(alpha))) {
            if (must_stop() || failed) return;
            // Looks once more after it has ended.
            if (ended && !(is_whole(colours) && (!has_alpha[i] || is_whole(alpha)))) {
                throw std::runtime_error("the upscaler could not make it larger");
            }
            SDL_Delay(50);
        }
        const Image large_colours = read_png(colours);
        std::optional<Image> large_alpha;
        if (has_alpha[i]) large_alpha = read_png(alpha);
        const Image large = finish_enlarging(missing[i].image, large_colours, large_alpha ? &*large_alpha : nullptr);
        if (!pack_.add(missing[i].name, {large.width, large.height, pack_bc7(large)})) {
            throw std::runtime_error("the file of textures cannot be written");
        }
        for (const fs::path& folder : {from, to}) {
            fs::remove(folder / file_of(i, false));
            fs::remove(folder / file_of(i, true));
        }
        ++done;
    };
    // A few threads, which only use what the game leaves.
    std::vector<std::thread> helpers;
    for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency() / 4, 1u, 4u); ++i) {
        helpers.emplace_back([&] {
            SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
            try {
                for (std::size_t at = next++; at < missing.size() && !must_stop() && !failed; at = next++) finish(at);
            } catch (const std::exception& error) {
                const std::scoped_lock lock(mutex);
                if (!failed) why = error.what();
                failed = true;
            }
        });
    }
    while (done < missing.size() && !must_stop() && !failed) {
        ended = upscaler.has_ended();
        progress_ = static_cast<int>(done * 100 / missing.size());
        SDL_Delay(50);
    }
    for (std::thread& helper : helpers) helper.join();
    if (failed) throw std::runtime_error(why);
}

void TextureMaker::work() {
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    std::error_code ignored;
    try {
        while (!ended_) {
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock, [this] { return ended_ || wanted_; });
            }
            const Uint64 start = SDL_GetTicks();
            std::size_t all = 0;
            const std::vector<Missing> missing = find_missing(all);
            if (must_stop()) continue;
            if (missing.empty()) break;
            progress_ = 0;
            make(missing);
            progress_ = -1;
            fs::remove_all(folder_, ignored);  // ours, with only what is above
            if (must_stop()) continue;
            std::printf("made %zu of %zu large textures in %.0f s\n", missing.size(), all,
                        static_cast<double>(SDL_GetTicks() - start) / 1000);
            break;
        }
    } catch (const std::exception& error) {
        std::printf("large textures: %s\n", error.what());
    }
    progress_ = -1;
    fs::remove_all(folder_, ignored);
}

}  // namespace purple
