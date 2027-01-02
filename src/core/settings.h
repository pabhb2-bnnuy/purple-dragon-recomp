#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace purple {

enum class WindowMode {
    Window,
    Borderless,  // covers the screen, which stays as it is
    Fullscreen,  // changes the resolution of the screen
};

struct Resolution {
    int width = 0, height = 0;

    bool operator==(const Resolution&) const = default;
};

enum class FsrMode {
    Off,
    On,
    Generative,  // and it makes up one more picture between every two
};

// How many times smaller the scene is drawn.
enum class FsrQuality { Native, Quality, Balanced, Performance };

// What we add to how the game looks. Without any of it, it looks as it always did.
struct Enhancements {
    bool soft_particles = false;   // fire and smoke fade where they touch something, instead of being cut
    bool contact_shadows = false;  // a little shadow in corners, and where things touch
    bool soft_shadows = false;     // the shadows of characters and things have soft edges
    bool smooth_glow = false;      // what shines around lights and lava has no steps
    bool far_view = false;         // things are seen from farther away, with less fog
    bool rich_light = false;       // light for each pixel, with the relief and the shine of each surface
    bool sun_rays = false;         // the light of the sun is seen between trees and rocks
    bool bounced_light = false;    // what shines gives its colour to what is near
    bool reflections = false;      // ice, pools, crystals and polished floors reflect what is in front
    bool film_focus = false;       // in cutscenes, what the camera does not look at is out of focus
    bool hot_air = false;          // air that trembles over lava
    bool rich_colours = false;     // more contrast, and more vivid colours
    bool sun_shadows = false;      // trees, rocks and ruins give shade where the sun is
    bool live_air = false;         // mist that takes the light of the sun, fire and crystals
    bool living_ground = false;    // grass, snow and water that notice who walks on them
    bool round_models = false;     // characters with curves instead of corners
    bool deep_light = false;       // the light goes from some things to others, and is missing where it does not fit
    bool fine_spyro = false;       // Spyro shines, and his wings let the light through and leave a trail
    bool hd_textures = false;      // the game's textures, four times larger: see make_textures

    bool operator==(const Enhancements&) const = default;
};
constexpr Enhancements kAllEnhancements{true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true};

enum class Graphics {
    Original,
    Enhanced,  // with everything that we add
    Custom,    // with what the player wants of it
};

// Which buttons the game shows. The first one is for those of the controller that the player uses.
enum class ShownButtons : std::uint8_t { Automatic, GameCube, Xbox, PlayStation, Switch };

// What the player can choose in the game's menu, besides the game's own options.
struct Settings {
    WindowMode mode = WindowMode::Window;
    Resolution window{1280, 720};
    // Of the picture when it covers the screen; 0 for that of the screen.
    Resolution screen;
    // Width of the picture for each unit of height; 0 to fill the window.
    float shape = 0;
    // Degrees more than in the original, from top to bottom.
    int field_of_view = 0;
    // The picture is drawn this many times wider and taller, and then made smaller.
    int antialiasing = 1;
    // Instead of it: AMD's FSR, which draws the scene smaller and finds the rest in the pictures before.
    FsrMode fsr = FsrMode::Off;
    FsrQuality fsr_quality = FsrQuality::Quality;
    Graphics graphics = Graphics::Original;
    Enhancements custom = kAllEnhancements;  // for the last one
    bool vsync = true;
    // Frames in a second, at most; 0 for no limit.
    std::uint32_t frame_limit = 0;
    bool show_fps = false;
    // How fast the stick and the arrow keys turn the camera, in percent.
    int camera_speed = 100;
    // How fast the mouse does, in percent; 0 if it does not.
    int mouse_camera = 0;
    ShownButtons buttons = ShownButtons::Automatic;

    bool operator==(const Settings&) const = default;
};

// Those that there are with these settings.
Enhancements enhancements(const Settings& settings);

// The widest and the narrowest pictures that we draw. Outside of them there are black bars.
constexpr float kNarrowestShape = 4.0f / 3.0f, kWidestShape = 32.0f / 9.0f;

// As text, one setting in each line, for a file that people can read and change.
std::string write_settings(const Settings& settings);
// What is missing, unknown or makes no sense keeps its usual value.
Settings read_settings(std::string_view text);

}  // namespace purple
