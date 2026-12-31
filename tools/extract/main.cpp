// purple-extract: looks inside a GameCube disc image and unpacks its files.
#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "formats/ciso.h"
#include "formats/crc32.h"
#include "formats/gamecube_disc.h"
#include "formats/ini_file.h"
#include "formats/material.h"
#include "formats/model.h"
#include "formats/rkv.h"
#include "formats/safe_path.h"
#include "formats/texture.h"

namespace fs = std::filesystem;
using namespace purple;

namespace {

constexpr const char* kUsage =
    "purple-extract - looks inside a GameCube disc image (.ciso, .iso, .gcm)\n"
    "\n"
    "  purple-extract info    <image>                      which game it is, and its files\n"
    "  purple-extract list    <image> [pattern]            files inside the .rkv archives\n"
    "  purple-extract verify  <image>                      check every file, and that we can read it\n"
    "  purple-extract extract <image> <folder> [pattern]   unpack the disc and its archives\n"
    "\n"
    "A pattern matches file names: *.tex, A001_*. Quote it. Without one, everything matches.\n"
    "Extracted files are copyrighted game data: keep them to yourself.\n";

constexpr std::string_view kSupportedGame = "G6SE7D";

bool is_archive(const DiscFile& file) { return matches_pattern("*.rkv", file.path); }

void for_each_archive(const GameCubeDisc& disc,
                      const std::function<void(const DiscFile&, const RkvArchive&)>& visit) {
    for (const DiscFile& file : disc.files()) {
        if (is_archive(file)) {
            visit(file, RkvArchive(disc.open(file)));
        }
    }
}

void write_file(const fs::path& path, std::span<const std::uint8_t> data, bool append = false) {
    std::ofstream out(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

void copy_to_file(const ByteSource& source, const fs::path& path) {
    constexpr std::uint64_t kChunk = 8 * 1024 * 1024;
    write_file(path, {});
    for (std::uint64_t at = 0; at < source.size(); at += kChunk) {
        const auto count = static_cast<std::size_t>(std::min(kChunk, source.size() - at));
        write_file(path, source.read(at, count), true);
    }
}

int info(const GameCubeDisc& disc) {
    std::printf("Game      %s (revision %d) \"%s\"\n", disc.game_id().c_str(), disc.revision(),
                disc.title().c_str());
    std::printf("Supported %s\n", disc.game_id() == kSupportedGame ? "yes" : "no, needs G6SE7D (USA)");
    for (const DiscFile& file : disc.files()) {
        std::printf("%12llu  %s\n", static_cast<unsigned long long>(file.size), file.path.c_str());
    }
    return 0;
}

int list(const GameCubeDisc& disc, std::string_view pattern) {
    for_each_archive(disc, [&](const DiscFile& file, const RkvArchive& archive) {
        for (const RkvEntry& entry : archive.entries()) {
            if (matches_pattern(pattern, entry.name)) {
                std::printf("%10u  %08x  %s/%s\n", entry.size, entry.crc32, file.path.c_str(),
                            entry.name.c_str());
            }
        }
    });
    return 0;
}

struct Decoded {
    std::size_t textures = 0, materials = 0, models = 0, triangles = 0, inis = 0;
};

// Runs our readers on a file, if we have one for it. Throws FormatError if it is not understood.
void decode(const RkvArchive& archive, const RkvEntry& entry, std::span<const std::uint8_t> data,
            Decoded& decoded) {
    if (matches_pattern("*.tex", entry.name)) {
        decode_texture(data);
        ++decoded.textures;
    } else if (matches_pattern("*.min", entry.name)) {
        parse_material(entry.name, data);
        ++decoded.materials;
    } else if (matches_pattern("*.mdl", entry.name)) {
        const RkvEntry* geometry = archive.find(entry.name.substr(0, entry.name.size() - 1) + "g");
        if (!geometry) throw FormatError("no .mdg file");
        for (const ModelMesh& mesh : parse_model(data, archive.read(*geometry)).meshes) {
            decoded.triangles += mesh.indices.size() / 3;
        }
        ++decoded.models;
    } else if (matches_pattern("*.bni", entry.name)) {
        const std::vector<IniLine> lines = read_ini(data);
        if (lines.size() == 1 && read_ini(write_ini(lines)) != lines) {
            throw FormatError("it changes when we write it");
        }
        ++decoded.inis;
    }
}

int verify(const GameCubeDisc& disc) {
    std::size_t bad = 0;
    Decoded decoded;
    for_each_archive(disc, [&](const DiscFile& file, const RkvArchive& archive) {
        std::size_t bad_here = 0;
        for (const RkvEntry& entry : archive.entries()) {
            const auto data = archive.read(entry);
            if (crc32(data) != entry.crc32) {
                std::printf("DAMAGED  %s/%s\n", file.path.c_str(), entry.name.c_str());
                ++bad_here;
                continue;
            }
            try {
                decode(archive, entry, data, decoded);
            } catch (const FormatError& error) {
                std::printf("NOT UNDERSTOOD  %s: %s\n", entry.name.c_str(), error.what());
                ++bad;
            }
        }
        std::printf("%s: %zu files, %zu damaged\n", file.path.c_str(), archive.entries().size(),
                    bad_here);
        bad += bad_here;
    });
    std::printf("decoded %zu textures, %zu materials, %zu models (%zu triangles) and %zu .bni files\n",
                decoded.textures, decoded.materials, decoded.models, decoded.triangles, decoded.inis);
    return bad == 0 ? 0 : 1;
}

int extract(const GameCubeDisc& disc, const fs::path& folder, std::string_view pattern) {
    std::size_t written = 0, bad = 0;
    for (const DiscFile& file : disc.files()) {
        const fs::path target = safe_join(folder, file.path);
        if (!is_archive(file)) {
            if (matches_pattern(pattern, target.filename().string())) {
                fs::create_directories(target.parent_path());
                copy_to_file(*disc.open(file), target);
                ++written;
            }
            continue;
        }
        // data_gc.rkv unpacks into a folder called data_gc.
        fs::path inside = target;
        inside.replace_extension();
        const RkvArchive archive(disc.open(file));
        for (const RkvEntry& entry : archive.entries()) {
            if (!matches_pattern(pattern, entry.name)) {
                continue;
            }
            const auto data = archive.read(entry);
            if (crc32(data) != entry.crc32) {
                std::printf("DAMAGED, skipped  %s/%s\n", file.path.c_str(), entry.name.c_str());
                ++bad;
                continue;
            }
            const fs::path path = safe_join(inside, entry.name);
            fs::create_directories(path.parent_path());
            write_file(path, data);
            ++written;
        }
    }
    std::printf("%zu files written to %s\n", written, folder.string().c_str());
    return bad == 0 ? 0 : 1;
}

int run(const std::vector<std::string>& args) {
    const auto is = [&](std::string_view command, std::size_t least, std::size_t most) {
        return !args.empty() && args[0] == command && args.size() >= least && args.size() <= most;
    };
    const auto disc = [&] { return GameCubeDisc(open_disc_image(args[1])); };
    if (is("info", 2, 2)) return info(disc());
    if (is("list", 2, 3)) return list(disc(), args.size() > 2 ? args[2] : "*");
    if (is("verify", 2, 2)) return verify(disc());
    if (is("extract", 3, 4)) return extract(disc(), args[2], args.size() > 3 ? args[3] : "*");
    std::fputs(kUsage, stderr);
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run({argv + 1, argv + argc});
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
}
