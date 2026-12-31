#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "formats/ini_file.h"
#include "runtime/machine.h"

namespace purple {

// The game reads its menus from files that say what is in each page, and what each button does.
// This lets us change them on their way to the game. There is one at most.
class MenuFiles {
public:
    explicit MenuFiles(Machine& machine);
    ~MenuFiles();
    MenuFiles(const MenuFiles&) = delete;
    MenuFiles& operator=(const MenuFiles&) = delete;

    // Called with the name of each menu that the game loads, such as "pause.ui.bni", and what is in
    // it. The language is the game's: EN, FR, DE, ES, IT or NL.
    using Change = std::function<void(std::string_view name, std::string_view language, IniLine& menu)>;
    void on_load(Change change) { changes_.push_back(std::move(change)); }

private:
    static void load(Cpu* c);

    Function original_;
    std::vector<Change> changes_;
};

}  // namespace purple
