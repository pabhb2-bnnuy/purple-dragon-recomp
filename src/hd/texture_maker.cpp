#include "hd/texture_maker.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#include "core/hash_bytes.h"
#include "formats/ciso.h"
#include "formats/gamecube_disc.h"
#include "formats/rkv.h"
#include "formats/safe_path.h"
#include "formats/texture.h"
#include "model/texture_enlarger.h"
#include "textures/bc7.h"
#include "textures/enlarge.h"
#include "textures/sheets.h"

namespace purple {
namespace {

static_assert(kLarger == TextureEnlarger::kTimes, "the model is for one size");

constexpr Sheets kSheets{TextureEnlarger::kWidth, TextureEnlarger::kHeight, 32};

struct Missing {
    TextureName name;
    std::vector<std::uint8_t> file;
    Image image;
    std::atomic<std::size_t> pieces_left = 0;
};

std::deque<Missing> find_missing(const std::filesystem::path& disc_image, const TexturePack& pack) {
    const GameCubeDisc disc(open_disc_image(disc_image));
    std::set<TextureName> known;
    std::deque<Missing> missing;
    for (const DiscFile& file : disc.files()) {
        if (!matches_pattern("*.rkv", file.path)) continue;
        const RkvArchive archive(disc.open(file));
        for (const RkvEntry& entry : archive.entries()) {
            if (!matches_pattern("*.tex", entry.name)) continue;
            std::vector<std::uint8_t> bytes = archive.read(entry);
            const TextureFile texture = read_texture(bytes);
            const TextureName name{hash_bytes(texture.pixels), texture.width, texture.height};
            if (!known.insert(name).second || pack.has(name)) continue;
            Missing& one = missing.emplace_back();
            one.name = name;
            one.file = std::move(bytes);
        }
    }
    return missing;
}

// What goes to the model: the colours of a texture, or its alpha.
struct Part {
    Missing* texture;
    Image small, large;
    bool is_alpha;
    std::once_flag has_room;
};

// Some work for all the threads of the processor, and no more than what they can do soon: each one waiting keeps a
// sheet in memory.
class Helpers {
public:
    void do_soon(std::function<void()> work) {
        if (waiting_.size() > std::max(std::thread::hardware_concurrency(), 4u)) wait_for_one();
        waiting_.push_back(std::async(std::launch::async, std::move(work)));
    }
    // Both throw what the work has thrown.
    void wait_for_all() {
        while (!waiting_.empty()) wait_for_one();
    }

private:
    void wait_for_one() {
        std::future<void> first = std::move(waiting_.front());
        waiting_.pop_front();
        first.get();
    }
    std::deque<std::future<void>> waiting_;  // it waits for them when it goes
};

}  // namespace

void make_textures(const std::filesystem::path& disc, TexturePack& pack, const std::filesystem::path& model,
                   const Progress& progress) {
    std::deque<Missing> missing = find_missing(disc, pack);
    if (missing.empty()) return;
    if (!pack.can_grow()) throw std::runtime_error("another game is using their file");

    std::deque<Part> parts;
    {
        std::mutex mutex;
        Helpers helpers;
        for (Missing& one : missing) {
            helpers.do_soon([&] {
                one.image = decode_texture(one.file);
                ToEnlarge both = prepare_to_enlarge(one.image);
                const std::scoped_lock lock(mutex);
                parts.emplace_back(&one, std::move(both.colours), Image{}, false);
                if (both.alpha) parts.emplace_back(&one, std::move(*both.alpha), Image{}, true);
            });
        }
        helpers.wait_for_all();
    }
    std::vector<PictureSize> sizes;
    for (const Part& part : parts) sizes.push_back({part.small.width, part.small.height});
    const std::vector<Piece> pieces = lay_out(sizes, kSheets);
    for (const Piece& piece : pieces) ++parts[piece.picture].texture->pieces_left;
    const std::size_t sheets = pieces.back().sheet + 1;
    std::vector<std::span<const Piece>> in_sheet;
    for (auto from = pieces.begin(); from != pieces.end();) {
        const auto to = std::find_if(from, pieces.end(), [&](const Piece& piece) { return piece.sheet != from->sheet; });
        in_sheet.emplace_back(from, to);
        from = to;
    }

    const auto pack_texture = [&](const Missing& texture, Part& colours, Part* alpha) {
        const Image large = finish_enlarging(texture.image, colours.large, alpha ? &alpha->large : nullptr);
        if (!pack.add(texture.name, {large.width, large.height, pack_bc7(large)})) {
            throw std::runtime_error("the file of textures cannot be written");
        }
        colours.large = {};
        if (alpha) alpha->large = {};
    };
    // Both parts of a texture are one after the other.
    const auto finish_texture = [&](std::size_t i) {
        const std::size_t first = parts[i].is_alpha ? i - 1 : i;
        const bool has_alpha = first + 1 < parts.size() && parts[first + 1].is_alpha;
        pack_texture(*parts[first].texture, parts[first], has_alpha ? &parts[first + 1] : nullptr);
    };
    std::atomic<std::size_t> done = 0;
    const auto take_all = [&](const Image& sheet, std::size_t number) {
        for (const Piece& piece : in_sheet[number]) {
            Part& part = parts[piece.picture];
            std::call_once(part.has_room, [&] {
                part.large = {part.small.width * kLarger, part.small.height * kLarger, {}};
                part.large.rgba.resize(std::size_t{part.large.width} * part.large.height * 4);
            });
            take_from_sheet(sheet, piece, kSheets.overlap, kLarger, part.large);
            if (--part.texture->pieces_left == 0) finish_texture(piece.picture);
        }
        ++done;
    };

    TextureEnlarger enlarger(model);
    Helpers helpers;
    const auto take_one = [&](std::size_t number) {
        helpers.do_soon([&, number, sheet = std::make_shared<const Image>(enlarger.finish())] { take_all(*sheet, number); });
        progress(done, sheets);
    };
    for (std::size_t i = 0; i < sheets; ++i) {
        Image sheet{kSheets.width, kSheets.height, {}};
        sheet.rgba.resize(std::size_t{sheet.width} * sheet.height * 4);
        for (const Piece& piece : in_sheet[i]) put_in_sheet(parts[piece.picture].small, piece, sheet);
        if (i >= TextureEnlarger::kAtOnce) take_one(i - TextureEnlarger::kAtOnce);
        enlarger.start(sheet);
    }
    for (std::size_t i = sheets - std::min(sheets, TextureEnlarger::kAtOnce); i < sheets; ++i) take_one(i);
    helpers.wait_for_all();
}

}  // namespace purple
