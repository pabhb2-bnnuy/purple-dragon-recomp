#include "app/texture_maker.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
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

struct Missing {
    int line = 0;
    std::string file;
    TextureName name;
    Image image;
};

std::vector<Missing> find_missing(const fs::path& disc_image, const TexturePack& pack) {
    const GameCubeDisc disc(open_disc_image(disc_image));
    std::set<TextureName> known;
    std::vector<Missing> missing;
    for (const DiscFile& file : disc.files()) {
        if (!matches_pattern("*.rkv", file.path)) continue;
        const RkvArchive archive(disc.open(file));
        for (const RkvEntry& entry : archive.entries()) {
            if (!matches_pattern("*.tex", entry.name)) continue;
            const std::vector<std::uint8_t> bytes = archive.read(entry);
            const TextureFile texture = read_texture(bytes);
            const TextureName name{hash_bytes(texture.pixels), texture.width, texture.height};
            if (!known.insert(name).second || pack.has(name)) continue;
            missing.push_back({place_in_line(entry.name), entry.name, name, decode_texture(bytes)});
        }
    }
    std::ranges::stable_sort(missing, {}, [](const Missing& one) {
        return std::pair(one.line, std::size_t{one.image.width} * one.image.height);
    });
    return missing;
}

}  // namespace

void make_textures(const fs::path& disc, TexturePack& pack, const fs::path& work_folder, const Progress& progress) {
    const std::vector<Missing> missing = find_missing(disc, pack);
    if (missing.empty()) return;
    if (!Upscaler::is_there()) throw std::runtime_error("the program that makes them is missing (upscaler)");
    if (!pack.can_grow()) throw std::runtime_error("another game is using their file");
    fs::remove_all(work_folder);  // ours, with only what is below
    const fs::path from = work_folder / "small", to = work_folder / "large";
    fs::create_directories(from);
    fs::create_directories(to);
    const auto file_of = [](std::size_t i, bool alpha) {
        std::array<char, 24> name{};
        std::snprintf(name.data(), name.size(), "%05zu%s.png", i, alpha ? "_alpha" : "");
        return std::string(name.data());
    };
    std::vector<bool> has_alpha;
    for (std::size_t i = 0; i < missing.size(); ++i) {
        ToEnlarge parts = prepare_to_enlarge(missing[i].image);
        write_png(parts.colours, from / file_of(i, false));
        has_alpha.push_back(parts.alpha.has_value());
        if (parts.alpha) write_png(*parts.alpha, from / file_of(i, true));
    }

    std::optional<Upscaler> upscaler(std::in_place, from, to);
    // Large ones take longer, so what is told is how many pixels are done.
    const auto pixels_of = [](const Image& image) { return std::size_t{image.width} * image.height; };
    std::size_t all_pixels = 0;
    for (const Missing& one : missing) all_pixels += pixels_of(one.image);
    std::atomic<std::size_t> next = 0, done = 0, done_pixels = 0;
    std::atomic<bool> failed = false;
    std::mutex mutex;
    std::string why;
    std::atomic<bool> ended = false;
    const auto finish = [&](std::size_t i) {
        const fs::path colours = to / file_of(i, false), alpha = to / file_of(i, true);
        while (!is_whole_png(colours) || (has_alpha[i] && !is_whole_png(alpha))) {
            if (failed) return;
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
        if (!pack.add(missing[i].name, {large.width, large.height, pack_bc7(large)})) {
            throw std::runtime_error("the file of textures cannot be written");
        }
        for (const fs::path& folder : {from, to}) {
            fs::remove(folder / file_of(i, false));
            fs::remove(folder / file_of(i, true));
        }
        done_pixels += pixels_of(missing[i].image);
        ++done;
    };
    std::vector<std::thread> helpers;
    for (unsigned i = 0; i < std::max(std::thread::hardware_concurrency(), 1u); ++i) {
        helpers.emplace_back([&] {
            try {
                for (std::size_t at = next++; at < missing.size() && !failed; at = next++) finish(at);
            } catch (const std::exception& error) {
                const std::scoped_lock lock(mutex);
                if (!failed) why = error.what();
                failed = true;
            }
        });
    }
    while (done < missing.size() && !failed) {
        ended = upscaler->has_ended();
        progress(done_pixels, all_pixels);
        SDL_Delay(50);
    }
    for (std::thread& helper : helpers) helper.join();
    if (failed) throw std::runtime_error(why);
    upscaler.reset();
    std::error_code ignored;
    fs::remove_all(work_folder, ignored);
}

}  // namespace purple
