#pragma once

#include <future>
#include <map>
#include <memory>
#include <vector>

#include "core/pad_kind.h"
#include "textures/button_icons.h"
#include "textures/texture_pack.h"

namespace purple {

// Draws the buttons of each controller, once, while the game goes on: it takes longer than a frame.
class IconPainter {
public:
    struct Icons {
        std::vector<ButtonIcon> places;
        std::shared_ptr<const LargeTexture> picture;  // null for GameCube: the game has its own
    };
    // The game's texture that they are instead of.
    static constexpr TextureName kReplaced{0x8E16472E23A60C59, kIconsWidth, kIconsHeight};

    // Null while they are not ready.
    [[nodiscard]] const Icons* icons_of(PadKind kind);

private:
    std::map<PadKind, std::shared_future<Icons>> icons_;
};

}  // namespace purple
