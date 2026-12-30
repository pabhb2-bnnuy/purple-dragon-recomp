# Decisions

Why things are the way they are. Add new ones at the end; if one is replaced, say so instead of
deleting it.

## 1. Start from the GameCube version
**December 2026.** We looked at three.

- **PS2:** no symbols, and the hardest graphics to bring over. The available recompiler describes
  its own graphics performance as very bad.
- **Xbox:** already has a [working port](https://github.com/Starkka15/spyro-anb-pc). It is
  machine-translated code, which is hard to read and extend.
- **GameCube:** the disc includes an executable with 34,472 symbols, and there is a public
  [decompilation](https://github.com/OpenTLoS/ANB).

GameCube is the slowest way to something playable, but the best way to code people can maintain.
Phase 1 tested whether it is practical: see [feasibility](feasibility.md).

## 2. C++20, CMake and SDL3
The original is C++, so its structure carries over. SDL3 covers windows, input and sound on every
system we may want. Its version and checksum are pinned, so builds are repeatable.

## 3. Player's own disc, read directly
Nothing from the game is distributed. Reading from the image, compressed or not, avoids a separate
unpacking step.

## 4. A variable time step, as in the original
The usual advice is to simulate at a fixed rate and interpolate the frames in between. We don't,
because the engine already works with variable steps and the goal is frames that are really
simulated. The cost is that code depending on the frame rate has to be found and fixed.
See [timing](timing.md).

## 5. GPL-3.0
Improvements to the port stay open for everybody.

## 6. SDL_GPU for graphics
It comes with SDL3, which we already use, and covers Direct3D 12, Vulkan and Metal with one set of
code. We only build the Direct3D 12 shaders for now; Linux will need the Vulkan ones.
