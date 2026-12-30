// Runs functions of the original game, translated by recompile.py, and checks their results.
//   run_original <spyro06.elf>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/math.h"
#include "formats/crc32.h"
#include "symbols.h"
#include "table.h"

extern "C" {
void bad_address(Cpu* c, uint32_t address) {
    std::printf("the game used a bad address: %08X (called from %08X)\n", address, c->lr);
    std::exit(1);
}
void unsupported(Cpu*, uint32_t at, const char* what) {
    std::printf("not translated: %s at %08X\n", what, at);
    std::exit(1);
}
void call_address(Cpu* c, uint32_t address) {
    const uint32_t index = (address - TEXT_START) >> 2;
    if (index >= MEMORY_SIZE >> 2 || !c->functions[index]) bad_address(c, address);
    c->functions[index](c);
}
}

namespace {

constexpr uint32_t kScratch = 0x81000000;  // free memory for arguments
int failures = 0;

void report(const char* what, bool ok) {
    std::printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
    failures += !ok;
}

class Game {
public:
    explicit Game(const char* elf_path) : memory_(MEMORY_SIZE), functions_(MEMORY_SIZE >> 2) {
        std::ifstream file(elf_path, std::ios::binary);
        const std::vector<char> elf{std::istreambuf_iterator<char>(file), {}};
        if (elf.size() < 52) throw std::runtime_error("cannot read the ELF file");
        cpu.memory = memory_.data();
        cpu.functions = functions_.data();

        const auto number = [&](size_t at, int size) {
            uint32_t v = 0;
            for (int i = 0; i < size; ++i) v = v << 8 | static_cast<uint8_t>(elf.at(at + i));
            return v;
        };
        for (uint32_t i = 0; i < number(48, 2); ++i) {
            const uint32_t header = number(32, 4) + 40 * i;
            const uint32_t type = number(header + 4, 4), address = number(header + 12, 4);
            const uint32_t offset = number(header + 16, 4), size = number(header + 20, 4);
            if (type == 1 && address && size) {
                memcpy(at(&cpu, address, size), &elf.at(offset), size);
            }
        }
        for (unsigned i = 0; i < k_function_count; ++i) replace(k_functions[i].address, k_functions[i].function);
        cpu.r[2] = SYM__SDA2_BASE_;
        cpu.r[13] = SYM__SDA_BASE_;
        for (uint32_t i = 4; i < 8; ++i) cpu.gqr[i - 2] = i << 16 | i;  // as the console's start-up does
        store32(&cpu, 0x800000F8, 162'000'000);  // bus speed
    }

    // Puts one of our functions in place of the game's. This is how a port can move over bit by bit.
    void replace(uint32_t address, Function function) {
        functions_[(address - TEXT_START) >> 2] = function;
    }

    uint32_t call(uint32_t address, std::initializer_list<uint32_t> arguments = {}) {
        uint32_t i = 3;
        for (const uint32_t argument : arguments) cpu.r[i++] = argument;
        cpu.r[1] = SYM__stack_addr - 64;
        call_address(&cpu, address);
        return cpu.r[3];
    }

    uint32_t put(uint32_t address, const std::string& text) {
        memcpy(at(&cpu, address, static_cast<uint32_t>(text.size() + 1)), text.c_str(), text.size() + 1);
        return address;
    }
    std::string text(uint32_t address) { return reinterpret_cast<char*>(at(&cpu, address, 256)); }

