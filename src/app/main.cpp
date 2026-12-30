// The game's executable. For now it is a model viewer: it shows characters and scenery from the
// player's own disc, turning at a speed set by the frame clock.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

#include "app/game_files.h"
#include "core/frame_clock.h"
#include "core/frame_limiter.h"
#include "formats/text.h"
#include "renderer/renderer.h"

using namespace ember;

namespace {

constexpr const char* kUsage =
    "usage: emberwing <disc image> [options]\n"
    "\n"
    "  --model <name>         which model to show (A001_Spyro)\n"
    "  --limit <fps>          frame limit; 0 for none, the default\n"
    "  --seconds <n>          close by itself, and print how the timing went\n"
    "  --angle <degrees>      start from this side\n"
    "  --screenshot <file>    save the first frame as a .bmp and close\n"
    "  --check-all            draw every model once and close\n"
    "\n"
    "Left and right change model, the mouse turns it and its wheel zooms.\n"
    "Space: pause   L: frame limit   V: VSync   F11: fullscreen   Esc: quit\n";

struct SdlDeleter {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
    void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
};

struct Options {
    std::string disc;
    std::string model = "A001_Spyro";
    std::string screenshot;
    std::uint32_t limit = 0;
    double seconds = 0;  // 0: until the window is closed
    float angle = 215;
    bool check_all = false;
};

bool parse(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view name = argv[i];
        if (!name.starts_with("--")) {
            if (!options.disc.empty()) return false;
            options.disc = name;
            continue;
        }
        if (name == "--check-all") {
            options.check_all = true;
            continue;
        }
        if (++i == argc) return false;
        const char* value = argv[i];
        if (name == "--model") {
            options.model = value;
        } else if (name == "--screenshot") {
            options.screenshot = value;
        } else {
            char* end = nullptr;
            const double number = std::strtod(value, &end);
            if (end == value || *end != '\0' || !(number >= 0 && number <= 100'000)) return false;
            if (name == "--limit") {
                options.limit = static_cast<std::uint32_t>(number);
            } else if (name == "--seconds") {
                options.seconds = number;
            } else if (name == "--angle") {
                options.angle = static_cast<float>(number);
            } else {
                return false;
            }
        }
    }
    return !options.disc.empty();
}

// Circles around a model, far enough to fit it in the view.
struct Orbit {
    Vec3 centre;
    float radius = 1;
    float turn = 0, tilt = 0.2f, zoom = 1;

    void frame(const Model& model) {
        const Vec3 size{model.bounds_size[0], model.bounds_size[1], model.bounds_size[2]};
        centre = Vec3{model.bounds_min[0], model.bounds_min[1], model.bounds_min[2]} + size * 0.5f;
        radius = std::max(length(size) / 2, 0.01f);
        zoom = 1;
    }

    [[nodiscard]] Camera camera(float aspect) const {
        constexpr float kFieldOfView = 0.7f;
        const float distance =
            radius / std::sin(kFieldOfView / 2) / std::min(aspect, 1.0f) * 0.8f * zoom;
        const Vec3 away{std::sin(turn) * std::cos(tilt), std::sin(tilt),
                        std::cos(turn) * std::cos(tilt)};
        return {look_at(centre + away * distance, centre),
                perspective(kFieldOfView, aspect, std::max(distance - radius * 2, distance * 0.01f),
                            distance + radius * 2)};
    }
};

void save_picture(Renderer& renderer, const std::string& path) {
    Image image = renderer.read_picture();
    const std::unique_ptr<SDL_Surface, SdlDeleter> surface(SDL_CreateSurfaceFrom(
        static_cast<int>(image.width), static_cast<int>(image.height), SDL_PIXELFORMAT_XBGR8888,
        image.rgba.data(), static_cast<int>(image.width * 4)));
    if (!surface || !SDL_SaveBMP(surface.get(), path.c_str())) {
        throw std::runtime_error("cannot write " + path + ": " + SDL_GetError());
    }
}

void run(const Options& options) {
    const GameFiles files(options.disc);
    const std::vector<std::string> names = files.model_names();
    const auto chosen = std::find_if(names.begin(), names.end(), [&](const std::string& name) {
        return equals_ignore_case(name, options.model);
    });
    if (chosen == names.end()) throw FormatError("there is no model called " + options.model);
    auto shown = static_cast<std::size_t>(chosen - names.begin());

    const std::unique_ptr<SDL_Window, SdlDeleter> window(SDL_CreateWindow(
        "Emberwing", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
    if (!window) throw std::runtime_error(std::string("no window: ") + SDL_GetError());
    Renderer renderer(window.get());
    bool vsync = !renderer.set_vsync(false);

    Orbit orbit;
    orbit.turn = options.angle * 3.14159265f / 180;
    const Renderer::Assets assets{[&](const std::string& name) { return files.material(name); },
                                  [&](const std::string& name) { return files.texture(name); }};
    const auto show = [&] {
        const Model model = files.model(names[shown]);
        renderer.set_model(model, assets);
        orbit.frame(model);
    };
    const auto draw = [&] {
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(window.get(), &width, &height);
        const float aspect = height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1;
        renderer.draw(orbit.camera(aspect));
    };
    show();

    if (options.check_all) {
        for (shown = 0; shown < names.size(); ++shown) {
            SDL_PumpEvents();
            show();
            draw();
        }
        std::printf("drew %zu models\n", names.size());
        return;
    }
    if (!options.screenshot.empty()) {
        draw();
        save_picture(renderer, options.screenshot);
        return;
    }

    constexpr std::array<std::uint32_t, 6> kLimits{0, 30, 60, 120, 180, 240};
    std::size_t limit_index = 0;
    bool paused = false;
    FrameClock clock;
    FrameLimiter limiter;
    limiter.set_limit(options.limit);

    std::uint64_t game_time = 0, frames = 0;
    std::uint64_t previous = 0, longest = 0, longest_at = 0;  // real, not clamped
    const std::uint64_t started = SDL_GetTicksNS();
    std::uint64_t title_time = started, title_frames = 0;

    while (true) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) return;
            if (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_LMASK)) {
                orbit.turn += event.motion.xrel * 0.01f;
                orbit.tilt = std::clamp(orbit.tilt + event.motion.yrel * 0.01f, -1.5f, 1.5f);
            } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                orbit.zoom = std::clamp(orbit.zoom * std::pow(0.9f, event.wheel.y), 0.1f, 5.0f);
            } else if (event.type == SDL_EVENT_KEY_DOWN) {
                switch (event.key.key) {
                case SDLK_ESCAPE:
                    return;
                case SDLK_LEFT:
                    shown = (shown + names.size() - 1) % names.size();
                    show();
                    break;
                case SDLK_RIGHT:
                    shown = (shown + 1) % names.size();
                    show();
                    break;
                case SDLK_SPACE:
                    paused = !paused;
                    break;
                case SDLK_V:
                    if (renderer.set_vsync(!vsync)) vsync = !vsync;
                    break;
                case SDLK_L:
                    limit_index = (limit_index + 1) % kLimits.size();
                    limiter.set_limit(kLimits[limit_index]);
                    break;
                case SDLK_F11:
                    SDL_SetWindowFullscreen(
                        window.get(), !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_FULLSCREEN));
                    break;
                default:
                    break;
                }
            }
        }

        const std::uint64_t now = SDL_GetTicksNS();
        const std::uint64_t step = clock.tick(now);
        game_time += step;
        if (previous != 0 && now - previous > longest) {
            longest = now - previous;
            longest_at = frames;
        }
        previous = now;
        ++frames;
        ++title_frames;
        if (now - title_time >= kNanosecondsPerSecond / 2) {
            std::array<char, 160> title{};
            std::snprintf(title.data(), title.size(), "Emberwing - %s - %.0f fps%s",
                          names[shown].c_str(),
                          static_cast<double>(title_frames) / to_seconds(now - title_time),
                          vsync ? " (VSync)" : "");
            SDL_SetWindowTitle(window.get(), title.data());
            title_time = now;
            title_frames = 0;
        }
        if (options.seconds > 0 && to_seconds(now - started) >= options.seconds) {
            const double real = to_seconds(now - started);
            std::printf("%.3f s real, %.3f s in game, %.1f fps, longest frame %.1f ms (#%llu)\n",
                        real, to_seconds(game_time), static_cast<double>(frames) / real,
                        to_seconds(longest) * 1000, static_cast<unsigned long long>(longest_at));
            return;
        }

        if (!paused) orbit.turn += static_cast<float>(to_seconds(step)) * 0.6f;
        draw();
        if (const std::uint64_t wait = limiter.wait_time(SDL_GetTicksNS()); wait > 0) {
            SDL_DelayPrecise(wait);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    int result = 0;
    try {
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        run(options);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        result = 1;
    }
    SDL_Quit();
    return result;
}
