#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/pad_kind.h"
#include "runtime/machine.h"
#include "textures/button_icons.h"

namespace purple {

// The game tells the player which button to press with the letters of a font that has only buttons. This puts others in
// their place, and changes the few texts that call a button by its name. The picture of that font is for the renderer
// to change. There is one at most.
class ButtonPrompts {
public:
    explicit ButtonPrompts(Machine& machine);
    ~ButtonPrompts();
    ButtonPrompts(const ButtonPrompts&) = delete;
    ButtonPrompts& operator=(const ButtonPrompts&) = delete;

    // From the next frame on. With none, they are where the game has them.
    void show(PadKind kind, std::vector<ButtonIcon> places);

private:
    static void create_font(Cpu* c);
    static void destroy_font(Cpu* c);
    static void set_language(Cpu* c);
    void write_letters();
    void read_texts(Cpu& c);
    void write_texts();

    struct Text {
        std::uint32_t address;
        std::string own;
    };
    Machine& machine_;
    Function create_font_, destroy_font_, set_language_;
    PadKind kind_ = PadKind::GameCube;
    std::vector<ButtonIcon> places_;
    std::uint32_t font_ = 0, letters_ = 0;   // where they are in the game's memory, or 0
    std::vector<std::uint8_t> own_letters_;  // as they were
    std::vector<Text> texts_;
};

}  // namespace purple
