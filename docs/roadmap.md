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
- [ ] Decide how to bring over the rest: [proposal](feasibility.md#proposal)

## Phase 2: First level
- [ ] Main menu
- [ ] First level playable from start to end
- [ ] Sound and music
- [ ] Controller, keyboard and mouse
- [ ] Saved games

## Phase 3: Unlocked frame rate
- [ ] Drive the game with the new clock
- [ ] Fix the code that assumes a fixed step ([known cases](timing.md#what-is-left))
- [ ] Compare jumps, combat and flight at 30, 60, 120, 180 and 240 fps

## Phase 4: Options in the game's menu
- [ ] Resolution, fullscreen and borderless, VSync, frame limit
- [ ] Widescreen, field of view, antialiasing
- [ ] Controls

## Phase 5: Texture packs
- [ ] Load replacement textures up to 4K
- [ ] A tool that makes a pack from the player's own copy

## Phase 6: 1.0
- [ ] The whole game finished from start to end, with the videos
- [ ] An installer that asks for the player's disc image

## Later
Mods, Linux and Steam Deck, more languages.
