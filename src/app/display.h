#pragma once

#include <SDL3/SDL.h>

#include <optional>
#include <vector>

#include "core/settings.h"
#include "graphics/gx_renderer.h"

namespace purple {

// Keeps the window, and how the picture goes in it, as the settings say.
class Display {
public:
    Display(SDL_Window* window, GxRenderer& renderer) : window_(window), renderer_(renderer) {}

    // Whether something has to change.
    [[nodiscard]] bool is_behind(const Settings& settings) const;
    // Changes it. Only while there is nothing being drawn. The window waits a little after the last
    // change, so that the player can go past a choice without the screen going to it.
    void update(const Settings& settings);
    // The window does not wait.
    void hurry() { in_a_hurry_ = true; }
    // The size that the player has given to the window with the mouse, once.
    [[nodiscard]] std::optional<Resolution> new_window_size();

    // The shape of the picture, with those settings and the window as it is.
    [[nodiscard]] float shape(const Settings& settings) const;

    // About the screen where the window is.
    [[nodiscard]] Resolution screen_size() const;
    [[nodiscard]] int refresh_rate() const;
    // Those that it can have, and other usual ones that fit in it.
    [[nodiscard]] std::vector<Resolution> resolutions() const;

private:
    // What the window depends on.
    struct Place {
        WindowMode mode = WindowMode::Window;
        Resolution size;
        bool operator==(const Place&) const = default;
    };
    [[nodiscard]] static Place place_for(const Settings& settings);
    [[nodiscard]] GxView view_for(const Settings& settings) const;
    void change_window(const Place& place);

    SDL_Window* window_;
    GxRenderer& renderer_;
    Place place_, wanted_;
    Uint64 change_at_ = 0;
    GxView view_;
    bool vsync_ = true, started_ = false, in_a_hurry_ = false;
};

}  // namespace purple
