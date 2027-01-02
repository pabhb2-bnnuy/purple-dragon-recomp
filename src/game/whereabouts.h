#pragma once

#include <string>

#include "runtime/machine.h"

namespace purple {

// Knows where the player is in the game. There is one at most.
class Whereabouts {
public:
    enum class Doing { Starting, InMenu, Playing, Watching };
    struct Now {
        Doing doing = Doing::Starting;
        std::string level;  // as the game calls it in its language, in UTF-8. Empty in the menu

        bool operator==(const Now&) const = default;
    };

    explicit Whereabouts(Machine& machine);
    ~Whereabouts();
    Whereabouts(const Whereabouts&) = delete;
    Whereabouts& operator=(const Whereabouts&) = delete;

    [[nodiscard]] const Now& now() const { return now_; }

private:
    static void update_menu(Cpu* c);
    static void update_game(Cpu* c);
    std::string level_title(Cpu* c) const;

    Function update_menu_, update_game_;
    std::uint32_t game_, texts_, text_count_;
    std::uint32_t chunk_ = 0;  // the part of a level that `now_` is about
    Now now_;
};

}  // namespace purple
