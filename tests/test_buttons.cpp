// The buttons of each controller: their pictures, and their names in the game's texts.

#include <algorithm>
#include <set>
#include <string>

#include "check.h"
#include "core/pad_kind.h"
#include "textures/button_icons.h"
#include "textures/enlarge.h"
#include "textures/save_icon.h"

using namespace purple;

namespace {

void test_save_icon() {
    const Image icon = draw_save_icon();
    CHECK(icon.width == kSaveIconSize * kLarger && icon.height == kSaveIconSize * kLarger);
    CHECK(icon.rgba.size() == std::size_t{4} * icon.width * icon.height);
    const auto alpha = [&](std::size_t x, std::size_t y) { return icon.rgba[(y * icon.width + x) * 4 + 3]; };
    // Solid in the middle, and nothing reaches the edges: the game turns and stretches it.
    CHECK(alpha(icon.width / 2, icon.height / 2) == 255);
    for (std::size_t i = 0; i < icon.width; ++i) {
        CHECK(alpha(i, 0) == 0 && alpha(i, icon.height - 1) == 0 && alpha(0, i) == 0 && alpha(icon.width - 1, i) == 0);
    }
}

void test_pictures() {
    // Every letter of the game's font of buttons has one, and none of them touches another: smaller copies of the
    // picture would mix them.
    const std::string letters = "!\"#$%&'()*+,-./012";
    for (const PadKind kind : {PadKind::Xbox, PadKind::PlayStation, PadKind::Switch}) {
        const ButtonIcons icons = draw_button_icons(kind);
        CHECK(icons.picture.width == kIconsWidth * kLarger && icons.picture.height == kIconsHeight * kLarger);
        CHECK(icons.places.size() == letters.size());
        std::set<char> drawn;
        for (const ButtonIcon& icon : icons.places) {
            drawn.insert(icon.letter);
            CHECK(icon.x >= 1 && icon.x + icon.width <= kIconsWidth - 1);
            CHECK(icon.y >= 1 && icon.y + kIconHeight <= kIconsHeight - 1);
            for (const ButtonIcon& other : icons.places) {
                if (&other == &icon || other.y != icon.y) continue;
                CHECK(other.x >= icon.x + icon.width + 2 || icon.x >= other.x + other.width + 2);
            }
            // There is something in it.
            const auto at = [&](float x, float y) {
                return (static_cast<std::size_t>(y * kLarger) * icons.picture.width + static_cast<std::size_t>(x * kLarger)) * 4;
            };
            int seen = 0;
            for (float y = 0; y < kIconHeight; ++y) {
                for (float x = 0; x < icon.width; ++x) seen += icons.picture.rgba[at(icon.x + x, icon.y + y) + 3] > 128;
            }
            CHECK(seen > 10);
        }
        CHECK(std::ranges::equal(drawn, std::set<char>(letters.begin(), letters.end())));
        CHECK(icons.picture.rgba[3] == 0);
    }
    CHECK(draw_button_icons(PadKind::GameCube).places.empty());
}

void test_names() {
    const auto is = [](PadKind kind, const char* before, const char* after) {
        const std::string now = with_buttons_of(kind, before);
        return now == after && now.size() <= std::string(before).size();
    };
    CHECK(is(PadKind::GameCube, "Press START/PAUSE", "Press START/PAUSE"));
    CHECK(is(PadKind::Xbox, "Press START/PAUSE", "Press MENU"));
    CHECK(is(PadKind::PlayStation, "Pulsa START/PAUSE", "Pulsa OPTIONS"));
    CHECK(is(PadKind::Switch, "Druk op START/PAUSE", "Druk op +"));
    CHECK(is(PadKind::Xbox, "die START-Taste", "die MENU-Taste"));
    CHECK(is(PadKind::GameCube, "Use the C Stick to", "Use the C Stick to"));
    CHECK(is(PadKind::Xbox, "Use the C Stick to", "Use the R Stick to"));
    CHECK(is(PadKind::Switch, "Benutz den C-Stick", "Benutz den R-Stick"));
    CHECK(is(PadKind::PlayStation, "Usa el Stick C para", "Usa el Stick R para"));
    CHECK(is(PadKind::PlayStation, "Use the Control Stick", "Use the Control Stick"));
}

}  // namespace

int main() {
    test_save_icon();
    test_pictures();
    test_names();
    return check::finish();
}
