#pragma once

#include <functional>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "runtime/ppc.h"

namespace purple {

// The addresses that the game uses from 0x80000000 on. There is something in only two parts of
// them, main memory and the scratch memory, but all are reserved: so an address of the game needs
// nothing but a sum, and a wrong one stops the program instead of doing harm.
class Memory {
public:
    Memory();
    ~Memory();
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;
    [[nodiscard]] std::uint8_t* start() const { return start_; }

private:
    std::uint8_t* start_;
};

// The memory and functions of the translated game. There is one, because the translated code can
// only reach it through global functions.
class Machine {
public:
    // Loads the program. `elf` is the game's executable, as found on the disc.
    explicit Machine(std::span<const std::uint8_t> elf);
    ~Machine();
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    // The address of a function or variable by the name its authors gave it, or 0.
    [[nodiscard]] std::uint32_t find(std::string_view name) const;
    [[nodiscard]] std::uint32_t symbol(std::string_view name) const;  // throws if missing
    // "function+0x12", for messages.
    [[nodiscard]] std::string describe(std::uint32_t address) const;

    [[nodiscard]] std::string describe_data(std::uint32_t address) const;

    // Puts our function in place of one of the game's. This is how the port moves over to clean
    // code: arguments are in c->r[3]... and c->f[1]..., and the result goes in c->r[3].
    void replace(std::string_view name, Function function);
    // The game's own function, even if it has been replaced.
    [[nodiscard]] Function original(std::string_view name) const;
    // The one that runs now, or null if there is none with that name.
    [[nodiscard]] Function running(std::string_view name) const;
    [[nodiscard]] std::vector<std::string> function_names() const;

    // A processor ready to run code, with its own stack.
    [[nodiscard]] Cpu make_cpu(std::uint32_t stack_top);
    // Calls a function of the game.
    static std::uint32_t call(Cpu& cpu, std::uint32_t address,
                              std::initializer_list<std::uint32_t> arguments = {});

    [[nodiscard]] std::uint8_t* memory() { return memory_.start(); }
    // The bytes at an address, or an empty span if any of them is outside main memory.
    [[nodiscard]] std::span<std::uint8_t> bytes(std::uint32_t address, std::uint32_t size);

    // Receives what the game writes to the graphics chip, some at a time. `send_graphics` gives it
    // the last of it.
    std::function<void(std::span<const std::uint8_t>)> graphics_queue;
    void send_graphics();

    // Called while the game does nothing but wait for an interrupt.
    std::function<void()> waiting;

    static Machine& current();

private:
    Memory memory_;
    std::vector<Function> functions_;
    struct Symbol {
        std::uint32_t address;
        std::string name;
    };
    // Sorted by address.
    std::vector<Symbol> function_names_;
    std::vector<Symbol> data_names_;
    static std::string nearest(const std::vector<Symbol>& names, std::uint32_t address);
    std::unordered_map<std::string, std::uint32_t> symbols_;
};

// Text in the game's memory.
[[nodiscard]] std::string read_text(std::uint32_t address);
// Formats like printf, with the arguments a function of the game received after the format, which
// is argument number `format_index` (0 for r3).
[[nodiscard]] std::string format_text(Cpu* c, int format_index);

}  // namespace purple
