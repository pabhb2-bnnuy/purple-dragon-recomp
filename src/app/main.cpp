// The game's executable. For now it opens a window and shows the frame clock at work:
// the square must cross the window in the same two seconds at any frame rate.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string_view>

#include "core/frame_clock.h"
#include "core/frame_limiter.h"

using namespace ember;

namespace {

struct SdlDeleter {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
    void operator()(SDL_Renderer* renderer) const { SDL_DestroyRenderer(renderer); }
};

struct Options {
    std::uint32_t limit = 0;
    double seconds = 0;  // 0: until the window is closed
};

bool parse(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; i += 2) {
        if (i + 1 == argc) return false;
        const std::string_view name = argv[i];
        char* end = nullptr;
        const double value = std::strtod(argv[i + 1], &end);
        if (end == argv[i + 1] || *end != '\0' || !(value >= 0 && value <= 100'000)) return false;
        if (name == "--limit") {
            options.limit = static_cast<std::uint32_t>(value);
        } else if (name == "--seconds") {
            options.seconds = value;
        } else {
            return false;
        }
    }
    return true;
}

int fail(const char* what) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s: %s", what, SDL_GetError());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, what, SDL_GetError(), nullptr);
    return 1;
}

int run(const Options& options) {
    const std::unique_ptr<SDL_Window, SdlDeleter> window(SDL_CreateWindow(
        "Emberwing", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
    if (!window) return fail("Could not open a window");
    const std::unique_ptr<SDL_Renderer, SdlDeleter> renderer(
        SDL_CreateRenderer(window.get(), nullptr));
    if (!renderer) return fail("Could not start the graphics");

    constexpr std::array<std::uint32_t, 6> kLimits{0, 30, 60, 120, 180, 240};
    std::size_t limit_index = 0;
    bool vsync = false;
    FrameClock clock;
    FrameLimiter limiter;
    limiter.set_limit(options.limit);

    std::uint64_t game_time = 0, frames = 0;
    std::uint64_t previous = 0, longest = 0, longest_at = 0;  // real, not clamped
    std::uint64_t window_start = SDL_GetTicksNS(), window_frames = 0;
    double shown_fps = 0;
    const std::uint64_t started = SDL_GetTicksNS();

    while (true) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) return 0;
            if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat) continue;
            if (event.key.key == SDLK_ESCAPE) return 0;
            if (event.key.key == SDLK_F11) {
                const bool full = SDL_GetWindowFlags(window.get()) & SDL_WINDOW_FULLSCREEN;
                SDL_SetWindowFullscreen(window.get(), !full);
            } else if (event.key.key == SDLK_V) {
                if (SDL_SetRenderVSync(renderer.get(), vsync ? 0 : 1)) vsync = !vsync;
            } else if (event.key.key == SDLK_L) {
                limit_index = (limit_index + 1) % kLimits.size();
                limiter.set_limit(kLimits[limit_index]);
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
        ++window_frames;
        if (now - window_start >= kNanosecondsPerSecond / 2) {
            shown_fps = static_cast<double>(window_frames) / to_seconds(now - window_start);
            window_start = now;
            window_frames = 0;
        }
        if (options.seconds > 0 && to_seconds(now - started) >= options.seconds) {
            const double real = to_seconds(now - started);
            std::printf("%.3f s real, %.3f s in game, %.1f fps, longest frame %.1f ms (#%llu)\n",
                        real, to_seconds(game_time), static_cast<double>(frames) / real,
                        to_seconds(longest) * 1000, static_cast<unsigned long long>(longest_at));
            return 0;
        }

        int width = 0, height = 0;
        SDL_GetCurrentRenderOutputSize(renderer.get(), &width, &height);
        const float size = static_cast<float>(height) / 10;
        const auto phase = static_cast<float>(std::fmod(to_seconds(game_time), 2.0) / 2.0);
        const SDL_FRect square{phase * (static_cast<float>(width) - size),
                               (static_cast<float>(height) - size) / 2, size, size};

        SDL_SetRenderDrawColor(renderer.get(), 24, 14, 38, 255);
        SDL_RenderClear(renderer.get());
        SDL_SetRenderDrawColor(renderer.get(), 255, 140, 40, 255);
        SDL_RenderFillRect(renderer.get(), &square);

        SDL_SetRenderScale(renderer.get(), 2, 2);
        SDL_SetRenderDrawColor(renderer.get(), 255, 255, 255, 255);
        SDL_RenderDebugTextFormat(renderer.get(), 8, 8, "%.0f fps  step %.3f ms", shown_fps,
                                  to_seconds(step) * 1000);
        if (limiter.limit() == 0) {
            SDL_RenderDebugText(renderer.get(), 8, 20, "[L] limit: off");
        } else {
            SDL_RenderDebugTextFormat(renderer.get(), 8, 20, "[L] limit: %u",
                                      static_cast<unsigned>(limiter.limit()));
        }
        SDL_RenderDebugTextFormat(renderer.get(), 8, 32, "[V] vsync: %s", vsync ? "on" : "off");
        SDL_RenderDebugText(renderer.get(), 8, 44, "[F11] fullscreen  [Esc] quit");
        SDL_SetRenderScale(renderer.get(), 1, 1);
        SDL_RenderPresent(renderer.get());

        if (const std::uint64_t wait = limiter.wait_time(SDL_GetTicksNS()); wait > 0) {
            SDL_DelayPrecise(wait);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fputs("usage: emberwing [--limit <fps>] [--seconds <n>]\n", stderr);
        return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) return fail("Could not start SDL");
    const int result = run(options);
    SDL_Quit();
    return result;
}