    Cpu cpu{};

private:
    std::vector<uint8_t> memory_;
    std::vector<Function> functions_;
};

void check_strings(Game& game) {
    const uint32_t a = game.put(kScratch, "A001_Spyro.TEX"), b = game.put(kScratch + 64, "a001_spyro.tex");
    report("Str_CompareIgnoreCase finds equal names",
           game.call(SYM_Str_CompareIgnoreCase__FPCcPCc, {a, b}) == 0);
    game.put(b, "a001_spyrp.tex");
    report("Str_CompareIgnoreCase finds different names",
           game.call(SYM_Str_CompareIgnoreCase__FPCcPCc, {a, b}) != 0);

    game.cpu.f[1][0] = 3.14159;
    game.cpu.cr[1] = 2;  // tells the function that there are decimals among its arguments
    const uint32_t format = game.put(kScratch + 128, "%s|%05d|%x|%.3f");
    const std::string out = game.text(game.call(
        SYM_Str_Printf__FPCce, {format, game.put(kScratch + 192, "Sparx"), 42, 0xBEEF}));
    report("Str_Printf writes text, whole numbers and decimals", out == "Sparx|00042|beef|3.142");
}

void check_crc(Game& game) {
    const std::string text = "123456789";
    game.call(SYM_Crc_MakeTable__Fv);
    const uint32_t theirs = game.call(SYM_Crc_Calculate__FPCvi, {game.put(kScratch, text), 9});
    const uint32_t ours = ember::crc32({reinterpret_cast<const uint8_t*>(text.data()), text.size()});
    std::printf("        original %08X, ours %08X\n", theirs, ours);
    report("Crc_Calculate gives the same as our crc32", theirs == ours);
}

void check_matrices(Game& game) {
    ember::Mat4 a, b;
    for (uint32_t i = 0; i < 16; ++i) {
        a.m[i] = std::sin(i * 1.7f) * 3;
        b.m[i] = std::cos(i * 0.9f) * 5;
        // The game's function expects matrices that only move, turn and scale.
        if (i % 4 == 3) a.m[i] = b.m[i] = i == 15 ? 1.0f : 0.0f;
        storef(&game.cpu, kScratch + 4 * i, a.m[i]);
        storef(&game.cpu, kScratch + 64 + 4 * i, b.m[i]);
    }
    game.call(SYM_Multiply__6MatrixFPC6MatrixPC6Matrix, {kScratch + 128, kScratch, kScratch + 64});
    // The game multiplies row vectors and we use columns, so the order is the other way round.
    const ember::Mat4 ours = b * a;
    float worst = 0;
    for (uint32_t i = 0; i < 16; ++i) {
        const auto theirs = static_cast<float>(loadf(&game.cpu, kScratch + 128 + 4 * i));
        worst = std::max(worst, std::abs(theirs - ours.m[i]));
    }
    std::printf("        largest difference %g\n", worst);
    report("Matrix::Multiply gives the same as our Mat4", worst < 1e-5f);
}

uint32_t fake_ticks = 0;

// Feeds the game's own frame update a perfectly even clock and reads the step it works out.
double original_step_ms(Game& game, double fps) {
    constexpr double kTicksPerSecond = 162'000'000 / 4;
    double total = 0;
    constexpr int kFrames = 1000;
    for (int frame = 0; frame <= kFrames; ++frame) {
        fake_ticks = static_cast<uint32_t>(1'000'000 + frame * kTicksPerSecond / fps);
        game.call(SYM_System_Update_Normal__Fv);
        if (frame > 0) total += loadf(&game.cpu, SYM_gUpdateTimeDelta);
    }
    return total / kFrames * 1000;
}

void check_clock(Game& game) {
    // Only the timing matters here, so the clock is ours and the rest of the frame is skipped.
    game.replace(SYM_OSGetTick, [](Cpu* c) { c->r[3] = fake_ticks; });
    const Function skip = [](Cpu* c) { c->r[3] = 0; };
    for (const uint32_t address :
         {SYM_MKMaterialInternal_Update__Fv, SYM_MKWidget_Update__Fv, SYM_Game_Update__Fv,
          SYM_MKInput_DespatchEvents__Fv, SYM_UpdateGlobalCollisionPrims__7MKClothFv,
          SYM_Update__19MKDynamicBoneSystemFv, SYM_Update__14MKClothManagerFv}) {
        game.replace(address, skip);
    }
    storef(&game.cpu, SYM_gDisplay + 0xC, 1.0 / 60);

    for (const auto& [fps, expected] : {std::pair{60.0, 16.0}, {180.0, 5.0}, {240.0, 4.0}, {2000.0, 0.0}}) {
        const double step = original_step_ms(game, fps);
        std::printf("        %4.0f fps: real frame %6.3f ms, the game counts %6.3f ms (%3.0f%% speed)\n",
                    fps, 1000 / fps, step, step * fps / 10);
        report("System_Update_Normal counts whole milliseconds", std::abs(step - expected) < 0.01);
    }
    report("a long frame counts as four", std::abs(original_step_ms(game, 5) - 4000.0 / 60) < 0.01);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("usage: run_original <spyro06.elf>\n", stderr);
        return 2;
    }
    try {
        Game game(argv[1]);
        std::printf("%u functions of the original game loaded\n", k_function_count);
        check_strings(game);
        check_crc(game);
        check_matrices(game);
        check_clock(game);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
    std::printf(failures ? "%d checks FAILED\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
