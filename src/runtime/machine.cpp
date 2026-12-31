#include "runtime/machine.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <utility>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "formats/endian.h"
#include "formats/text.h"
#include "runtime/frame_steps.h"
#include "runtime/table.h"

namespace purple {
namespace {

constexpr std::uint32_t kMemoryStart = 0x80000000;
constexpr std::uint32_t kGraphicsQueue = 0xCC008000;  // 32 bytes; all of them add to its end
Machine* g_machine = nullptr;

// What the game wrote to the graphics chip and we have not sent yet.
std::array<std::uint8_t, 8192> g_graphics;

bool is_one_of(char c, std::string_view options) { return options.find(c) != options.npos; }

}  // namespace

Memory::Memory() {
    constexpr std::size_t kSize = SCRATCH_START - kMemoryStart + SCRATCH_SIZE;
    start_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kSize, MEM_RESERVE, PAGE_NOACCESS));
    if (!start_ || !VirtualAlloc(start_, MEMORY_SIZE, MEM_COMMIT, PAGE_READWRITE) ||
        !VirtualAlloc(start_ + (SCRATCH_START - kMemoryStart), SCRATCH_SIZE, MEM_COMMIT,
                      PAGE_READWRITE)) {
        throw std::runtime_error("there is not enough memory for the game");
    }
}

Memory::~Memory() { VirtualFree(start_, 0, MEM_RELEASE); }

void Machine::send_graphics() {
    const std::size_t size = static_cast<std::size_t>(g_queue - g_graphics.data());
    g_queue = g_graphics.data();
    if (graphics_queue) graphics_queue(std::span(g_graphics).first(size));
}

Machine& Machine::current() {
    if (!g_machine) throw std::logic_error("the game is not loaded");
    return *g_machine;
}

Machine::Machine(std::span<const std::uint8_t> elf)
    : functions_(MEMORY_SIZE >> 2) {
    if (elf.size() < 52 || load_be32(elf, 0) != 0x7F454C46) {
        throw FormatError("the game's program is not an ELF file");
    }
    const auto half = [&](std::size_t at) { return load_be32(elf, at - 2) & 0xFFFF; };
    const std::uint32_t sections = load_be32(elf, 32);
    const auto header = [&](std::uint32_t index, std::uint32_t field) {
        return load_be32(elf, std::size_t{sections} + index * 40ull + field * 4);
    };
    for (std::uint32_t i = 0; i < half(48); ++i) {
        const std::uint32_t type = header(i, 1), address = header(i, 3);
        const std::uint32_t offset = header(i, 4), size = header(i, 5);
        if (type == 1 && address != 0 && size != 0) {
            const auto target = bytes(address, size);
            if (target.empty() || offset > elf.size() || size > elf.size() - offset) {
                throw FormatError("the game's program is damaged");
            }
            std::ranges::copy(elf.subspan(offset, size), target.begin());
        }
        if (type != 2) continue;
        const std::uint32_t names_offset = header(header(i, 6), 4);
        const std::uint32_t names_size = header(header(i, 6), 5);
        const auto names = elf.subspan(names_offset, names_size);
        for (std::uint32_t at = offset; at + 16 <= offset + size; at += 16) {
            const std::string name = read_c_string(names, load_be32(elf, at));
            const std::uint32_t info = load_be32(elf, at + 12);
            if (name.empty() || (info & 0xFFFF) == 0) continue;
            const std::uint32_t value = load_be32(elf, at + 4);
            symbols_.try_emplace(name, value);
            if ((info >> 24 & 15) == 2) function_names_.push_back({value, name});
            if ((info >> 24 & 15) == 1) data_names_.push_back({value, name});
        }
    }
    std::ranges::sort(function_names_, {}, &Symbol::address);
    std::ranges::sort(data_names_, {}, &Symbol::address);

    for (unsigned i = 0; i < k_function_count; ++i) {
        functions_[(k_functions[i].address - TEXT_START) >> 2] = k_functions[i].function;
    }
    g_machine = this;
}

