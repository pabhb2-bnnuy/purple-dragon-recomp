// Runs functions of the original game, translated from the player's disc, and checks their results.
// Only built when PURPLE_DISC is set, because it needs the disc.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "check.h"
#include "core/math.h"
#include "formats/crc32.h"
#include "runtime/console.h"
#include "video/thp.h"

using namespace purple;

namespace {

constexpr std::uint32_t kScratch = 0x81000000;  // free memory for arguments

struct Game {
    explicit Game(const char* disc) : console(disc), machine(console.machine()) {}

    std::uint32_t call(const char* name, std::initializer_list<std::uint32_t> arguments = {}) {
        cpu.r[1] = 0x817FE000 - 64;
        return Machine::call(cpu, machine.symbol(name), arguments);
    }
    std::uint32_t put(std::uint32_t address, const std::string& text) {
        const auto bytes = machine.bytes(address, static_cast<std::uint32_t>(text.size() + 1));
        std::ranges::copy(text, bytes.begin());
        bytes.back() = 0;
        return address;
    }

    Console console;
    Machine& machine;
    Cpu cpu = machine.make_cpu(0x817FE000);
};

void check_strings(Game& game) {
    const std::uint32_t a = game.put(kScratch, "A001_Spyro.TEX"), b = game.put(kScratch + 64, "a001_spyro.tex");
    CHECK(game.call("Str_CompareIgnoreCase__FPCcPCc", {a, b}) == 0);
    game.put(b, "a001_spyrp.tex");
    CHECK(game.call("Str_CompareIgnoreCase__FPCcPCc", {a, b}) != 0);

    game.cpu.f[1][0] = 3.14159;
    game.cpu.decimals = 1;  // tells the function that there are decimals among its arguments
    const std::uint32_t format = game.put(kScratch + 128, "%s|%05d|%x|%.3f");
    const std::string out = read_text(game.call(
        "Str_Printf__FPCce", {format, game.put(kScratch + 192, "Sparx"), 42, 0xBEEF}));
    CHECK(out == "Sparx|00042|beef|3.142");
}

void check_crc(Game& game) {
    const std::string text = "123456789";
    game.call("Crc_MakeTable__Fv");
    const std::uint32_t theirs = game.call("Crc_Calculate__FPCvi", {game.put(kScratch, text), 9});
    const std::uint32_t ours = crc32({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    std::printf("        original %08X, ours %08X\n", theirs, ours);
    CHECK(theirs == ours);
}

void check_matrices(Game& game) {
    Mat4 a, b;
    for (std::uint32_t i = 0; i < 16; ++i) {
        a.m[i] = std::sin(static_cast<float>(i) * 1.7f) * 3;
        b.m[i] = std::cos(static_cast<float>(i) * 0.9f) * 5;
        // The game's function expects matrices that only move, turn and scale.
        if (i % 4 == 3) a.m[i] = b.m[i] = i == 15 ? 1.0f : 0.0f;
        storef(&game.cpu, kScratch + 4 * i, a.m[i]);
        storef(&game.cpu, kScratch + 64 + 4 * i, b.m[i]);
    }
    game.call("Multiply__6MatrixFPC6MatrixPC6Matrix", {kScratch + 128, kScratch, kScratch + 64});
    // The game multiplies row vectors and we use columns, so the order is the other way round.
    const Mat4 ours = b * a;
    float worst = 0;
    for (std::uint32_t i = 0; i < 16; ++i) {
        const auto theirs = static_cast<float>(loadf(&game.cpu, kScratch + 128 + 4 * i));
        worst = std::max(worst, std::abs(theirs - ours.m[i]));
    }
    std::printf("        largest difference %g\n", worst);
    CHECK(worst < 1e-5f);
}

std::uint32_t fake_ticks = 0;

// Feeds the game's own frame update a perfectly even clock and reads the step it works out.
double original_step_ms(Game& game, double fps) {
    constexpr double kTicksPerSecond = 162'000'000 / 4;
    double total = 0;
    constexpr int kFrames = 1000;
    for (int frame = 0; frame <= kFrames; ++frame) {
        fake_ticks = static_cast<std::uint32_t>(1'000'000 + frame * kTicksPerSecond / fps);
        game.call("System_Update_Normal__Fv");
        if (frame > 0) total += loadf(&game.cpu, game.machine.symbol("gUpdateTimeDelta"));
    }
    return total / kFrames * 1000;
}

void check_clock(Game& game) {
    // Only the timing matters here, so the clock is ours and the rest of the frame is skipped.
    game.machine.replace("OSGetTick", [](Cpu* c) { c->r[3] = fake_ticks; });
    const Function skip = [](Cpu* c) { c->r[3] = 0; };
    for (const char* name :
         {"MKMaterialInternal_Update__Fv", "MKWidget_Update__Fv", "Game_Update__Fv",
          "MKInput_DespatchEvents__Fv", "UpdateGlobalCollisionPrims__7MKClothFv",
          "Update__19MKDynamicBoneSystemFv", "Update__14MKClothManagerFv"}) {
        game.machine.replace(name, skip);
    }
    storef(&game.cpu, game.machine.symbol("gDisplay") + 0xC, 1.0 / 60);

    for (const auto& [fps, expected] : {std::pair{60.0, 16.0}, {180.0, 5.0}, {240.0, 4.0}, {2000.0, 0.0}}) {
        const double step = original_step_ms(game, fps);
        std::printf("        %4.0f fps: real frame %6.3f ms, the game counts %6.3f ms (%3.0f%% speed)\n",
                    fps, 1000 / fps, step, step * fps / 10);
        CHECK(std::abs(step - expected) < 0.01);
    }
    CHECK(std::abs(original_step_ms(game, 5) - 4000.0 / 60) < 0.01);
}

// The menu's background, decoded by the game and by us.
void check_video(Game& game) {
    const DiscFile* file = game.console.disc().find("video/menu_60.thp");
    CHECK(file != nullptr);
    if (!file) return;
    const auto video = game.console.disc().open(*file);
    const auto number = [&](std::uint64_t at) {
        const auto b = video->read(at, 4);
        return static_cast<std::uint32_t>(b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]);
    };
    constexpr std::uint32_t kData = 0x80C00000, kWork = 0x80D00000;
    constexpr std::array<std::uint32_t, 2> kPictures{0x80E00000, 0x80F00000};
    game.machine.replace("THPVideoDecode", game.machine.original("THPVideoDecode"));
    game.call("THPInit");
    std::array<double, 2> ms{};
    int worst = 0, frames = 0;
    std::uint64_t different = 0, total = 0;
    std::uint64_t at = number(0x28);
    for (std::uint32_t size = number(0x18); frames < 10; ++frames) {
        const auto frame = game.machine.bytes(kData, size);
        std::ranges::copy(video->read(at, size), frame.begin());
        const ThpPicture picture = read_thp_size(frame.subspan(16));
        const std::uint32_t pixels = picture.width * picture.height;
        const auto time = [](auto&& work) {
            const auto start = std::chrono::steady_clock::now();
            work();
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        };
        const std::uint32_t to = kPictures[0];
        ms[0] += time([&] {
            CHECK(game.call("THPVideoDecode", {kData + 16, to, to + pixels, to + pixels * 5 / 4, kWork}) == 0);
        });
        const auto out = game.machine.bytes(kPictures[1], pixels * 3 / 2);
        ms[1] += time([&] {
            decode_thp(frame.subspan(16), out.first(pixels), out.subspan(pixels, pixels / 4),
                       out.subspan(pixels * 5 / 4), ThpMistake::kKeep);
        });
        const auto theirs = game.machine.bytes(kPictures[0], pixels * 3 / 2);
        for (std::size_t i = 0; i < out.size(); ++i) {
            const int difference = std::abs(int{out[i]} - int{theirs[i]});
            worst = std::max(worst, difference);
            different += difference != 0;
        }
        total += out.size();
        at += size;
        size = number(at - size);
    }
    std::printf("        video: the original takes %.2f ms a picture, ours %.2f; %.3f%% of the values "
                "differ, by %d at most\n",
                ms[0] / frames, ms[1] / frames,
                100.0 * static_cast<double>(different) / static_cast<double>(total), worst);
    CHECK(worst <= 1);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    Game game(argv[1]);
    check_strings(game);
    check_crc(game);
    check_matrices(game);
    check_video(game);
    check_clock(game);
    return check::finish();
}
