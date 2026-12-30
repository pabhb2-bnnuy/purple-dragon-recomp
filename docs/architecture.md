# Architecture

Small libraries with one job each. Dependencies point one way, and only `app` knows about all of
them.

```text
src/app ─────────► src/core      frame clock and limiter; no dependencies
   │
   └──► SDL3

tools/extract ───► src/formats   disc and archive readers; no dependencies
```

`app` does not read game files yet, so it does not use `formats` until phase 1.

## `src/core`
Pure logic. `FrameClock` and `FrameLimiter` are *given* the time instead of asking for it, so tests
can run ten seconds at 5000 fps instantly.

## `src/formats`
Everything reads through `ByteSource`, a block of bytes with random access. Sources stack:

```text
RkvArchive ► SliceSource (one file on the disc) ► CisoSource ► FileSource
```

Because of that, the game will be able to read straight from the player's image without unpacking
it. Bounds are checked in one place, `ByteSource::read`, and damaged input throws `FormatError`.

## `src/app`
Owns the window and the main loop. Its drawing uses SDL's simple renderer, which is a placeholder
until phase 1.

## Where new parts will go
Folders are created when there is something to put in them:

| Folder | Phase | For |
|---|---|---|
| `src/renderer` | 1 | Graphics |
| `src/engine` | 1 | Krome's engine: models, animation, collision, scenes |
| `src/platform` | 2 | Sound, input and saved games |
| `src/game` | 2 | This game's own logic: characters, enemies, levels |
