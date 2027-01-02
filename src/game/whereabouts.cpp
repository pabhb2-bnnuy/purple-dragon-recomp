#include "game/whereabouts.h"

#include "core/game_text.h"
#include "game/film_camera.h"

namespace purple {
namespace {

Whereabouts* g_whereabouts = nullptr;

// Where the game keeps the level, the part of it where he is, the level of that part, and the number of its title.
constexpr std::uint32_t kLevel = 0x32C, kChunk = 0x24, kLevelInfo = 4, kTitle = 0x10;

}  // namespace

Whereabouts::Whereabouts(Machine& machine)
    : update_menu_(machine.running("FrontEnd_Update__Fv")), update_game_(machine.running("InGame_Update__Fv")),
      game_(machine.symbol("gb")), texts_(machine.symbol("gpTranslation_StringArray")),
      text_count_(machine.symbol("gNmbrOfStrings")) {
    machine.replace("FrontEnd_Update__Fv", update_menu);
    machine.replace("InGame_Update__Fv", update_game);
    g_whereabouts = this;
}

Whereabouts::~Whereabouts() { g_whereabouts = nullptr; }

void Whereabouts::update_menu(Cpu* c) {
    Whereabouts& self = *g_whereabouts;
    self.update_menu_(c);
    self.chunk_ = 0;
    self.now_ = {Doing::InMenu, {}};
}

void Whereabouts::update_game(Cpu* c) {
    Whereabouts& self = *g_whereabouts;
    self.update_game_(c);
    const std::uint32_t level = load32(c, self.game_ + kLevel), chunk = level ? load32(c, level + kChunk) : 0;
    if (!chunk) return;
    self.now_.doing = is_cutscene() ? Doing::Watching : Doing::Playing;
    if (chunk == self.chunk_) return;
    self.chunk_ = chunk;
    self.now_.level = self.level_title(c);
}

std::string Whereabouts::level_title(Cpu* c) const {
    const std::uint32_t info = load32(c, chunk_ + kLevelInfo), title = info ? load32(c, info + kTitle) : 0;
    if (title == 0 || title >= load32(c, text_count_)) return {};
    const std::uint32_t text = load32(c, load32(c, texts_) + title * 4);
    return text ? from_game_text(read_text(text)) : std::string();
}

}  // namespace purple
