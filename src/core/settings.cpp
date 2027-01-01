#include "core/settings.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <optional>
#include <system_error>

namespace purple {
namespace {

constexpr std::array<std::string_view, 3> kModes{"window", "borderless", "fullscreen"};
constexpr std::array<std::string_view, 3> kFsr{"off", "on", "generative"};
constexpr std::array<std::string_view, 3> kGraphics{"original", "enhanced", "custom"};
constexpr std::array<std::string_view, 5> kButtons{"automatic", "gamecube", "xbox", "playstation", "switch"};
constexpr std::array<std::string_view, 4> kFsrQualities{"native", "quality", "balanced", "performance"};

std::string_view trim(std::string_view text) {
    constexpr std::string_view kSpaces = " \t\r";
    const std::size_t first = text.find_first_not_of(kSpaces);
    if (first == text.npos) return {};
    return text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
}

template <class Number>
std::optional<Number> read_number(std::string_view text) {
    Number number{};
    const char* const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, number);
    if (error != std::errc{} || stop != end) return std::nullopt;
    return number;
}

template <class Number>
void read_into(Number& out, std::string_view text, Number least, Number most) {
    // Written this way, what is not a number is not between them.
    if (const auto number = read_number<Number>(text); number && *number >= least && *number <= most) {
        out = *number;
    }
}

void read_into(bool& out, std::string_view text) {
    if (text == "yes") out = true;
    if (text == "no") out = false;
}

template <class Choice, std::size_t count>
void read_into(Choice& out, const std::array<std::string_view, count>& names, std::string_view text) {
    const auto found = std::ranges::find(names, text);
    if (found != names.end()) out = static_cast<Choice>(found - names.begin());
}

void read_into(Resolution& out, std::string_view text) {
    const std::size_t x = text.find('x');
    if (x == text.npos) return;
    Resolution read;
    read_into(read.width, trim(text.substr(0, x)), 320, 16384);
    read_into(read.height, trim(text.substr(x + 1)), 240, 16384);
    if (read.width != 0 && read.height != 0) out = read;
}

void read_setting(Settings& s, std::string_view name, std::string_view value) {
    if (name == "display") {
        read_into(s.mode, kModes, value);
    } else if (name == "window_size") {
        read_into(s.window, value);
    } else if (name == "resolution") {
        if (value == "screen") s.screen = {};
        read_into(s.screen, value);
    } else if (name == "picture_shape") {
        if (value == "window") s.shape = 0;
        read_into(s.shape, value, kNarrowestShape - 0.01f, kWidestShape + 0.01f);
    } else if (name == "field_of_view") {
        read_into(s.field_of_view, value, 0, 40);
    } else if (name == "antialiasing") {
        read_into(s.antialiasing, value, 1, 4);
    } else if (name == "fsr") {
        read_into(s.fsr, kFsr, value);
    } else if (name == "fsr_quality") {
        read_into(s.fsr_quality, kFsrQualities, value);
    } else if (name == "graphics") {
        read_into(s.graphics, kGraphics, value);
    } else if (name == "soft_particles") {
        read_into(s.custom.soft_particles, value);
    } else if (name == "contact_shadows") {
        read_into(s.custom.contact_shadows, value);
    } else if (name == "soft_shadows") {
        read_into(s.custom.soft_shadows, value);
    } else if (name == "smooth_glow") {
        read_into(s.custom.smooth_glow, value);
    } else if (name == "far_view") {
        read_into(s.custom.far_view, value);
    } else if (name == "rich_light") {
        read_into(s.custom.rich_light, value);
    } else if (name == "sun_rays") {
        read_into(s.custom.sun_rays, value);
    } else if (name == "bounced_light") {
        read_into(s.custom.bounced_light, value);
    } else if (name == "reflections") {
        read_into(s.custom.reflections, value);
    } else if (name == "film_focus") {
        read_into(s.custom.film_focus, value);
    } else if (name == "hot_air") {
        read_into(s.custom.hot_air, value);
    } else if (name == "rich_colours") {
        read_into(s.custom.rich_colours, value);
    } else if (name == "sun_shadows") {
        read_into(s.custom.sun_shadows, value);
    } else if (name == "live_air") {
        read_into(s.custom.live_air, value);
    } else if (name == "living_ground") {
        read_into(s.custom.living_ground, value);
    } else if (name == "round_models") {
        read_into(s.custom.round_models, value);
    } else if (name == "deep_light") {
        read_into(s.custom.deep_light, value);
    } else if (name == "hd_textures") {
        read_into(s.custom.hd_textures, value);
    } else if (name == "fine_spyro") {
        read_into(s.custom.fine_spyro, value);
    } else if (name == "vsync") {
        read_into(s.vsync, value);
    } else if (name == "frame_limit") {
        read_into(s.frame_limit, value, 0u, 1000u);
    } else if (name == "show_fps") {
        read_into(s.show_fps, value);
    } else if (name == "camera_speed") {
        read_into(s.camera_speed, value, 10, 500);
    } else if (name == "mouse_camera") {
        read_into(s.mouse_camera, value, 0, 500);
    } else if (name == "buttons") {
        read_into(s.buttons, kButtons, value);
    }
}

}  // namespace

Enhancements enhancements(const Settings& s) {
    if (s.graphics == Graphics::Original) return {};
    return s.graphics == Graphics::Enhanced ? kAllEnhancements : s.custom;
}

