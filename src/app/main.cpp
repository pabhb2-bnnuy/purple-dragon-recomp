// Purple Dragon Recomp: the game, running on PC from the player's own disc.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <string_view>

#include "app/display.h"
#include "app/driver.h"
#include "app/frame_times.h"
#include "app/icon_painter.h"
#include "app/input.h"
#include "app/options_page.h"
#include "app/settings_file.h"
#include "app/speaker.h"
#include "core/hash_bytes.h"
#include "core/precise_sleep.h"
#include "game/button_prompts.h"
#include "game/cutscene_skip.h"
#include "game/drawing_marks.h"
#include "game/far_view.h"
#include "game/living_ground.h"
#include "game/wing_trails.h"
#include "game/main_loop.h"
#include "game/menu_files.h"
#include "game/pc_menu.h"
#include "game/picture.h"
#include "game/player_camera.h"
#include "game/rumble.h"
#include "game/shade_casters.h"
#include "game/video_watch.h"
#include "game/whereabouts.h"
#include "graphics/gx_renderer.h"
#include "graphics/gx_thread.h"
#include "presence/discord_link.h"
#include "runtime/console.h"
#include "video/video_player.h"

using namespace purple;

namespace {

constexpr const char* kName = "Purple Dragon Recomp";

constexpr const char* kUsage =
    "usage: purple-dragon-recomp <disc image> [options]\n"
    "\n"
    "The game's Options menu has a page for the window, the picture and the rest. These are only for\n"
    "this time:\n"
    "\n"
    "  --window               start in a window\n"
    "  --fullscreen           start covering the screen\n"
    "  --size <w>x<h>         size of the window\n"
    "  --limit <fps>          the most frames in a second (0: as many as the screen shows)\n"
    "  --no-vsync             does not wait for the screen: less delay, but the picture may tear\n"
    "  --mute                 no sound\n"
    "  --saves <folder>       where to keep saved games and settings (Saved Games/Purple Dragon Recomp)\n"
    "\n"
    "For development:\n"
    "  --one-shader           draws everything with the same shader, which is slower\n"
    "  --original             the game's own main loop, menu and picture, at 30 fps\n"
    "  --even                 no hurry: the game waits for the PC, all frames take the same, and\n"
    "                         luck is always the same\n"
    "  --times                say every second how long frames take, and in what\n"
    "  --speed <n>            run the game's clock n times faster\n"
    "  --seconds <n>          close by itself; these seconds are the game's\n"
    "  --shots <folder>       save a picture every so often, as .bmp\n"
    "  --every <n>            seconds between those pictures (2)\n"
    "  --record <file>        save the sound, as .wav\n"
    "  --drive <file>         play by the orders in a file, see src/app/driver.h\n"
    "  --press <text>         press buttons by itself: \"5:start 7.5:a:2\" presses Start at 5 s,\n"
    "                         and A at 7.5 s for 2 s. forward, back, west, east: the stick\n"
    "\n"
    "Keyboard: WASD move, arrows camera, Space A, J B, K X, L Y, Q L, E R, Shift Z, Enter Start\n"
    "Mouse, if the menu says so: camera, left B, right X, middle Y\n"
    "F11 or Alt+Enter: window or full screen\n";

struct Press {
    double at = 0, until = 0;
    std::uint32_t button = 0;  // the stick comes after the 16 bits of the buttons
};

struct Options {
    std::string disc, shots, record, saves, drive;
    int speed = 1;
    bool mute = false, even = false, times = false, original = false, one_shader = false;
    // For this time, instead of those of the file.
    std::optional<WindowMode> mode;
    std::optional<Resolution> size;
    std::optional<bool> vsync;
    std::optional<std::uint32_t> limit;
    double seconds = 0, every = 2;
    std::vector<Press> presses;
};

bool parse_presses(std::string_view text, std::vector<Press>& out) {
    struct Name {
        std::string_view name;
        std::uint32_t button;
    };
    constexpr std::array kNames{Name{"left", 1},   Name{"right", 2}, Name{"down", 4},
                                Name{"up", 8},     Name{"z", 0x10},  Name{"r", 0x20},
                                Name{"l", 0x40},   Name{"a", 0x100}, Name{"b", 0x200},
                                Name{"x", 0x400},  Name{"y", 0x800}, Name{"start", 0x1000},
                                Name{"forward", 0x10000}, Name{"back", 0x20000},
                                Name{"west", 0x40000}, Name{"east", 0x80000}};
    while (!text.empty()) {
        const std::string one(text.substr(0, text.find(' ')));
        text.remove_prefix(std::min(text.size(), one.size() + 1));
        if (one.empty()) continue;
        const std::size_t colon = one.find(':');
        if (colon == one.npos) return false;
        const std::size_t end = std::min(one.find(':', colon + 1), one.size());
        const std::string_view wanted = std::string_view(one).substr(colon + 1, end - colon - 1);
        const auto name = std::ranges::find(kNames, wanted, &Name::name);
        if (name == kNames.end()) return false;
        const double at = std::atof(one.c_str());
        const double length = end < one.size() ? std::atof(one.c_str() + end + 1) : 0.2;
        out.push_back({at, at + length, name->button});
    }
    return true;
}

bool parse(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view name = argv[i];
        if (!name.starts_with("--")) {
            if (!options.disc.empty()) return false;
            options.disc = name;
        } else if (name == "--window") {
            options.mode = WindowMode::Window;
        } else if (name == "--fullscreen") {
            options.mode = WindowMode::Borderless;
        } else if (name == "--no-vsync") {
            options.vsync = false;
        } else if (name == "--one-shader") {
            options.one_shader = true;
        } else if (name == "--original") {
            options.original = true;
        } else if (name == "--even") {
            options.even = true;
        } else if (name == "--times") {
            options.times = true;
        } else if (name == "--mute") {
            options.mute = true;
        } else if (++i == argc) {
            return false;
        } else if (name == "--size") {
            Resolution size;
            if (std::sscanf(argv[i], "%dx%d", &size.width, &size.height) != 2 || size.width < 160 ||
                size.height < 120 || size.width > 16384 || size.height > 16384) {
                return false;
            }
            options.size = size;
        } else if (name == "--limit") {
            options.limit = static_cast<std::uint32_t>(std::clamp(std::atoi(argv[i]), 0, 1000));
        } else if (name == "--seconds") {
            options.seconds = std::atof(argv[i]);
        } else if (name == "--speed") {
            options.speed = std::clamp(std::atoi(argv[i]), 1, 100);
        } else if (name == "--every") {
            options.every = std::atof(argv[i]);
        } else if (name == "--shots") {
            options.shots = argv[i];
        } else if (name == "--saves") {
            options.saves = argv[i];
        } else if (name == "--record") {
            options.record = argv[i];
        } else if (name == "--drive") {
            options.drive = argv[i];
        } else if (name == "--press") {
            if (!parse_presses(argv[i], options.presses)) return false;
        } else {
            return false;
        }
    }
    return !options.disc.empty();
}

