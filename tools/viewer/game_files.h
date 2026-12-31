#pragma once

#include <optional>
#include <string>
#include <vector>

#include "formats/gamecube_disc.h"
#include "formats/material.h"
#include "formats/model.h"
#include "formats/rkv.h"
#include "formats/texture.h"

namespace purple {

// The player's copy of the game, opened by name. Throws if it is not the supported version.
class GameFiles {
public:
    explicit GameFiles(const std::filesystem::path& disc_image);

    [[nodiscard]] std::vector<std::string> model_names() const;
    [[nodiscard]] Model model(const std::string& name) const;
    [[nodiscard]] Material material(const std::string& name) const;
    [[nodiscard]] std::optional<Image> texture(const std::string& name) const;

private:
    GameCubeDisc disc_;
    RkvArchive data_;
};

}  // namespace purple
