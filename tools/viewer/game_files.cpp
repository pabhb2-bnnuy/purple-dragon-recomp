#include "game_files.h"

#include "formats/ciso.h"
#include "formats/safe_path.h"

namespace purple {
namespace {

GameCubeDisc open_supported_disc(const std::filesystem::path& path) {
    GameCubeDisc disc(open_disc_image(path));
    if (disc.game_id() != "G6SE7D") {
        throw FormatError("this is \"" + disc.title() + "\" (" + disc.game_id() +
                          "). Purple Dragon Recomp needs the USA GameCube version, G6SE7D");
    }
    return disc;
}

SourcePtr open_data(const GameCubeDisc& disc) {
    const DiscFile* file = disc.find("data_gc.rkv");
    if (!file) throw FormatError("the disc image has no data_gc.rkv");
    return disc.open(*file);
}

}  // namespace

GameFiles::GameFiles(const std::filesystem::path& disc_image)
    : disc_(open_supported_disc(disc_image)), data_(open_data(disc_)) {}

std::vector<std::string> GameFiles::model_names() const {
    std::vector<std::string> names;
    for (const RkvEntry& entry : data_.entries()) {
        if (matches_pattern("*.mdl", entry.name)) {
            names.push_back(entry.name.substr(0, entry.name.size() - 4));
        }
    }
    return names;
}

Model GameFiles::model(const std::string& name) const {
    const RkvEntry* description = data_.find(name + ".mdl");
    const RkvEntry* geometry = data_.find(name + ".mdg");
    if (!description || !geometry) throw FormatError("there is no model called " + name);
    return parse_model(data_.read(*description), data_.read(*geometry));
}

Material GameFiles::material(const std::string& name) const {
    const RkvEntry* entry = data_.find(name + ".min");
    return entry ? parse_material(name, data_.read(*entry)) : default_material(name);
}

std::optional<Image> GameFiles::texture(const std::string& name) const {
    const RkvEntry* entry = data_.find(name + ".tex");
    if (!entry) return std::nullopt;
    return decode_texture(data_.read(*entry));
}

}  // namespace purple
