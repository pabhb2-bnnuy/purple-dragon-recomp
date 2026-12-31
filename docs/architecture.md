# Architecture

Small libraries with one job each. Dependencies point one way, and only `app` knows about all of
them.

```text
src/app ──► src/graphics ──► src/formats
   │             └─────────► SDL3
   └──────► src/runtime ───► src/formats, src/sound, src/video, src/saves
                 └─────────► the translated game   made from the player's disc, in build/

tools/viewer ──► src/renderer ──► SDL3, src/core, src/formats
tools/extract ─► src/formats
```

`src/core`, `src/formats`, `src/sound`, `src/video` and `src/saves` depend on nothing.

## How the game runs

```text
disc image ─► spyro06.elf ─► tools/recompile ─► C ─► the compiler ─► emberwing.exe
```

1. While building, `tools/recompile` turns each function of the original program into a C function
   that works on the console's registers and memory.
2. `src/runtime` replaces the console's libraries. It finds functions by name in the program's
   symbols and puts ours in their place: `machine.replace("VIWaitForRetrace", ...)`.
3. The game's code runs as it was. When it draws, it writes commands for the console's graphics chip,
   and `src/graphics` draws them on the PC's graphics card.

Functions of the game itself are replaced with readable C++ in the same way, in
`src/runtime/replacements.cpp`. The first one decodes the videos. `tests/test_original.cpp` runs both
versions and compares them.

## `src/core`
Pure logic. `FrameClock` and `FrameLimiter` are *given* the time instead of asking for it, so tests
can run ten seconds at 5000 fps instantly.

## `src/formats`
Everything reads through `ByteSource`, a block of bytes with random access. Sources stack:

```text
RkvArchive ► SliceSource (one file on the disc) ► CisoSource ► FileSource
```

Because of that, the game reads straight from the player's image without unpacking it. Bounds are checked in one place, `ByteSource::read`, and damaged input throws `FormatError`.

On top of those, `decode_texture`, `parse_material` and `parse_model` turn a file's bytes into plain
structures. They know nothing about graphics cards.

## `src/runtime`
`Machine` holds the console's memory and the translated functions. `Threads` runs the game's threads
as Windows fibers: one at a time and only switching at known points, so the game always sees the same
order of things. `Console` has the clock and the stand-ins for the console's libraries: `os.cpp` for
the system, `cards.cpp` for memory cards and `devices.cpp` for everything else.

A console interrupts the program whenever something happens. Here that is only possible when the game
calls one of our functions, so a loop that just waits for a value in memory to change would never
end. The translator finds those loops and adds a call to them.

## `src/sound`
The game's own sound library is translated too. Every 5 ms it leaves a list of commands for the sound
chip, and `Mixer` carries them out: it reads each voice from the sound memory, changes its pitch and
adds it to the mix. `src/app/speaker.cpp` sends the result to the sound card about 45 ms later, and
adjusts its speed very slightly so that it neither runs out nor falls behind.

## `src/video`
Decodes the pictures of `.thp` videos: the logos, some scenes and the background of the title. The
console's decoder has a small mistake that draws faint vertical lines, and ours does not.

## `src/saves`
`MemoryCard` keeps each saved file as a `.gci` in a folder. A file is written under another name
first, so a power cut cannot leave half of it, and deleting one keeps it as `.bak`.

## `src/graphics`
`GxCommands` reads the stream of commands and keeps the chip's settings. It knows nothing about
graphics cards, so tests feed it by hand. `GxRenderer` draws the result with SDL_GPU, on Direct3D 12
for now:

- One pair of shaders does what the chip did with fixed circuits. The game's settings are data for
  them, so there are no pauses to compile shaders while playing.
- Shapes are collected for a whole frame, and those drawn alike are joined.
- The picture is drawn at the window's size, not enlarged from the original 640 pixels.
- Copies of the picture, for glows and reflections, stay in the graphics card and are found by the
  address they would have in memory. When the game reads several consecutive ones as one, they are joined.

Shaders are HLSL, compiled during the build with the Windows SDK's `dxc`.

## `src/app`
Owns the window, the speaker, the controls and the options. Some of them are for tests:

| Option | For |
|---|---|
| `--drive <file>` | Plays by the orders in a file, such as `go`, `fight`, `near` or `shot`. The game stops while there are none, so an AI can look and then decide. The orders are in `driver.h` |
| `--press`, `--shots` | Presses buttons at given times, and saves pictures |
| `--speed`, `--seconds` | Runs the game's clock faster, and ends by itself |
| `--even` | Time in the game only passes while it waits, so every frame is alike on any PC, and goes as fast as it can |
| `--times` | Says every second how long frames take, and in what |
| `--record <file.wav>`, `--mute` | Saves the sound, or does not play it |
| `--saves <folder>` | Keeps saved games somewhere else, so that tests never touch yours |

## `src/renderer` and `tools/viewer`
The model viewer from phase 1, which reads models by itself, without the game's code. It is useful to
check formats, and for the texture packs later.

## Where new parts will go
Folders are created when there is something to put in them:

| Folder | Phase | For |
|---|---|---|
| `src/game` | 3 | The game's own functions, rewritten in readable C++ |
