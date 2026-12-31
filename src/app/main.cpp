// Emberwing: the game, running on PC from the player's own disc.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <string_view>

#include "app/driver.h"
#include "app/frame_times.h"
#include "app/input.h"
#include "app/speaker.h"
#include "core/precise_sleep.h"
#include "game/main_loop.h"
#include "graphics/gx_renderer.h"
#include "graphics/gx_thread.h"
#include "runtime/console.h"

using namespace ember;

namespace {

constexpr const char* kUsage =
    "usage: emberwing <disc image> [options]\n"
    "\n"
    "  --fullscreen           start in fullscreen\n"
    "  --size <w>x<h>         size of the window (1280x896)\n"
    "  --limit <fps>          the most frames in a second (0: as many as the screen shows)\n"
    "  --no-vsync             does not wait for the screen: less delay, but the picture may tear\n"
    "  --mute                 no sound\n"
    "  --saves <folder>       where to keep saved games (Saved Games/Emberwing)\n"
    "\n"
    "For development:\n"
    "  --one-shader           draws everything with the same shader, which is slower\n"
    "  --original             the game's own main loop, at 30 fps\n"
    "  --even                 no hurry: the game waits for the PC, and all frames take the same\n"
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
    "F11 or Alt+Enter: fullscreen\n";

struct Press {
    double at = 0, until = 0;
    std::uint32_t button = 0;  // the stick comes after the 16 bits of the buttons
};

struct Options {
    std::string disc, shots, record, saves, drive;
    int width = 1280, height = 896, speed = 1;
    bool fullscreen = false, mute = false, even = false, times = false;
    bool vsync = true, original = false, one_shader = false;
    std::uint32_t limit = 0;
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
        } else if (name == "--fullscreen") {
            options.fullscreen = true;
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
            if (std::sscanf(argv[i], "%dx%d", &options.width, &options.height) != 2 ||
                options.width < 160 || options.height < 120 || options.width > 16384 ||
                options.height > 16384) {
                return false;
            }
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
        return to_path(folder) / "Emberwing";
    }
    char* folder = SDL_GetPrefPath("", "Emberwing");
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

void run(const Options& options) {
    Console console(options.disc);
    console.card = std::make_unique<MemoryCard>(saves_folder(options));
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (options.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
    const std::unique_ptr<SDL_Window, SdlDeleter> window(
        SDL_CreateWindow("Emberwing", options.width, options.height, flags));
    if (!window) throw std::runtime_error(std::string("no window: ") + SDL_GetError());

    const GxCommands::Memory memory = [&](std::uint32_t address) -> std::span<const std::uint8_t> {
        address &= 0x3FFFFFFF;
        if (address >= MEMORY_SIZE) return {};
        return {console.machine().memory() + address, MEMORY_SIZE - address};
    };
    GxRenderer renderer(window.get(), memory);
    std::optional<MainLoop> loop;
    if (!options.original) {
        loop.emplace(console);
        // Without waits, time would not pass when it is even.
        loop->set_limit(options.even && options.limit == 0 ? 60 : options.limit);
    }
    if (options.one_shader) renderer.use_one_shader();
    renderer.set_vsync(options.vsync && !options.original && !options.even);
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
        if (loop) driver->set_limit = [&](std::uint32_t limit) { loop->set_limit(limit); };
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

    double next_shot = options.every, title_time = 0;
    std::uint64_t title_frames = 0;
    int shot = 0;
    FrameTimes times;
    const auto handle_events = [&] {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            input.handle(event);
            if (event.type == SDL_EVENT_QUIT) console.stop();
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                (event.key.key == SDLK_F11 ||
                 (event.key.key == SDLK_RETURN && (event.key.mod & SDL_KMOD_ALT)))) {
                SDL_SetWindowFullscreen(window.get(),
                                        !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_FULLSCREEN));
            }
        }
        input.look_for_lost_pads();
    };
    // Often enough for what the player does to be seen in the very next frame.
    if (loop) {
        loop->on_frame = [&] {
            handle_events();
            if (options.times) times.add_frame(console, renderer, drawing);
        };
    }
    std::uint64_t frames = 0;  // drawn when we last looked
    // 60 times a second, also while loading.
    console.on_retrace = [&] {
        handle_events();
        if (options.times && !loop && std::exchange(frames, renderer.frames()) != renderer.frames()) {
            times.add_frame(console, renderer, drawing);
        }
        if (driver) {
            if (const std::string picture = driver->update(); !picture.empty()) {
                drawing.finish();
                save_picture(renderer, picture);
            }
        }
        const double now = console.seconds();
        if (now - title_time >= 1) {
            const std::string title =
                "Emberwing - " +
                std::to_string(std::lround(static_cast<double>(renderer.frames() - title_frames) /
                                           (now - title_time))) +
                " fps";
            SDL_SetWindowTitle(window.get(), title.c_str());
            title_time = now;
            title_frames = renderer.frames();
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
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    prefer_speed();
    int result = 0;
    try {
        if (!SDL_HasAVX2()) throw std::runtime_error("This processor is too old: it needs AVX2, from 2013");
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
        run(options);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Emberwing", error.what(), nullptr);
        result = 1;
    }
    SDL_Quit();
    return result;
}
