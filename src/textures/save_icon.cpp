#include "textures/save_icon.h"

#include "textures/canvas.h"

namespace purple {

Image draw_save_icon() {
    constexpr Colour kViolet{0.50f, 0.20f, 0.80f}, kGold{0.95f, 0.70f, 0.18f}, kHole{0.16f, 0.06f, 0.28f},
        kPaper{0.96f, 0.92f, 0.82f}, kInk{0.62f, 0.50f, 0.70f};
    constexpr int kSize = static_cast<int>(kSaveIconSize);
    Image picture{kSaveIconSize * kLarger, kSaveIconSize * kLarger, {}};
    picture.rgba.resize(std::size_t{4} * picture.width * picture.height);
    Canvas canvas(picture, 0, 0, kSize, kSize);

    canvas.button(polygon({{-20, -20}, {13, -20}, {20, -13}, {20, 20}, {-20, 20}}, 3), kViolet, 4);
    // The metal piece, with its hole.
    canvas.fill(moved(box(26, 17, {1, 1, 3, 3}), {-1, -14.2f}), kHole);
    canvas.mould(moved(box(23, 15.5f, {1, 1, 2.5f, 2.5f}), {-1, -14.7f}), kGold, 2.5f);
    canvas.fill(moved(box(6, 10.5f, {1, 1, 1, 1}), {5, -14.7f}), kHole);
    // The label.
    canvas.fill(moved(box(33, 22, {3, 3, 1, 1}), {0, 11.7f}), kHole);
    canvas.fill(moved(box(31, 20.5f, {2.5f, 2.5f, 1, 1}), {0, 12.2f}), kPaper);
    for (const float y : {7.5f, 12.5f, 17.5f}) canvas.fill(strokes({{{-11, y}, {11, y}}}, 1.8f), kInk);
    return picture;
}

}  // namespace purple