Machine::~Machine() { g_machine = nullptr; }

std::uint32_t Machine::find(std::string_view name) const {
    const auto it = symbols_.find(std::string(name));
    return it == symbols_.end() ? 0 : it->second;
}

std::uint32_t Machine::symbol(std::string_view name) const {
    const std::uint32_t address = find(name);
    if (address == 0) throw std::runtime_error("the game has no " + std::string(name));
    return address;
}

std::string Machine::describe(std::uint32_t address) const {
    return nearest(function_names_, address);
}
std::string Machine::describe_data(std::uint32_t address) const {
    return nearest(data_names_, address);
}

std::string Machine::nearest(const std::vector<Symbol>& names, std::uint32_t address) {
    auto it = std::ranges::upper_bound(names, address, {}, &Symbol::address);
    std::array<char, 24> text{};
    if (it == names.begin()) {
        std::snprintf(text.data(), text.size(), "%08X", address);
        return text.data();
    }
    --it;
    std::snprintf(text.data(), text.size(), "+0x%X", address - it->address);
    return it->name + text.data();
}

void Machine::replace(std::string_view name, Function function) {
    functions_[(symbol(name) - TEXT_START) >> 2] = function;
}

Function Machine::original(std::string_view name) const {
    const std::uint32_t address = symbol(name);
    for (unsigned i = 0; i < k_function_count; ++i) {
        if (k_functions[i].address == address) return k_functions[i].function;
    }
    throw std::runtime_error("not a function of the game: " + std::string(name));
}

Function Machine::running(std::string_view name) const {
    const std::uint32_t index = (find(name) - TEXT_START) >> 2;
    return index < functions_.size() ? functions_[index] : nullptr;
}

std::vector<std::string> Machine::function_names() const {
    std::vector<std::string> names;
    for (const Symbol& symbol : function_names_) names.push_back(symbol.name);
    return names;
}

Cpu Machine::make_cpu(std::uint32_t stack_top) {
    Cpu cpu{};
    cpu.memory = memory_.start();
    cpu.functions = functions_.data();
    cpu.r[1] = (stack_top & ~15u) - 16;
    cpu.r[2] = symbol("_SDA2_BASE_");
    cpu.r[13] = symbol("_SDA_BASE_");
    return cpu;
}

std::uint32_t Machine::call(Cpu& cpu, std::uint32_t address,
                            std::initializer_list<std::uint32_t> arguments) {
    std::uint32_t i = 3;
    for (const std::uint32_t argument : arguments) cpu.r[i++] = argument;
    call_address(&cpu, address);
    return cpu.r[3];
}

std::span<std::uint8_t> Machine::bytes(std::uint32_t address, std::uint32_t size) {
    if (size > MEMORY_SIZE || !IN_MEMORY(address, size)) return {};
    return {memory_.start() + (address & 0x3FFFFFFF), size};
}

std::string read_text(std::uint32_t address) {
    std::string text;
    while (true) {
        const auto byte = Machine::current().bytes(address++, 1);
        if (byte.empty() || byte[0] == 0) return text;
        text += static_cast<char>(byte[0]);
    }
}