// Text here is always UTF-8.
std::filesystem::path to_path(std::string_view text) {
    return {std::u8string(text.begin(), text.end())};
}

std::filesystem::path saves_folder(const Options& options) {
    if (!options.saves.empty()) return to_path(options.saves);
    if (const char* folder = SDL_GetUserFolder(SDL_FOLDER_SAVEDGAMES)) {
        return to_path(folder) / kName;
    }
    char* folder = SDL_GetPrefPath("", kName);
    if (!folder) throw std::runtime_error(std::string("nowhere to save games: ") + SDL_GetError());
    const std::filesystem::path path = to_path(folder);
    SDL_free(folder);
    return path;
}

struct SdlDeleter {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
    void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
};

void save_picture(GxRenderer& renderer, const std::string& path) {
    Image image = renderer.read_picture();
    const std::unique_ptr<SDL_Surface, SdlDeleter> surface(SDL_CreateSurfaceFrom(
        static_cast<int>(image.width), static_cast<int>(image.height), SDL_PIXELFORMAT_XBGR8888,
        image.rgba.data(), static_cast<int>(image.width * 4)));
    if (!surface || !SDL_SaveBMP(surface.get(), path.c_str())) {
        throw std::runtime_error("cannot write " + path + ": " + SDL_GetError());
    }
}

// What the command line changes in the settings.
void change_settings(const Options& options, Settings& settings) {
    if (options.mode) settings.mode = *options.mode;
    if (options.size) settings.window = *options.size;
    if (options.limit) settings.frame_limit = *options.limit;
    if (options.vsync) settings.vsync = *options.vsync;
    // These run without waiting for anything.
    if (options.original || options.even) settings.vsync = false;
    // Without waits, time would not pass when it is even.
    if (options.even && settings.frame_limit == 0) settings.frame_limit = 60;
}

