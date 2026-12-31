# Roadmap

Each phase ends with something you can run. There are no dates: this is a hobby and an experiment.

## ✅ Phase 0: Groundwork
Build, tests, documentation, `ember-extract`, the frame clock and a first window.

## ✅ Phase 1: Can it be done?
Yes, with a change of plan. [What we found](feasibility.md).

- [x] Understand the texture (`.tex`, `.min`) and model (`.mdl`, `.mdg`) formats
- [x] Choose the graphics API and write the first real renderer
- [x] Show a character from the player's own disc in the window, with its textures
- [x] Run the first pieces of the original engine on PC: text, checksums, matrices and the clock
- [x] Decide how to bring over the rest: [translate, then replace](decisions.md)

## Phase 2: First level
- [x] One step from the disc image to the game: `play.cmd`
- [x] The original game starts, with its threads, files and clock
- [x] Its graphics, at the window's resolution
- [x] Main menu
- [ ] First level playable from start to end. Every part of it loads and works when a script takes
      Spyro there, and a person has started to play it, but not to the end
- [x] Sound and music
- [x] Videos
- [x] Controller and keyboard
- [x] Saved games
- [x] A steady 30 fps, like the original
- [ ] Lights that the game hides when something is in front of them. It asks the graphics chip whether
      they can be seen, and we do not answer yet. We have not found any in the first level

## Phase 3: Unlocked frame rate
- [ ] Make each frame cheaper. In the first level they take from 5 to 16 ms on our test PC (Ryzen 7
      7800X3D), and 180 fps leaves 5.6. Nearly half of it is translated code, which keeps the console's
      registers in memory; the rest is drawing, all in one thread
- [ ] Drive the game with the new clock
- [ ] Fix the code that assumes a fixed step ([known cases](timing.md#what-is-left))
- [ ] Compare jumps, combat and flight at 30, 60, 120, 180 and 240 fps

## Phase 4: Options in the game's menu
- [ ] Resolution, fullscreen and borderless, VSync, frame limit
- [ ] Widescreen, field of view, antialiasing
- [ ] Controls, mouse included

## Phase 5: Texture packs
- [ ] Load replacement textures up to 4K
- [ ] A tool that makes a pack from the player's own copy

## Phase 6: 1.0
- [ ] The whole game finished from start to end
- [ ] An installer that asks for the player's disc image

## Later
Mods, Linux and Steam Deck, more languages.
