#include "app/texture_maker.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "app/upscaler.h"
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

bool TextureMaker::is_possible() { return Upscaler::has(EnlargeModel::Textures); }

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

    Upscaler upscaler(EnlargeModel::Textures, from, to);
    std::atomic<std::size_t> next = 0, done = 0;
    std::atomic<bool> failed = false;
    std::mutex mutex;
    std::string why;
    std::atomic<bool> ended = false;
    const auto finish = [&](std::size_t i) {
        const fs::path colours = to / file_of(i, false), alpha = to / file_of(i, true);
        while (!is_whole_png(colours) || (has_alpha[i] && !is_whole_png(alpha))) {
            if (must_stop() || failed) return;
            // Looks once more after it has ended.
            if (ended && !(is_whole_png(colours) && (!has_alpha[i] || is_whole_png(alpha)))) {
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
