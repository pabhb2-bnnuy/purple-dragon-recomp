# Emberwing

*[Leer en español](README.es.md)*

An experiment in building a **native PC port** of *The Legend of Spyro: A New Beginning*
(GameCube, 2006) with **vibe coding**.

> ### 🧪 This is a vibe coding experiment
> Most of the code and documentation here is written by an AI,
> [Claude Code](https://claude.com/claude-code), directed by a person. The point is to find out
> how far these tools can go on something hard, and to learn to use them well. [AI.md](AI.md)
> explains how we work, and the [devlog](docs/devlog.md) records what went right and wrong.

> ### 🚧 Not playable yet
> What exists today is the groundwork: the build, a tool that reads the game disc, and the
> clock that will drive the game. See the [roadmap](docs/roadmap.md).

## What we are aiming for

- **Native.** The engine's code running on PC, not an emulator.
- **Any frame rate, for real.** 180 fps and beyond by driving the game's own clock. No frame
  interpolation and no smoothing tricks. [How it works](docs/timing.md).
- **Options inside the game's own menu.** Resolution, fullscreen, VSync, frame limit,
  widescreen and more.
- **4K texture packs.**
- **Code people can maintain.** Readable, tested and documented.

## You need your own copy of the game

This repository contains **no game files**, and never will: no disc image, no textures, sound or
models, and no code from the game's executable. You need a disc image made from your own copy of
the **USA GameCube release** (`G6SE7D`), as `.ciso`, `.iso` or `.gcm`. Please don't ask for one or
share links to one here.

## Build

On Windows 10 or 11 you need [Git](https://git-scm.com), [CMake](https://cmake.org) 3.25+,
[Ninja](https://ninja-build.org) and
[Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/) with the C++
workload. Then, in PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

This configures, builds and runs the tests. The first run downloads SDL3.

## Try it

Check your disc image, then look inside it:

```powershell
.\build\release\tools\extract\ember-extract.exe verify "path\to\your image.ciso"
.\build\release\tools\extract\ember-extract.exe extract "path\to\your image.ciso" extracted "*.tex"
```

Open the test window. The square crosses it in two seconds at any frame rate:

```powershell
.\build\release\src\app\emberwing.exe --limit 180
```

`L` changes the frame limit, `V` toggles VSync, `F11` toggles fullscreen and `Esc` quits.

## Find your way around

| Where | What |
|---|---|
| `src/core` | Frame clock and frame limiter |
| `src/formats` | Readers for the disc and Krome's file formats |
| `src/app` | The game's executable |
| `tools/extract` | `ember-extract`, the command-line extractor |
| `tests` | Automated tests; they need no game files |
| `docs` | [Architecture](docs/architecture.md), [decisions](docs/decisions.md), [roadmap](docs/roadmap.md), [timing](docs/timing.md), [RKV format](docs/formats/rkv.md), [devlog](docs/devlog.md) |

Want to help? Start with [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

- [OpenTLoS/ANB](https://github.com/OpenTLoS/ANB), the decompilation of the GameCube version,
  which is our map of the engine.
- [Starkka15/spyro-anb-pc](https://github.com/Starkka15/spyro-anb-pc), a PC port of the Xbox
  version. If you want to play on PC today, look there.
- [SDL](https://libsdl.org).

## Legal

The code is licensed under the [GPL-3.0](LICENSE). SDL is under the zlib licence.

This is an unofficial fan project, not affiliated with or endorsed by Krome Studios, Sierra
Entertainment, Activision or any other rights holder. Spyro and *The Legend of Spyro* are
trademarks of their owners.