std::string write_settings(const Settings& s) {
    std::string text =
        "# Settings of Purple Dragon Recomp. The game's Options menu changes them. You can also do it\n"
        "# here, while the game is closed.\n";
    const auto add = [&](std::string_view name, std::string_view value, std::string_view what) {
        text.append("\n# ").append(what).append("\n").append(name).append(" = ").append(value).append("\n");
    };
    const auto yes_or_no = [](bool value) { return value ? "yes" : "no"; };
    const auto size = [](const Resolution& r) {
        return std::to_string(r.width) + "x" + std::to_string(r.height);
    };
    char shape[32] = "window";
    if (s.shape != 0) std::snprintf(shape, sizeof shape, "%.4f", static_cast<double>(s.shape));
    add("display", kModes.at(static_cast<std::size_t>(s.mode)), "window, borderless or fullscreen");
    add("window_size", size(s.window), "Width and height");
    add("resolution", s.screen == Resolution{} ? "screen" : size(s.screen),
        "Of the picture when it covers the screen. Or screen, for that of the screen");
    add("picture_shape", shape,
        "Its width divided by its height: 1.7778 is 16:9. Or window, to fill the window");
    add("field_of_view", std::to_string(s.field_of_view), "Degrees more than in the original, up to 40");
    add("antialiasing", std::to_string(s.antialiasing),
        "Softer edges. 1 is off, 2 is 4x, 3 is 8x and 4 is 16x");
    add("fsr", kFsr.at(static_cast<std::size_t>(s.fsr)),
        "Instead of antialiasing: off, on, or generative, which also makes up pictures in between");
    add("fsr_quality", kFsrQualities.at(static_cast<std::size_t>(s.fsr_quality)),
        "native, quality, balanced or performance: how small the scene is drawn for FSR");
    add("graphics", kGraphics.at(static_cast<std::size_t>(s.graphics)),
        "original, enhanced, or custom, which has only those of the next ones that say yes");
    add("soft_particles", yes_or_no(s.custom.soft_particles),
        "Fire and smoke fade where they touch something, instead of being cut");
    add("contact_shadows", yes_or_no(s.custom.contact_shadows),
        "A little shadow in corners, and where things touch");
    add("soft_shadows", yes_or_no(s.custom.soft_shadows), "The shadows of characters and things have soft edges");
    add("smooth_glow", yes_or_no(s.custom.smooth_glow), "What shines around lights and lava has no steps");
    add("far_view", yes_or_no(s.custom.far_view), "Things are seen from farther away, with less fog");
    add("rich_light", yes_or_no(s.custom.rich_light), "Surfaces have relief and shine, and fire lights up what is near");
    add("sun_rays", yes_or_no(s.custom.sun_rays), "The light of the sun is seen between trees and rocks");
    add("bounced_light", yes_or_no(s.custom.bounced_light), "Lava, crystals and the like give their colour to what is near");
    add("reflections", yes_or_no(s.custom.reflections), "Ice, pools, crystals and polished floors reflect what is in front");
    add("film_focus", yes_or_no(s.custom.film_focus), "In cutscenes, what the camera does not look at is out of focus");
    add("hot_air", yes_or_no(s.custom.hot_air), "Air trembles over lava");
    add("rich_colours", yes_or_no(s.custom.rich_colours), "Colours are more vivid and have more contrast");
    add("sun_shadows", yes_or_no(s.custom.sun_shadows), "Trees, rocks and ruins cast the shadow of the sun");
    add("live_air", yes_or_no(s.custom.live_air), "There is mist, and the sun, fire and crystals light it up");
    add("living_ground", yes_or_no(s.custom.living_ground), "Grass, snow and water notice who walks on them");
    add("round_models", yes_or_no(s.custom.round_models), "Characters have no corners where they should be round");
    add("deep_light", yes_or_no(s.custom.deep_light), "All things light up and darken those around them. Instead of contact_shadows and bounced_light");
    add("fine_spyro", yes_or_no(s.custom.fine_spyro), "Spyro shines, his wings let the light through, and they leave a trail when he glides");
    add("hd_textures", yes_or_no(s.custom.hd_textures), "The textures are four times larger. They are made once, from your disc, while you play");
    add("vsync", yes_or_no(s.vsync), "yes waits for the screen, so that the picture does not tear");
    add("frame_limit", std::to_string(s.frame_limit), "The most frames in a second. 0 is no limit");
    add("show_fps", yes_or_no(s.show_fps), "yes shows the frames of each second on the screen");
    add("camera_speed", std::to_string(s.camera_speed),
        "How fast the stick and the arrow keys turn the camera: 100 is as in the original");
    add("mouse_camera", std::to_string(s.mouse_camera),
        "How fast the mouse turns the camera: 100 is normal, 0 is off");
    add("buttons", kButtons.at(static_cast<std::size_t>(s.buttons)),
        "Those that the game shows: automatic, for the controller that you use, gamecube, xbox, playstation or switch");
    return text;
}

Settings read_settings(std::string_view text) {
    Settings settings;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        const std::size_t equals = line.find('=');
        if (trim(line).starts_with('#') || equals == line.npos) continue;
        read_setting(settings, trim(line.substr(0, equals)), trim(line.substr(equals + 1)));
    }
    return settings;
}

}  // namespace purple
