#include "app/icon_painter.h"

#include <chrono>

#include "textures/bc7.h"

namespace purple {

std::shared_ptr<const LargeTexture> IconPainter::save_icon() {
    const Image picture = draw_save_icon();
    return std::make_shared<LargeTexture>(LargeTexture{picture.width, picture.height, pack_bc7(picture)});
}

const IconPainter::Icons* IconPainter::icons_of(PadKind kind) {
    std::shared_future<Icons>& icons = icons_[kind];
    if (!icons.valid()) {
        icons = std::async(std::launch::async, [kind]() -> Icons {
            if (kind == PadKind::GameCube) return {};
            ButtonIcons drawn = draw_button_icons(kind);
            const Image& picture = drawn.picture;
            return {std::move(drawn.places),
                    std::make_shared<LargeTexture>(LargeTexture{picture.width, picture.height, pack_bc7(picture)})};
        }).share();
    }
    return icons.wait_for(std::chrono::seconds(0)) == std::future_status::ready ? &icons.get() : nullptr;
}

}  // namespace purple