std::string format_text(Cpu* c, int format_index) {
    const std::string format = read_text(c->r[3 + format_index]);
    int next_integer = 4 + format_index, next_float = 1;
    std::uint32_t overflow = c->r[1] + 8;
    const auto integer = [&] {
        if (next_integer <= 10) return c->r[next_integer++];
        overflow += 4;
        return load32(c, overflow - 4);
    };
    const auto real = [&] {
        if (next_float <= 8) return c->f[next_float++][0];
        overflow = (overflow + 7) & ~7u;
        overflow += 8;
        return double_of_bits(std::uint64_t{load32(c, overflow - 8)} << 32 | load32(c, overflow - 4));
    };
    std::string out;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%') {
            out += format[i];
            continue;
        }
        std::string spec = "%";
        while (++i < format.size() && is_one_of(format[i], "-+ #0123456789.lh*")) {
            if (format[i] == '*') {
                spec += std::to_string(static_cast<int>(integer()));
            } else if (format[i] != 'l' && format[i] != 'h') {
                spec += format[i];
            }
        }
        if (i == format.size()) break;
        std::array<char, 512> piece{};
        const char kind = format[i];
        if (kind == '%') {
            out += '%';
        } else if (kind == 's') {
            out += read_text(integer());
        } else if (is_one_of(kind, "feEgG")) {
            std::snprintf(piece.data(), piece.size(), (spec + kind).c_str(), real());
            out += piece.data();
        } else if (is_one_of(kind, "diuxXcop")) {
            spec += kind == 'p' ? 'X' : kind;
            std::snprintf(piece.data(), piece.size(), spec.c_str(), integer());
            out += piece.data();
        } else {
            out += spec + kind;
        }
    }
    return out;
}

}  // namespace purple

using purple::Machine;

extern "C" {

double g_frame_length = 1;
std::uint32_t g_new_count = 1;

double each_frame_whole(double number) {
    if (g_frame_length >= 1) return number;
    static std::minstd_rand random;
    // The original lost half of one in each of its frames.
    const double chance = std::uniform_real_distribution(0.0, 1.0)(random);
    return std::max(number - g_frame_length / 2, 0.0) + chance;
}

void bad_address(Cpu* c, std::uint32_t address) {
    std::array<char, 200> text{};
    std::snprintf(text.data(), text.size(), "the game used a bad address, %08X; last return to %s",
                  address, Machine::current().describe(c->lr).c_str());
    throw std::runtime_error(text.data());
}

void unsupported(Cpu*, std::uint32_t at, const char* what) {
    throw std::runtime_error("instruction not translated: " + std::string(what) + " in " +
                             Machine::current().describe(at));
}

void call_address(Cpu* c, std::uint32_t address) {
    const std::uint32_t index = (address - TEXT_START) >> 2;
    if (index >= MEMORY_SIZE >> 2 || !c->functions[index]) bad_address(c, address);
    c->functions[index](c);
}

void wait_for_change(Cpu*) {
    if (Machine::current().waiting) Machine::current().waiting();
}

std::uint32_t load_device(Cpu* c, std::uint32_t address, std::uint32_t size) {
    if (address - SCRATCH_START <= SCRATCH_SIZE - size) {
        const std::uint8_t* p = c->memory + (address - purple::kMemoryStart);
        return size == 1 ? *p : size == 2 ? get16(p) : get32(p);
    }
    // Hardware registers: only the console's own libraries read them, and 0 means "ready".
    if (address >> 24 != 0xCC && address >> 24 != 0xC8) bad_address(c, address);
    return 0;
}

void store_device(Cpu* c, std::uint32_t address, std::uint32_t size, std::uint32_t value) {
    if ((address & ~31u) == purple::kGraphicsQueue) {
        put32(g_queue, value << (32 - 8 * size));
        g_queue += size;
        if (g_queue > g_queue_limit) Machine::current().send_graphics();
    } else if (address - SCRATCH_START <= SCRATCH_SIZE - size) {
        std::uint8_t* p = c->memory + (address - purple::kMemoryStart);
        if (size == 4) put32(p, value);
        else if (size == 2) put16(p, value);
        else *p = static_cast<std::uint8_t>(value);
    } else if (address >> 24 != 0xCC && address >> 24 != 0xC8) {
        bad_address(c, address);
    }
}

std::uint8_t* g_queue = purple::g_graphics.data();
std::uint8_t* g_queue_limit = purple::g_graphics.data() + purple::g_graphics.size() - 8;

std::uint8_t* send_queue(std::uint8_t* end) {
    g_queue = end;
    Machine::current().send_graphics();
    return g_queue;
}

}  // extern "C"
