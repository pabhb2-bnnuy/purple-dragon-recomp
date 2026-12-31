// purple-run: runs the game without a window, pressing A and Start now and then, and says how far
// it gets. For development.
//   purple-run <disc image> [seconds]
#include <atomic>
#include <chrono>
#include <cstdio>
#include <span>
#include <cstdlib>
#include <thread>

#include "runtime/console.h"

using namespace purple;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fputs("usage: purple-run <disc image> [seconds]\n", stderr);
        return 2;
    }
    const double seconds = argc > 2 ? std::atof(argv[2]) : 10;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        Console console(argv[1]);
        const auto start = std::chrono::steady_clock::now();
        const auto elapsed = [&] {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        };
        std::atomic<std::uint32_t> alive{0};
        std::uint64_t bytes = 0;
        console.machine().graphics_queue = [&](std::span<const std::uint8_t> stream) { bytes += stream.size(); };
        console.on_message = [](const std::string& text) { std::printf("game: %s", text.c_str()); };
        console.read_pad = [&](int port) {
            PadState pad;
            pad.connected = port == 0;
            const double now = console.seconds();
            const auto second = static_cast<int>(now);
            if (now - second < 0.2 && second % 3 != 0) pad.buttons = second % 3 == 1 ? 0x100 : 0x1000;
            return pad;
        };
        console.on_retrace = [&] {
            ++alive;
            if (elapsed() > seconds) console.stop();
        };
        std::jthread watch([&](std::stop_token stop) {
            std::uint32_t last = 0;
            for (int quiet = 0; !stop.stop_requested();) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                quiet = alive == last ? quiet + 1 : 0;
                last = alive;
                if (quiet == 50) {
                    std::printf("the game has been stuck for 5 s:\n%s",
                                console.threads().describe().c_str());
                    std::_Exit(3);
                }
            }
        });
        console.run();
        Cpu cpu = console.machine().make_cpu(0x817FE000);
        std::printf("%.1f s, %u retraces, %u updates, %u drawn, %llu KB of graphics\n", elapsed(),
                    console.retraces(), load32(&cpu, console.machine().symbol("gFrameCounter")),
                    load32(&cpu, console.machine().symbol("gDrawCounter")),
                    static_cast<unsigned long long>(bytes / 1024));
    } catch (const std::exception& error) {
        std::printf("error: %s\n", error.what());
        return 1;
    }
    return 0;
}