// The parts of the game that are ours.
struct Port {
    MainLoop loop;
    MenuFiles menus;
    Picture picture;
    PlayerCamera camera;
    CutsceneSkip skip;
    PcMenu options;
    ButtonPrompts prompts;
    VideoWatch videos;
    Rumble rumble;
    Whereabouts place;

    Port(Console& console, const OptionsPage& page)
        : loop(console),
          menus(console.machine()),
          picture(console.machine(), menus),
          camera(console.machine()),
          skip(console.machine()),
          options(console.machine(), menus,
                  [&page](std::string_view language) { return make_options_pages(page, language); }),
          prompts(console.machine()),
          videos(console.machine()),
          rumble(console.machine()),
          place(console.machine()) {}
};

// The number that Discord gave to this game, which is not a secret. Its name and its icon there come from it. Without one,
// we say nothing.
constexpr std::string_view kDiscordApplication = "1588739010770108489";

Activity activity(const Whereabouts::Now& now, std::int64_t since) {
    using enum Whereabouts::Doing;
    switch (now.doing) {
    case Starting: return {"Starting the game", "", since};
    case InMenu: return {"In the menu", "", since};
    case Playing: return {now.level, "Exploring", since};
    case Watching: return {now.level, "Watching a cutscene", since};
    }
    return {};
}

// Whose buttons the game has to show.
PadKind shown_buttons(ShownButtons choice, PadKind used) {
    switch (choice) {
    case ShownButtons::GameCube: return PadKind::GameCube;
    case ShownButtons::Xbox: return PadKind::Xbox;
    case ShownButtons::PlayStation: return PadKind::PlayStation;
    case ShownButtons::Switch: return PadKind::Switch;
    default: return used;
    }
}

// How many frames there have been in the last second.
class FrameCount {
public:
    // Returns whether there is a new one.
    bool update(std::uint64_t frames, std::uint64_t made_up, double now) {
        if (now - since_ < 1) return false;
        in_a_second_ = std::lround(static_cast<double>(frames - before_) / (now - since_));
        made_up_in_a_second_ = std::lround(static_cast<double>(made_up - made_up_before_) / (now - since_));
        before_ = frames;
        made_up_before_ = made_up;
        since_ = now;
        return true;
    }
    // Those of the game and those of FSR are not the same thing.
    [[nodiscard]] std::string text() const {
        const std::string own = std::to_string(in_a_second_) + " fps";
        return made_up_in_a_second_ == 0 ? own : own + " + " + std::to_string(made_up_in_a_second_) + " FSR";
    }

private:
    double since_ = 0;
    std::uint64_t before_ = 0, made_up_before_ = 0;
    long in_a_second_ = 0, made_up_in_a_second_ = 0;
};

