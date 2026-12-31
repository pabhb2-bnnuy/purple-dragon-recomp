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
      Spyro there, but a person still has to play it through
- [x] Sound and music
- [x] Videos
- [x] Controller and keyboard
- [x] Saved games

## Phase 3: Unlocked frame rate
- [ ] Make each frame cheaper: the busiest place of the first level so far still drops to 26 to 28 fps
      on our test PC, and no single part is to blame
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
