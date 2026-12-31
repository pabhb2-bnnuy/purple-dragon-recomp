#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "game/menu_files.h"
#include "runtime/machine.h"

namespace purple {

// What the game shows in its picture. The original only knows the shapes of a normal and a wide
// television; this makes it work with any, and lets the player see more. There is one at most.
class Picture {
public:
    Picture(Machine& machine, MenuFiles& menus);
    ~Picture();
    Picture(const Picture&) = delete;
    Picture& operator=(const Picture&) = delete;

    // The width for each unit of height, from 4:3 up.
    void set_shape(float shape);
    // Degrees more than in the original, from top to bottom, except in the cutscenes: they were
    // made to be seen just as they are.
    void set_extra_view(int degrees) { extra_view_ = degrees; }
    // What to write in the corner of the picture. Nothing if it is empty.
    std::function<std::string()> corner_text;

private:
    static void draw_game(Cpu* c);
    static void draw_level(Cpu* c);
    static void set_projection(Cpu* c);
    static void draw_hud_item(Cpu* c);
    static void draw_video(Cpu* c);
    static void draw_video_frame(Cpu* c);
    void write_in_corner(Cpu* c, const std::string& text) const;

    Machine& machine_;
    Function draw_game_, draw_level_, set_projection_, draw_hud_item_, draw_video_, draw_video_frame_;
    float shape_ = 0;
    int extra_view_ = 0;
    bool in_level_ = false;
    bool video_covers_ = false;  // the one being drawn is behind a menu
};

}  // namespace purple
