# Architecture

Small libraries with one job each. Dependencies point one way, and only `app` knows about all of
them.

```text
src/app ───► src/renderer ───► SDL3
   │              │
   └──────────────┴──────────► src/core      clock, limiter and maths; no dependencies
                  └──────────► src/formats   readers for the disc and its files; no dependencies

tools/extract ───────────────► src/formats
tools/recompile                a separate experiment; needs the player's disc
```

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

## `src/renderer`
Draws with SDL_GPU, on Direct3D 12 for now. The picture goes to a texture of ours and is then copied
to the window, so later the game can be drawn at a different size from the window. Shaders are HLSL,
compiled during the build with the Windows SDK's `dxc`.

The light is a simple one for the viewer, and reflections are approximate. Neither is the game's.

## `src/app`
Owns the window and the main loop. `GameFiles` finds things on the disc by name. For now the
program is a model viewer.

## `tools/recompile`
Translates the original program to C and runs pieces of it. See [feasibility](feasibility.md).

## Where new parts will go
Folders are created when there is something to put in them:

| Folder | Phase | For |
|---|---|---|
| `src/engine` | 2 | Krome's engine: models, animation, collision, scenes |
| `src/platform` | 2 | Sound, input and saved games |
| `src/game` | 2 | This game's own logic: characters, enemies, levels |
