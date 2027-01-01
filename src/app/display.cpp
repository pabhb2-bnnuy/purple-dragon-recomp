#include "app/display.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace purple {
namespace {

constexpr Uint64 kWait = 700;  // milliseconds

constexpr std::array kUsualSizes{Resolution{640, 480},   Resolution{800, 600},   Resolution{1024, 768},
                                 Resolution{1280, 720},  Resolution{1280, 800},  Resolution{1280, 960},
                                 Resolution{1600, 900},  Resolution{1920, 1080}, Resolution{1920, 1200},
                                 Resolution{2560, 1080}, Resolution{2560, 1440}, Resolution{3440, 1440},
                                 Resolution{3840, 2160}};

}  // namespace

Display::Place Display::place_for(const Settings& settings) {
    return {settings.mode, settings.mode == WindowMode::Window ? settings.window : settings.screen};
}

float Display::shape(const Settings& settings) const {
    if (settings.shape != 0) return settings.shape;
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);
    if (width <= 0 || height <= 0) return kNarrowestShape;
    return std::clamp(static_cast<float>(width) / static_cast<float>(height), kNarrowestShape, kWidestShape);
}

GxView Display::view_for(const Settings& settings) const {
    GxView view;
    view.shape = shape(settings);
    // Together: 1, 4, 8 or 16 places of each pixel on the screen.
    view.enlarged = settings.antialiasing > 1 ? 2 : 1;
    view.samples = settings.antialiasing > 2 ? 1 << (settings.antialiasing - 2) : 1;
    if (settings.fsr != FsrMode::Off && renderer_.has_fsr()) {
        view.enlarged = view.samples = 1;
        view.fsr = std::array{1.0f, 1.5f, 1.7f, 2.0f}.at(static_cast<std::size_t>(settings.fsr_quality));
        view.generates = settings.fsr == FsrMode::Generative;
    }
    const Enhancements added = enhancements(settings);
    view.soft_particles = added.soft_particles;
    view.contact_shadows = added.contact_shadows;
    view.soft_shadows = added.soft_shadows;
    view.smooth_glow = added.smooth_glow;
    view.rich_light = added.rich_light;
    view.sun_rays = added.sun_rays;
    view.bounced_light = added.bounced_light;
    view.reflections = added.reflections;
    view.film_focus = added.film_focus;
    view.hot_air = added.hot_air;
    view.rich_colours = added.rich_colours;
    view.sun_shadows = added.sun_shadows;
    view.live_air = added.live_air;
    view.living_ground = added.living_ground;
    view.round_models = added.round_models;
    view.deep_light = added.deep_light;
    view.fine_spyro = added.fine_spyro;
    view.hd_textures = added.hd_textures;
    if (settings.mode != WindowMode::Window && place_.mode == settings.mode) {
        view.width = static_cast<std::uint32_t>(settings.screen.width);
        view.height = static_cast<std::uint32_t>(settings.screen.height);
    }
    return view;
}

bool Display::is_behind(const Settings& settings) const {
    if (!started_ || settings.vsync != vsync_ || view_for(settings) != view_) return true;
    const Place place = place_for(settings);
    return place != wanted_ || (place != place_ && SDL_GetTicks() >= change_at_);
}

void Display::update(const Settings& settings) {
    const Place place = place_for(settings);
    if (place != wanted_) change_at_ = SDL_GetTicks() + kWait;
    wanted_ = place;
    if (!started_ || (place != place_ && (in_a_hurry_ || SDL_GetTicks() >= change_at_))) change_window(place);
    in_a_hurry_ = false;
    if (!started_ || settings.vsync != vsync_) renderer_.set_vsync(settings.vsync);
    vsync_ = settings.vsync;
    view_ = view_for(settings);
    renderer_.set_view(view_);
    started_ = true;
}

void Display::change_window(const Place& place) {
    if (place.mode == WindowMode::Window) {
        SDL_SetWindowFullscreen(window_, false);
        SDL_SyncWindow(window_);
        if (place_.mode == WindowMode::Window) SDL_RestoreWindow(window_);
        SDL_SetWindowSize(window_, place.size.width, place.size.height);
        SDL_SyncWindow(window_);
        // In the middle, but with its title where the mouse can reach it.
        const SDL_DisplayID screen = SDL_GetDisplayForWindow(window_);
        SDL_SetWindowPosition(window_, static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(screen)),
                              static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(screen)));
        SDL_SyncWindow(window_);
        SDL_Rect free{};
        int x = 0, y = 0, title = 0;
        SDL_GetWindowPosition(window_, &x, &y);
        SDL_GetWindowBordersSize(window_, &title, nullptr, nullptr, nullptr);
        if (SDL_GetDisplayUsableBounds(screen, &free) && y < free.y + title) {
            SDL_SetWindowPosition(window_, x, free.y + title);
        }
    } else {
        SDL_DisplayMode mode{};
        const Resolution size = place.size == Resolution{} ? screen_size() : place.size;
        const bool changes_screen =
            place.mode == WindowMode::Fullscreen &&
            SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window_), size.width, size.height, 0,
                                                true, &mode);
        SDL_SetWindowFullscreenMode(window_, changes_screen ? &mode : nullptr);
        SDL_SetWindowFullscreen(window_, true);
    }
    SDL_SyncWindow(window_);
    // The game has nothing to point at.
    place.mode == WindowMode::Window ? SDL_ShowCursor() : SDL_HideCursor();
    place_ = place;
}

std::optional<Resolution> Display::new_window_size() {
    constexpr SDL_WindowFlags kOther = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED;
    if (place_.mode != WindowMode::Window || wanted_ != place_ || SDL_GetWindowFlags(window_) & kOther) {
        return std::nullopt;
    }
    Resolution size;
    if (!SDL_GetWindowSize(window_, &size.width, &size.height) || size == place_.size) return std::nullopt;
    place_.size = wanted_.size = size;
    return size;
}

Resolution Display::screen_size() const {
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window_));
    return mode ? Resolution{mode->w, mode->h} : Resolution{1280, 720};
}

int Display::refresh_rate() const {
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window_));
    return mode && mode->refresh_rate > 0 ? static_cast<int>(std::lround(mode->refresh_rate)) : 60;
}

std::vector<Resolution> Display::resolutions() const {
    const Resolution screen = screen_size();
    std::vector<Resolution> sizes{screen};
    const auto add = [&](const Resolution& size) {
        const bool fits = size.width <= screen.width && size.height <= screen.height;
        if (!fits || size.width < 640 || size.height < 480) return;
        if (std::ranges::find(sizes, size) == sizes.end()) sizes.push_back(size);
    };
    for (const Resolution& size : kUsualSizes) add(size);
    int count = 0;
    const std::unique_ptr<SDL_DisplayMode*, decltype(&SDL_free)> modes(
        SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(window_), &count), SDL_free);
    for (int i = 0; modes && i < count; ++i) add({modes.get()[i]->w, modes.get()[i]->h});
    return sizes;
}

}  // namespace purple
