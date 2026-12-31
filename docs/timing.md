# Timing: how the frame rate gets unlocked

Many old games advance a fixed amount per frame, so more frames mean a faster game. This one is
friendlier: it measures how long each frame took, and most of the code moves things by that amount.

What follows was read in the [decompilation](https://github.com/OpenTLoS/ANB) of the GameCube
version (November and December 2026). The clock itself has also been checked by running the
original function on PC; the rest of the game has not.

## What the original does

`System_Update_Normal`, in `System_GC.cpp`, works out `gUpdateTimeDelta` once per frame. 288 of the
599 engine and game source files use it. In short:

```text
milliseconds = elapsed ticks / ticks per millisecond     (whole numbers: the rest is lost)
gUpdateTimeDelta = 0.001 × milliseconds, at most 4 frames
```

## The problem

The lost fraction is small on a console, but not at high frame rates:

| Frame rate | Real frame | What the game counts | Game speed |
|---:|---:|---:|---:|
| 60 | 16.67 ms | 16 ms | 96% |
| 180 | 5.56 ms | 5 ms | 90% |
| 240 | 4.17 ms | 4 ms | 96% |
| over 1000 | under 1 ms | 0 ms | stopped |

These are the numbers the original function gives when `tests/test_original.cpp` runs it with perfectly
even frames, and `tests/test_timing.cpp` has them too.

## What we do

`FrameClock` keeps whole nanoseconds, so nothing noticeable is lost and the game runs at the same
speed at any frame rate. It keeps the original's four-frame limit, so a hitch slows the game down
for a moment instead of making it jump.

Every frame shown is a frame the game really simulated. Nothing is interpolated.

One open question: if the original really runs at 96% at 60 fps, ours will be about 4% faster than a
console. That needs comparing with real hardware, or an accurate emulator, in phase 3.

## Waiting

Until the frame rate is unlocked, the game waits for the console's screen, which is refreshed 59.94 times
a second, and draws a frame every two of those: 30 fps. That only works if the waits are exact. Windows'
usual way to sleep woke up to 12 ms late, and each time the game missed a refresh and the frame took
three: it ran at 21 to 23 fps in places where the PC was idle half of the time.

`precise_sleep` uses Windows' high-resolution timer and spends the last 0.7 ms looking at the clock.
`--times` says every second how long frames take, without the waits.

## What is left

A correct clock is needed but not enough. Known places that use a fixed step instead:

- `DialogBox.cpp` advances text by 1/30 s per update.
- `RopeBridge.cpp` simulates planks with a 1/30 s step.
- `Credits.cpp` and `MKRumble.cpp` have constants tied to 60 fps.

There will be more, and some will be subtle: anything that multiplies by a constant every frame, such
as friction or camera smoothing, changes with the frame rate even if it looks harmless. Phase 3
compares the same actions at several frame rates to find them.