void run(const Options& options) {
    Console console(options.disc);
    const std::filesystem::path folder = saves_folder(options);
    console.card = std::make_unique<MemoryCard>(folder);
    std::optional<SettingsFile> file;
    if (!options.original) file.emplace(folder / "settings.ini");
    Settings original_settings;
    original_settings.window = {1280, 896};
    original_settings.shape = kOriginalShape;
    if (file) file->change_for_now([&](Settings& settings) { change_settings(options, settings); });
    change_settings(options, original_settings);
    const auto settings = [&]() -> const Settings& { return file ? file->now() : original_settings; };

    constexpr SDL_WindowFlags kWindow = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    const Resolution size = settings().window;
    const std::unique_ptr<SDL_Window, SdlDeleter> window(
        SDL_CreateWindow(kName, size.width, size.height, kWindow));
    if (!window) throw std::runtime_error(std::string("no window: ") + SDL_GetError());

    const GxCommands::Memory memory = [&](std::uint32_t address) -> std::span<const std::uint8_t> {
        address &= 0x3FFFFFFF;
        if (address >= MEMORY_SIZE) return {};
        return {console.machine().memory() + address, MEMORY_SIZE - address};
    };
    GxRenderer renderer(window.get(), memory);
    Display display(window.get(), renderer);
    display.update(settings());
    if (options.one_shader) renderer.use_one_shader();
    else if (file) renderer.use_shader_file(folder / "shaders.bin");
    TexturePack textures(folder / "hd-textures.bin");
    renderer.use_textures(textures);
    const VideoFolder videos(folder / "hd-videos");
    VideoPlayer video_player(videos);
    const OptionsPage page{settings, [&](const auto& how) { file->change(how); }, display.resolutions(),
                           display.screen_size(), display.refresh_rate(), renderer.has_fsr(),
                           textures.has_any()};
    const std::int64_t started = std::time(nullptr);
    std::optional<Port> port;
    if (!options.original) port.emplace(console, page);
    GxCommands commands(memory, renderer);
    GxThread drawing(commands);
    console.machine().graphics_queue = [&](std::span<const std::uint8_t> stream) { drawing.send(stream); };
    // One picture at a time: with more, what the player does would take longer to be seen.
    console.graphics.finish = [&] {
        drawing.finish();
        renderer.finish();
    };

    Input input;
    console.speed = options.speed;
    console.even = options.even;
    std::optional<Driver> driver;
    if (!options.drive.empty()) {
        driver.emplace(console, to_path(options.drive));
        driver->set_limit = [&](std::uint32_t limit) {
            if (file) file->change_for_now([&](Settings& now) { now.frame_limit = limit; });
        };
    }
    console.read_pad = [&](int port) {
        PadState state = input.read(port);
        if (driver && port == 0) state = driver->pad();
        if (port == 0) {
            for (const Press& press : options.presses) {
                const double now = console.seconds();
                if (now < press.at || now >= press.until) continue;
                state.buttons |= static_cast<std::uint16_t>(press.button);
                if (press.button & 0x10000) state.stick_y = 100;
                if (press.button & 0x20000) state.stick_y = -100;
                if (press.button & 0x40000) state.stick_x = -100;
                if (press.button & 0x80000) state.stick_x = 100;
            }
        }
        return state;
    };
    console.on_message = [](const std::string& text) { std::printf("game: %s", text.c_str()); };

    Speaker speaker;
    // Sound that goes faster than the sound card has nowhere to go.
    if (!options.mute && options.speed == 1 && !options.even) speaker.open();
    if (!options.record.empty()) speaker.record(options.record);
    console.on_sound = [&](std::span<const std::int16_t> samples, int rate) {
        speaker.play(samples, rate);
    };

    double next_shot = options.every;
    int shot = 0;
    FrameTimes times;
    // The mouse is for the game only while it moves the camera. In menus it is free.
    bool has_mouse = false;
    Uint64 camera_used = 0;
    const auto move_mouse = [&](float right, float down) {
        const double radians = 0.0022 * settings().mouse_camera / 100;  // for each step of the mouse
        if (port) port->camera.turn(right * radians, -down * radians);
    };
    const auto take_or_free_mouse = [&] {
        constexpr Uint64 kWait = 200;  // milliseconds
        if (port->camera.was_used()) camera_used = SDL_GetTicks();
        const bool wanted = settings().mouse_camera != 0 && camera_used != 0 &&
                            SDL_GetTicks() - camera_used < kWait &&
                            (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS) != 0;
        if (wanted == has_mouse) return;
        has_mouse = wanted;
        SDL_SetWindowRelativeMouseMode(window.get(), wanted);
        input.use_mouse(wanted);
    };
    if (driver) {
        driver->move_mouse = move_mouse;
        driver->skip_cutscene = [&] {
            if (port) port->skip.ask();
        };
        driver->shaking = [&] { return port ? port->rumble.now() : Shaking{}; };
        driver->doing = [&] {
            const Activity now = activity(port ? port->place.now() : Whereabouts::Now{}, started);
            return now.what + " / " + now.more;
        };
    }
    const auto handle_events = [&] {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            input.handle(event);
            if (event.type == SDL_EVENT_QUIT) console.stop();
            if (event.type == SDL_EVENT_MOUSE_MOTION && has_mouse) {
                move_mouse(event.motion.xrel, event.motion.yrel);
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                (event.key.key == SDLK_F11 ||
                 (event.key.key == SDLK_RETURN && (event.key.mod & SDL_KMOD_ALT)))) {
                if (!file) continue;
                const bool in_window = settings().mode == WindowMode::Window;
                const WindowMode mode = in_window ? WindowMode::Borderless : WindowMode::Window;
                file->change([&](Settings& s) { s.mode = mode; });
                display.hurry();
            }
        }
        if (input.asked_to_skip() && port) port->skip.ask();
        input.look_for_lost_pads();
        if (port) input.shake(port->rumble.now());
    };
    IconPainter painter;
    renderer.replace_texture(IconPainter::kSaveIconReplaced, IconPainter::save_icon());
    PadKind shown_pad = PadKind::GameCube;
    const auto follow_pad = [&] {
        const PadKind pad = shown_buttons(settings().buttons, input.pad_kind());
        if (pad == shown_pad) return;
        const IconPainter::Icons* const icons = painter.icons_of(pad);
        if (!icons) return;
        shown_pad = pad;
        drawing.finish();
        renderer.replace_texture(IconPainter::kReplaced, icons->picture);
        port->prompts.show(pad, icons->places);
    };
    std::optional<DiscordLink> discord;
    if (port && !kDiscordApplication.empty()) discord.emplace(std::string(kDiscordApplication));
    const auto follow_settings = [&] {
        follow_pad();
        if (discord) discord->show(activity(port->place.now(), started));
        if (const auto new_size = display.new_window_size()) {
            file->change([&](Settings& s) { s.window = *new_size; });
        }
        if (display.is_behind(settings())) {
            drawing.finish();
            renderer.finish();
            display.update(settings());
        }
        // The limit is for what is seen, and with FSR half of it may not be from the game. But the game
        // was not made for less than 30: it takes very long to load.
        const std::uint32_t limit = settings().frame_limit;
        port->loop.set_limit(renderer.makes_up_frames() && limit > 0 ? std::max((limit + 1) / 2, 30u) : limit);
        send_drawing_marks(enhancements(settings()) != Enhancements{});
        see_farther(enhancements(settings()).far_view);
        keep_living_ground(enhancements(settings()).living_ground);
        keep_wing_trails(enhancements(settings()).fine_spyro);
        keep_shade_casters(enhancements(settings()).sun_shadows || enhancements(settings()).live_air);
        port->picture.set_shape(display.shape(settings()));
        port->picture.set_extra_view(settings().field_of_view);
        port->camera.set_stick_speed(settings().camera_speed / 100.0);
    };
    FrameCount count;
    if (port) {
        follow_settings();
        // Often enough for what the player does to be seen in the very next frame.
        port->loop.on_frame = [&] {
            handle_events();
            follow_settings();
            take_or_free_mouse();
            if (options.times) times.add_frame(console, renderer, drawing);
        };
        port->videos.on_end = [&] { video_player.stop(); };
        port->videos.on_picture = [&](const VideoWatch::Picture& now) {
            auto picture = video_player.picture(now.video, now.pictures, now.number);
            if (!picture) return;
            std::array<TextureName, 3> names;
            for (std::size_t i = 0; i < names.size(); ++i) {
                const std::uint32_t times = i == 0 ? 1 : 2;
                names.at(i) = {hash_bytes(now.parts.at(i)), now.width / times, now.height / times};
            }
            renderer.add_video_picture(names, std::move(picture));
        };
        port->picture.corner_text = [&] { return settings().show_fps ? count.text() : std::string(); };
    }
    std::uint64_t frames = 0;  // drawn when we last looked
    // 60 times a second, also while loading.
    console.on_retrace = [&] {
        handle_events();
        if (options.times && !port && std::exchange(frames, renderer.frames()) != renderer.frames()) {
            times.add_frame(console, renderer, drawing);
        }
        if (driver) {
            if (const std::string picture = driver->update(); !picture.empty()) {
                drawing.finish();
                save_picture(renderer, picture);
            }
        }
        const double now = console.seconds();
        if (count.update(renderer.frames(), renderer.made_up_frames(), now)) {
            const std::string title = kName + (" - " + count.text());
            SDL_SetWindowTitle(window.get(), title.c_str());
            if (file) file->save();
        }
        if (!options.shots.empty() && now >= next_shot && renderer.frames() > 0) {
            next_shot += options.every;
            drawing.finish();
            const GxRenderer::Stats stats = renderer.stats();
            std::printf("%.1f s: frame %llu, %zu shapes in %zu draws, %zu triangles, %zu copies, %zu new textures, "
                        "%d voices, sound %.0f ms behind, %d gaps\n",
                        now, static_cast<unsigned long long>(renderer.frames()), stats.shapes, stats.draws,
                        stats.triangles, stats.copies, stats.textures, console.mixer().voices(),
                        speaker.delay() * 1000, speaker.gaps());
            save_picture(renderer, options.shots + "/" + std::to_string(++shot) + ".bmp");
        }
        if (options.seconds > 0 && now >= options.seconds) console.stop();
    };
    console.run();
    if (file) file->save();
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    int result = 0;
    try {
        if (!SDL_HasAVX2()) throw std::runtime_error("This processor is too old: it needs AVX2, from 2013");
        prefer_speed();
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
        run(options);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kName, error.what(), nullptr);
        result = 1;
    }
    SDL_Quit();
    return result;
}
