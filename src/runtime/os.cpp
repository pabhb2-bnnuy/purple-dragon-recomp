// The console's operating system. Its memory allocator, message queues, semaphores and calendar
// only use plain memory and the functions below, so those run as they are.
#include <algorithm>

#include "runtime/console.h"

namespace purple {

void install_os(Console& console) {
    Machine& m = console.machine();
    // Setting up hardware that is not there, and caches and settings that do not matter here.
    for (const char* name :
         {"OSInit", "OSRegisterVersion", "OSRegisterResetFunction", "__OSSetInterruptHandler",
          "__OSUnmaskInterrupts", "__OSMaskInterrupts", "OSSetCurrentContext", "OSClearContext",
          "OSSetIdleFunction", "LCEnable", "LCQueueWait", "DCEnable", "DCInvalidateRange",
          "DCFlushRange", "DCStoreRange", "DCFlushRangeNoSync", "ICInvalidateRange", "PPCSync",
          "PPCMtwpar", "PPCMthid2", "PPCMtmsr", "PPCMtdec", "PPCSetFpNonIEEEMode"}) {
        m.replace(name, nothing);
    }
    for (const char* name : {"PPCMfmsr", "OSGetResetButtonState", "OSGetResetCode",
                             "OSGetLanguage", "OSGetFontEncode"}) {
        m.replace(name, return_zero);
    }
    m.replace("PPCMfhid2", [](Cpu* c) { c->r[3] = 0x10000000; });  // scratch memory: on
    m.replace("OSGetSoundMode", [](Cpu* c) { c->r[3] = 1; });  // stereo

    m.replace("OSGetArenaLo", [](Cpu* c) { c->r[3] = Console::current().os.arena_low; });
    m.replace("OSGetArenaHi", [](Cpu* c) { c->r[3] = Console::current().os.arena_high; });
    m.replace("OSSetArenaLo", [](Cpu* c) { Console::current().os.arena_low = c->r[3]; });
    m.replace("OSSetArenaHi", [](Cpu* c) { Console::current().os.arena_high = c->r[3]; });

    m.replace("DCZeroRange", [](Cpu* c) {
        std::ranges::fill(Machine::current().bytes(c->r[3] & ~31u, (c->r[4] + 31) & ~31u),
                          std::uint8_t{0});
    });
    // Copies between main memory and the processor's scratch memory, in 32-byte blocks.
    const Function copy_blocks = [](Cpu* c) {
        const std::uint32_t blocks = c->r[5] == 0 ? 128 : c->r[5];
        for (std::uint32_t i = 0; i < blocks * 32; i += 4) {
            store32(c, c->r[3] + i, load32(c, c->r[4] + i));
        }
    };
    m.replace("LCLoadBlocks", copy_blocks);
    m.replace("LCStoreBlocks", copy_blocks);

    // Time
    m.replace("OSGetTick", [](Cpu* c) {
        Console::current().threads().check();
        c->r[3] = static_cast<std::uint32_t>(Console::current().ticks());
    });
    const Function get_time = [](Cpu* c) {
        Console::current().threads().check();
        const std::uint64_t now = Console::current().ticks();
        c->r[3] = static_cast<std::uint32_t>(now >> 32);
        c->r[4] = static_cast<std::uint32_t>(now);
    };
    m.replace("OSGetTime", get_time);
    m.replace("__OSGetSystemTime", get_time);

    // Interrupts
    m.replace("OSDisableInterrupts", [](Cpu* c) {
        c->r[3] = Console::current().threads().enable_interrupts(false);
    });
    m.replace("OSEnableInterrupts", [](Cpu* c) {
        c->r[3] = Console::current().threads().enable_interrupts(true);
        Console::current().threads().check();
    });
    m.replace("OSRestoreInterrupts", [](Cpu* c) {
        c->r[3] = Console::current().threads().enable_interrupts(c->r[3] != 0);
        Console::current().threads().check();
    });

    // Threads
    m.replace("OSGetCurrentThread",
              [](Cpu* c) { c->r[3] = Console::current().threads().current_id(); });
    m.replace("OSCreateThread", [](Cpu* c) {
        Console::current().threads().create(c->r[3], c->r[4], c->r[5], c->r[6],
                                            static_cast<int>(c->r[8]));
        c->r[3] = 1;
    });
    m.replace("OSResumeThread", [](Cpu* c) { Console::current().threads().resume(c->r[3]); });
    m.replace("OSSuspendThread", [](Cpu* c) { Console::current().threads().suspend(c->r[3]); });
    m.replace("OSCancelThread", [](Cpu* c) { Console::current().threads().cancel(c->r[3]); });
    m.replace("OSYieldThread", [](Cpu*) {
        Console::current().threads().check();
        Console::current().threads().yield();
    });
    m.replace("OSInitThreadQueue", [](Cpu* c) {
        store32(c, c->r[3], 0);
        store32(c, c->r[3] + 4, 0);
    });
    m.replace("OSSleepThread", [](Cpu* c) { Console::current().threads().sleep(c->r[3]); });
    m.replace("OSWakeupThread", [](Cpu* c) { Console::current().threads().wake(c->r[3]); });

    // Messages
    m.replace("OSReport", [](Cpu* c) { Console::current().message(format_text(c, 0)); });
    m.replace("OSPanic", [](Cpu* c) {
        throw std::runtime_error("the game stopped at " + read_text(c->r[3]) + ":" +
                                 std::to_string(c->r[4]) + ": " + format_text(c, 2));
    });
    m.replace("OSFatal", [](Cpu* c) {
        throw std::runtime_error("the game stopped: " + read_text(c->r[5]));
    });
    m.replace("OSResetSystem", [](Cpu*) { Console::current().stop(); });
}

}  // namespace purple
