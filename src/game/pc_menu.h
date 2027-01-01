#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "game/menu_files.h"
#include "runtime/machine.h"

namespace purple {

// An option of ours, with what it can be. Texts are in the character set of the game's font, which
// is Windows-1252.
struct MenuOption {
    std::string text;
    std::vector<std::string> choices;
    std::function<int()> chosen;  // which choice it is now
    std::function<void(int)> choose;
};

struct MenuPage {
    std::string title;
    std::vector<MenuOption> options;  // up to 10 fit
};

// A page of our options in the game's own Options menu, in the main menu and in the pause. It is
// written as the game's own pages are, so it has the same letters, sounds and controls. There is one
// at most.
class PcMenu {
public:
    // `page` is called whenever the game loads the menu, with its language: EN, FR, DE, ES, IT, NL.
    PcMenu(Machine& machine, MenuFiles& menus, std::function<MenuPage(std::string_view language)> page);
    ~PcMenu();
    PcMenu(const PcMenu&) = delete;
    PcMenu& operator=(const PcMenu&) = delete;

private:
    static void run_command(Cpu* c);
    static void update_choices(Cpu* c);
    [[nodiscard]] double obey(std::string_view command);

    MenuPage page_;  // the one that the game has now
    Function run_command_, update_choices_;
};

}  // namespace purple
