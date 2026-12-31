// Functions of the game that we have written again. Each one does what the original did, and
// tests/test_original.cpp compares them.
#include "runtime/console.h"
#include "video/thp.h"

namespace purple {
namespace {

// Decodes a picture of a video: address of the data, where to put the three parts, and memory to
// work in. Returns 0 if all went well.
void decode_video(Cpu* c) {
    const auto from = [&](std::uint32_t address) {
        // As far as the end of the memory.
        const std::uint32_t offset = address & 0x3FFFFFFF;
        return offset < MEMORY_SIZE ? Machine::current().bytes(address, MEMORY_SIZE - offset)
                                    : std::span<std::uint8_t>{};
    };
    try {
        decode_thp(from(c->r[3]), from(c->r[4]), from(c->r[5]), from(c->r[6]));
        c->r[3] = 0;
    } catch (const std::runtime_error& error) {
        Console::current().message(std::string(error.what()) + "\n");
        c->r[3] = 11;  // unknown format; the game stops the video
    }
}

}  // namespace

void install_replacements(Console& console) {
    console.machine().replace("THPVideoDecode", decode_video);
}

}  // namespace purple
