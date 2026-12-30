# Can it be done?

**Yes, but not by porting the decompiled source by hand from the start.** This is what phase 1 found
in December 2026.

## What works today

- **The game's art.** All 583 textures, 803 materials and 1,214 models on the disc are read and drawn
  on PC, with animation still to come.
- **The original engine's code.** `tools/recompile` translates the program on the player's disc to C.
  All of it compiles, and the few functions we have run give the right results.

## The decompilation is a map, not a base

[OpenTLoS/ANB](https://github.com/OpenTLoS/ANB) is very useful for understanding the engine, but we
cannot build on it yet:

- It lists 103 files as verified. 102 are Nintendo's libraries and only one, `Crc.cpp`, is the
  game's own.
- About 2,500 of the game's roughly 9,600 function bodies are still drafts.
- The rest often reads memory at fixed positions that only hold on a 32-bit, big-endian machine.

## The original program runs on PC

The program has 14,133 functions and 869,153 instructions. The translator handles all but 105
instructions, and those are in Nintendo's system library and debugger, which a port replaces anyway.

`run_original` loads the program and checks some functions:

| Original function | Result |
|---|---|
| Text comparison and formatting | As expected |
| CRC-32 | Same as ours |
| Matrix product, which uses the console's special instructions | Same as ours, to 0.0000005 |
| Frame clock, with an even clock of our own | [The numbers we expected](timing.md#the-problem) |

**What this does not show:** the game has not started yet. We ran a handful of functions, not the
whole. Square roots use an exact result where the console gives an estimate, and that difference is
not measured. Interrupts and threads are not dealt with.

## What is left to replace

The game's own code calls about 300 functions of the console's libraries directly. The big ones are
graphics (102 functions), the operating system (44), then sound, saved games, the disc and
controllers.

## Proposal

**Run the translated game first, then replace it piece by piece with clean C++.**

1. Translate the whole program from the player's disc, on their PC.
2. Write our own graphics, sound, input and files in place of the console's, and get it to the menu.
3. Replace functions with readable code one at a time. The game keeps working throughout, and the
   original is there to compare results with.

| | By hand from the start | Translate, then replace |
|---|---|---|
| First playable level | Very far away | Much closer |
| Code | Clean from day one | Clean where replaced; the rest is generated and never edited |
| Knowing it behaves the same | Hard | Compare with the original, function by function |

It has a price. The translated code is the game's, so it can **never be in this repository** or, as
we understand it, in a download. Each player would have to generate and compile it from their own
disc, until it has all been replaced. That needs to be made easy.

## Try it

With `spyro06.elf` taken from your own disc, from a *x64 Native Tools* prompt, and Python 3 installed:

```bat
build\release\tools\extract\ember-extract.exe extract "path\to\your image.ciso" extracted "*.elf"
cmake -S tools/recompile -B build/recompile -G Ninja -DCMAKE_BUILD_TYPE=Release -DEMBER_ELF="path\to\spyro06.elf"
cmake --build build/recompile
build\recompile\run_original.exe "path\to\spyro06.elf"
```

Everything it generates stays in `build`, which Git ignores.
