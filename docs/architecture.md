# Architecture

Small libraries with one job each. Dependencies point one way, and only `app` knows about all of
them.

```text
src/app ──► src/graphics ──► src/formats
   │             └─────────► SDL3
   └──────► src/runtime ───► src/formats
                 └─────────► the translated game   made from the player's disc, in build/

tools/viewer ──► src/renderer ──► SDL3, src/core, src/formats
tools/extract ─► src/formats
```

`src/core` and `src/formats` depend on nothing.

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

Later, functions of the game itself will be replaced with readable C++ in the same way.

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
the system and `devices.cpp` for everything else.

## `src/graphics`
`GxCommands` reads the stream of commands and keeps the chip's settings. It knows nothing about
graphics cards, so tests feed it by hand. `GxRenderer` draws the result with SDL_GPU, on Direct3D 12
for now:

- One pair of shaders does what the chip did with fixed circuits. The game's settings are data for
  them, so there are no pauses to compile shaders while playing.
- Shapes are collected for a whole frame, and those drawn alike are joined.
- The picture is drawn at the window's size, not enlarged from the original 640 pixels.

Shaders are HLSL, compiled during the build with the Windows SDK's `dxc`.

## `src/app`
Owns the window, the controls and the options.

## `src/renderer` and `tools/viewer`
The model viewer from phase 1, which reads models by itself, without the game's code. It is useful to
check formats, and for the texture packs later.

## Where new parts will go
Folders are created when there is something to put in them:

| Folder | Phase | For |
|---|---|---|
| `src/sound` | 2 | The console's sound, mixed on PC |
| `src/game` | 3 | The game's own functions, rewritten in readable C++ |
