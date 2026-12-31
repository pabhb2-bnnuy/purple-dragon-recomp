// The console's disc drive, video output, sound and controllers.
#include <algorithm>

#include "core/slow_notes.h"
#include "runtime/console.h"

namespace purple {
namespace {

// Fields of the console's DVDFileInfo.
constexpr std::uint32_t kFileStart = 0x30, kFileLength = 0x34, kFileCallback = 0x38;

const DiscFile* find_file(std::uint32_t name) {
    std::string path = read_text(name);
    while (path.starts_with('/')) path.erase(0, 1);
    return Console::current().disc().find(path);
}

void open_file(Cpu* c) {
    const DiscFile* file = find_file(c->r[3]);
    const std::uint32_t info = c->r[4];
    if (file) {
        store32(c, info + kFileStart, static_cast<std::uint32_t>(file->offset));
        store32(c, info + kFileLength, static_cast<std::uint32_t>(file->size));
        store32(c, info + kFileCallback, 0);
    }
    c->r[3] = file != nullptr;
}

void read_file(Cpu* c) {
    const std::uint32_t info = c->r[3], length = c->r[5], offset = c->r[6];
    const auto target = Machine::current().bytes(c->r[4], length);
    const std::uint32_t size = load32(c, info + kFileLength);
    if (target.size() != length || offset > size) bad_address(c, c->r[4]);
    // Reads are rounded up to 32 bytes, so the last one can go past the end of the file.
    const std::uint32_t available = std::min(length, size - offset);
    const DiscFile file{"", load32(c, info + kFileStart), size};
    const SlowNote note("reading the disc");
    Console::current().disc().open(file)->read(offset, target.first(available));
    c->r[3] = length;
}

}  // namespace

void install_disc(Console& console) {
    Machine& m = console.machine();
    m.replace("DVDInit", nothing);
    m.replace("DVDSetAutoFatalMessaging", return_zero);
    m.replace("DVDOpen", open_file);
    m.replace("DVDClose", [](Cpu* c) { c->r[3] = 1; });
    m.replace("DVDReadPrio", read_file);
    m.replace("DVDSeekPrio", return_zero);
    m.replace("DVDSeekAsyncPrio", [](Cpu* c) {
        Console::current().interrupt(c->r[5], {0, c->r[3]});
        c->r[3] = 1;
    });
    m.replace("DVDCancel", return_zero);
    m.replace("DVDCheckDisk", [](Cpu* c) { c->r[3] = 1; });
    m.replace("DVDGetDriveStatus", return_zero);
    m.replace("DVDGetCommandBlockStatus", return_zero);
    m.replace("DVDConvertPathToEntrynum", [](Cpu* c) {
        const auto& files = Console::current().disc().files();
        const DiscFile* file = find_file(c->r[3]);
        c->r[3] = file ? static_cast<std::uint32_t>(file - files.data()) + 1 : 0xFFFFFFFF;
    });
}

void install_video(Console& console) {
    Machine& m = console.machine();
    for (const char* name :
         {"VIInit", "VIConfigure", "VIConfigurePan", "VIFlush", "VISetNextFrameBuffer"}) {
        m.replace(name, nothing);
    }
    m.replace("VIGetTvFormat", return_zero);  // NTSC
    m.replace("VISetBlack", [](Cpu* c) { Console::current().video.black = c->r[3] != 0; });
    m.replace("VIGetRetraceCount", [](Cpu* c) {
        Console::current().threads().check();
        c->r[3] = Console::current().retraces();
    });
    m.replace("VIGetNextField", [](Cpu* c) { c->r[3] = Console::current().retraces() & 1; });
    m.replace("VIWaitForRetrace", [](Cpu* c) {
        const std::uint32_t before = Console::current().retraces();
        while (Console::current().retraces() == before) {
            Console::current().threads().sleep(Machine::current().symbol("retraceQueue"));
        }
        (void)c;
    });
    m.replace("VISetPreRetraceCallback",
              [](Cpu* c) { std::swap(c->r[3], Console::current().video.before_retrace); });
    m.replace("VISetPostRetraceCallback",
              [](Cpu* c) { std::swap(c->r[3], Console::current().video.after_retrace); });
}

void install_sound(Console& console) {
    Machine& m = console.machine();
    // Extra memory where the console keeps its sounds.
    console.sound_memory.assign(16 * 1024 * 1024, 0);
    m.replace("ARInit", [](Cpu* c) { c->r[3] = 0x4000; });
    m.replace("ARGetBaseAddress", [](Cpu* c) { c->r[3] = 0x4000; });
    m.replace("ARGetDMAStatus", return_zero);
    m.replace("ARQInit", nothing);
    m.replace("ARQPostRequest", [](Cpu* c) {
        const std::uint32_t request = c->r[3], length = c->r[9], callback = c->r[10];
        const bool to_sound = c->r[5] == 0;
        const std::uint32_t main_address = to_sound ? c->r[7] : c->r[8];
        const std::uint32_t sound_address = to_sound ? c->r[8] : c->r[7];
        std::vector<std::uint8_t>& sound = Console::current().sound_memory;
        const auto main = Machine::current().bytes(main_address, length);
        if (main.size() != length || sound_address > sound.size() ||
            length > sound.size() - sound_address) {
            bad_address(c, main_address);
        }
        const auto other = std::span(sound).subspan(sound_address, length);
        if (to_sound) {
            std::ranges::copy(main, other.begin());
        } else {
            std::ranges::copy(other, main.begin());
        }
        Console::current().interrupt(callback, {request});
        // Now, because the game waits for this in a loop that calls nothing.
        Console::current().threads().check();
    });

    // The libraries that manage voices and effects run as they are. They tell the sound chip what to
    // do through these messages: a first one that says "a list of commands follows", and the list.
    m.replace("__AXOutInitDSP", nothing);
    m.replace("DSPCheckMailToDSP", return_zero);
    m.replace("DSPSendMailToDSP", [](Cpu* c) {
        if (c->r[3] >> 16 == 0xBABE) return;
        Console::current().mixer().run(c->r[3]);
        Console::current().interrupt(Machine::current().symbol("__AXDSPResumeCallback"), {});
    });
    // The chip is always ready by the time it gets the next list, so there is nothing to hurry.
    m.replace("DSPAssertTask", nothing);
    m.replace("DSPCancelTask", [](Cpu*) {
        Console::current().interrupt(Machine::current().symbol("__AXDSPDoneCallback"), {});
    });

    // The way out: the game says which 5 ms come next, and is asked again when they start.
    m.replace("AIInit", nothing);
    m.replace("AIReset", nothing);
    m.replace("AIInitDMA", [](Cpu* c) {
        Console::current().sound.address = c->r[3];
        Console::current().sound.size = c->r[4];
    });
    m.replace("AIStartDMA", [](Cpu*) { Console::current().sound.playing = true; });
    m.replace("AIStopDMA", [](Cpu*) { Console::current().sound.playing = false; });
    m.replace("AIGetDMAStartAddr",
              [](Cpu* c) { c->r[3] = Console::current().sound.address & 0x1FFFFFE0; });
    m.replace("AIRegisterDMACallback",
              [](Cpu* c) { std::swap(c->r[3], Console::current().sound.next_wanted); });
    m.replace("AISetDSPSampleRate",
              [](Cpu* c) { Console::current().sound.rate = c->r[3] == 0 ? 32000 : 48000; });
    m.replace("AIGetDSPSampleRate",
              [](Cpu* c) { c->r[3] = Console::current().sound.rate == 32000 ? 0 : 1; });
    // For playing music straight from the disc, which this game does not do.
    for (const char* name : {"AISetStreamPlayState", "AISetStreamVolLeft", "AISetStreamVolRight"}) {
        m.replace(name, nothing);
    }
}

void install_pads(Console& console) {
    Machine& m = console.machine();
    m.replace("PADInit", [](Cpu* c) { c->r[3] = 1; });
    m.replace("PADReset", [](Cpu* c) { c->r[3] = 1; });
    m.replace("PADControlMotor", nothing);
    m.replace("PADRead", [](Cpu* c) {
        const std::uint32_t out = c->r[3];
        for (int port = 0; port < 4; ++port) {
            const auto& read = Console::current().read_pad;
            const PadState pad = read ? read(port) : PadState{};
            const std::uint32_t at = out + static_cast<std::uint32_t>(port) * 12;
            store16(c, at, pad.buttons);
            const std::array<int, 9> rest{pad.stick_x,  pad.stick_y, pad.camera_x,
                                          pad.camera_y, pad.left,    pad.right,
                                          0,            0,           pad.connected ? 0 : -1};
            for (std::uint32_t i = 0; i < rest.size(); ++i) {
                store8(c, at + 2 + i, static_cast<std::uint32_t>(rest[i]));
            }
        }
        c->r[3] = 0;
    });
}

void install_graphics(Console& console) {
    // The console's graphics library runs as it is: it turns calls into commands for the graphics
    // chip, which we receive through Machine::graphics_queue. Only the waiting is replaced.
    static const auto finish = [] {
        Console& console = Console::current();
        console.machine().send_graphics();
        if (console.graphics.finish) console.graphics.finish();
    };
    Machine& m = console.machine();
    const Function wait = [](Cpu*) {
        finish();
        Console::current().threads().check();
    };
    m.replace("GXDrawDone", wait);
    m.replace("GXWaitDrawDone", wait);
    m.replace("GXPixModeSync", nothing);
    // The console tells the game when it gets there. We wait here, which takes less than going on
    // and coming back, and this is only used when there is nothing else to draw.
    m.replace("GXSetDrawDone", [](Cpu*) {
        finish();
        Console::current().interrupt(Console::current().graphics.draw_done, {});
    });
    m.replace("GXSetDrawDoneCallback",
              [](Cpu* c) { std::swap(c->r[3], Console::current().graphics.draw_done); });
    m.replace("GXSetDrawSync", [](Cpu* c) {
        Console::current().machine().send_graphics();
        Console::current().interrupt(Console::current().graphics.draw_sync, {c->r[3] & 0xFFFF});
    });
    m.replace("GXSetDrawSyncCallback",
              [](Cpu* c) { std::swap(c->r[3], Console::current().graphics.draw_sync); });
}

}  // namespace purple
