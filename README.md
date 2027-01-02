# Purple Dragon Recomp

<img src="assets/icon.svg" width="96" alt="">

*[Leer en español](README.es.md)*

An unofficial **native PC port** of *The Legend of Spyro: A New Beginning* (GameCube, 2006), and an
experiment in **vibe coding**. It is a static recompilation: it translates the game from your own disc to C
and compiles it for PC. The graphics, sound, controls and options around it are new code.

> ### 🧪 This is a vibe coding experiment
> Most of the code and documentation here is written by an AI,
> [Claude Code](https://claude.com/claude-code), directed by a person. The point is to find out
> how far these tools can go on something hard, and to learn to use them well. [AI.md](AI.md)
> explains how we work, and the [devlog](docs/devlog.md) records what went right and wrong.

> ### 🚧 Early days
> The original game runs on PC with its videos, sound and saved games, drawn at your screen's
> resolution and at any frame rate. A person has started to play the first level, and later levels are
> untested. See the [roadmap](docs/roadmap.md).

## What we are aiming for

- **Native.** You give it your disc image and it makes a PC program from it. No emulator.
- **Any frame rate, for real.** 180 fps and beyond by driving the game's own clock. No frame
  interpolation and no smoothing tricks, unless you ask for them: see FSR in the options.
  [How it works](docs/timing.md).
- **Options inside the game's own menu.** Resolution, fullscreen, any picture shape, field of view,
  antialiasing or FSR, VSync, frame limit, how fast the camera turns, and a camera for the mouse.
- **Better graphics, only if you want them.** As it comes, the game looks as it did in 2006.
- **4K texture packs.**
- **Code people can maintain.** Readable, tested and documented.

## You need your own copy of the game

This repository contains **no game files**, and never will: no disc image, no textures, sound or
models, and no code from the game's executable. You need a disc image made from your own copy of
the **USA GameCube release** (`G6SE7D`), as `.ciso`, `.iso` or `.gcm`. Please don't ask for one or
share links to one here.

## Make the game and play

You need Windows 10 or 11, with a processor from 2013 or later (it has to have AVX2), and 4 GB free on the disk.

**Drag your disc image onto `play.cmd`**, and it installs the game. The first time it does all this:

1. It looks for what it needs to build the game: [Python](https://www.python.org) 3, [CMake](https://cmake.org) 3.25+,
   [Ninja](https://ninja-build.org) and [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/)
   with the C++ tools. If something is missing, it tells you what it is, how much it takes and its license, and if you say
   yes, it installs it with Windows' own `winget`. The compiler is the large one: about 5 GB.
2. It takes the program from your disc, translates it to C and compiles it for PC. It downloads 100 MB: SDL3, FSR, and what
   makes the HD textures and videos.
3. It makes all the textures and videos in HD from your disc, with all the power of your PC. It does not
   wait for the compiler: both go on at once. With a Radeon RX 6800 XT and a Ryzen 7 7800X3D, the whole installation takes
   about three and a half minutes. If you close the window, it goes on the next time.

And then it starts the game. After that, double-click `play.cmd`. Or, in PowerShell:

```powershell
.\play.cmd "path\to\your image.ciso"
```

What it makes from your disc stays in `build`. That part is the game's: please don't share it.

| | Keyboard | Controller (Xbox names) |
|---|---|---|
| Move, camera | `WASD`, arrows | Sticks |
| A, B, X, Y | `Space`, `J`, `K`, `L` | A, X, B, Y |
| L, R, Z | `Q`, `E`, `Shift` | Triggers (or LB), RB |
| Start | `Enter` | Menu |
| D-pad | `1` left, `2` right, `3` down, `4` up | D-pad |
| Skip a cutscene | `Esc` | View (the one on the left of Menu) |

You can connect a controller at any moment, and use it together with the keyboard. `F11` or `Alt+Enter`
changes between a window and the whole screen. It vibrates when the game wants it to: **Options → Rumble Feature**, which is
an option of the original, turns that off.

If Discord is open, it shows that you are playing and in which level. Only the Discord of your own PC is told. To hide it,
use the activity privacy settings of Discord itself.

### Options

Go to **Options → PC Options**, in the main menu or in the pause:

| | |
|---|---|
| Display | Window, borderless, or full screen, which changes your monitor's resolution |
| Resolution | Of the window, or of the picture when it covers the screen |
| Picture Shape | Automatic fills the window. Or 4:3, 16:10, 16:9, 21:9 and 32:9 |
| Field of View | How much more you see, in degrees. With a lot, you may see places that the game leaves empty |
| Antialiasing | Smoother edges. From 4x to 16x it draws more pixels, so it needs a better graphics card. **FSR** draws fewer, and finds the rest in the pictures before. **FSR Generative** also makes up one picture between every two |
| FSR Quality | How many pixels FSR draws. Native draws them all, and Performance one of every four |
| V-Sync, Frame Limit | As many frames as your monitor, a fixed number, or no limit at all |
| Camera Speed | How fast the stick and the arrow keys turn the camera. 100% is as in the original |
| Mouse Camera | The mouse turns the camera, as fast as you choose. Its left button is B, the right one X and the middle one Y |
| Button Icons | Those of your controller: Xbox, PlayStation, Switch or GameCube. Automatic follows the one that you use. Choose it yourself if your PC takes it for another one |

Which one? At 1920x1080 with a good card, 16x is the cleanest and FSR runs about as fast. With a 4K screen or a
slower card, FSR. The generative one is for when your PC does not reach the frames that your monitor can show,
and has at least 60 of its own: those it makes up look smoother, but the game does not answer any sooner. *Show
FPS* counts them apart. It is AMD's FSR 3.1, and works with cards of any brand.

**Options → Enhancements: Light** and **Enhancements: World** change how the game looks. Menus and texts
only change with HD Textures:

| | |
|---|---|
| Graphics | **Original**, as it comes. **Enhanced**, with everything below. Or Custom, with what you choose |
| Soft Particles | Fire and smoke fade where they touch something, and do not end in a straight line |
| Contact Shadows | A little darker where things meet: under rocks, between leaves, around Spyro's feet |
| Soft Shadows | The shadows of Spyro, his enemies and things do not have edges cut with scissors |
| Smooth Glow | What shines around crystals, lava and lights has no steps or stripes. It is a small change |
| See Farther | Fences, trees and stones are seen from three times farther away, and the fog starts to hide things later |
| Detailed Light | Stone, sand, wood and Spyro's scales have relief, they shine, and fire lights up what is near |
| Sun Rays | The light of the sun, or of the volcano, comes through between trees, rocks and ruins |
| Bounced Light | Lava, crystals and fire give their colour to the rocks, the ground and Spyro |
| Reflections | Ice, pools, crystals and polished floors reflect what is in front of them |
| Film Focus | In the cutscenes that the game draws, the characters are sharp and what is behind is out of focus |
| Hot Air | The air trembles over lava |
| Rich Colours | More contrast and more vivid colours, without burning what is bright |
| Sun Shadows | Trees, rocks and ruins cast their shadow where the sun of the level is |
| Glowing Mist | There is a little mist in the air, and the sun, fire and crystals light it up |
| Living Ground | Grass moves out of the way, snow keeps the tracks, and water makes waves |
| Rounder Models | Spyro, his enemies and his friends have curves instead of corners |
| Global Light | Each thing lights up and darkens those around it. It takes the place of Contact Shadows and Bounced Light |
| HD Textures | All the textures are four times larger and sharp from near: the world, the characters, the energy, the menus and the letters. They are made when the game is installed, from your disc |
| Deluxe Spyro | His skin and his gold shine, his wings let the light through, and they leave a violet trail when he glides |

They are kept in `settings.ini`, next to your saved games: `Saved Games\Purple Dragon Recomp`, in your user
folder. Those are ordinary `.gci` files, which GameCube tools and emulators also use.
The game saves by itself as you play, and shows a small floppy disk while it does. There are no memory cards any more.
`shaders.bin` is only there to avoid stutters: if you delete it, it is made again as you play.

The HD textures are in `hd-textures.bin`, also there, and take 250 MB. They come from your own copy of the game, so please
do not pass them on.

### Videos

The game's videos were small and had marks of squares everywhere. Here they are two and a half times larger, and clean. This is
not an option: they are made from your disc when the game is installed. They are in `hd-videos`, next to your saved games,
and take 1.4 GB. Please do not pass them on either.

If you delete them, or the textures, `play.cmd` makes them again. Without them, the game shows its own.

## Tools

To build and test without a disc image, run
`powershell -ExecutionPolicy Bypass -File tools\build.ps1`.

Check your disc image, then look inside it:

```powershell
.\build\release\tools\extract\purple-extract.exe verify "path\to\your image.ciso"
.\build\release\tools\extract\purple-extract.exe extract "path\to\your image.ciso" extracted "*.tex"
```

See Spyro, or any other of the 1,214 models:

```powershell
.\build\release\tools\viewer\purple-viewer.exe "path\to\your image.ciso"
.\build\release\tools\viewer\purple-viewer.exe "path\to\your image.ciso" --model A002_Sparx --limit 180
```

Left and right change model, the mouse turns it, its wheel zooms and `Space` pauses. `L` changes the frame limit, `V` toggles VSync, `F11` toggles fullscreen and `Esc` quits.

## Find your way around

| Where | What |
|---|---|
| `src/core` | Frame clock, frame limiter and maths |
| `src/formats` | Readers for the disc and Krome's file formats |
| `src/textures` | Prepares, packs and keeps the HD textures |
| `src/game` | Functions of the game written again in readable C++ |
| `src/runtime` | What the translated game needs around it: memory, threads, disc, video |
| `src/graphics` | Draws the game's own graphics commands with Direct3D 12 |
| `src/sound`, `src/video`, `src/saves` | Mixes the sound, decodes the videos, keeps the saved games |
| `src/presence` | Tells Discord what the player is doing |
| `src/app` | The game: window, controls and options |
| `src/hd`, `src/model` | `purple-hd-maker`, which makes the HD textures and videos, and the models that it runs |
| `src/renderer`, `tools/viewer` | The model viewer |
| `tools/extract` | `purple-extract`, the command-line extractor |
| `tools/recompile` | Translates the program on your disc to C |
| `tools/run` | `purple-run`, the game without a window, for development |
| `assets`, `tools/icon` | The icon, and what makes it from its drawing |
| `tests` | Automated tests; they need no game files |
| `docs` | [Architecture](docs/architecture.md), [decisions](docs/decisions.md), [roadmap](docs/roadmap.md), [timing](docs/timing.md), [feasibility](docs/feasibility.md), formats ([RKV](docs/formats/rkv.md), [TEX](docs/formats/tex.md), [MIN](docs/formats/min.md), [MDL](docs/formats/mdl.md), [BNI](docs/formats/bni.md)), [devlog](docs/devlog.md) |

Want to help? Start with [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

- [OpenTLoS/ANB](https://github.com/OpenTLoS/ANB), the decompilation of the GameCube version,
  which is our map of the engine.
- [Starkka15/spyro-anb-pc](https://github.com/Starkka15/spyro-anb-pc), a PC port of the Xbox
  version. If you want to play on PC today, look there.
- [SDL](https://libsdl.org).
- [AMD FidelityFX](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK), for FSR.
- [HDcube](https://github.com/Venomalia/HDcube) by Venomalia, the model that makes the HD textures.
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) by Xintao Wang and others, for the model that makes the HD videos.

## Legal

The code is licensed under the [GPL-3.0](LICENSE). SDL is under the zlib licence, AMD's FSR
under the MIT licence, the model of Real-ESRGAN under the BSD one, and HDcube under its own, which lets anyone use it
and pass it on as it is.
None of them is in this repository: the build downloads them.

This is an unofficial fan project, not affiliated with or endorsed by Krome Studios, Sierra
Entertainment, Activision or any other rights holder. Spyro and *The Legend of Spyro* are
trademarks of their owners.
