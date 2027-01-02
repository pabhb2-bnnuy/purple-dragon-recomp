# Timing: how the frame rate gets unlocked

Many old games advance a fixed amount per frame, so more frames mean a faster game. This one is
friendlier: it measures how long each frame took, and most of the code moves things by that amount.

The clock was first read in the [decompilation](https://github.com/OpenTLoS/ANB) of the GameCube
version, and then checked by running the original function on PC. The rest was found in the game's own
program, and by playing the same moves at several frame rates.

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

`src/game/main_loop.cpp` replaces the game's own loop: it tells the game how long the last frame took,
updates it once and draws it once. Every frame shown is a frame the game really simulated. Nothing is
interpolated. The controller is read in every frame too. The exception is FSR Generative, which only the player can
turn on: see below.

The original lost part of each millisecond even at 30 fps, where it counted 33 ms for every 33.37. So
ours is about 1.1% faster than a console. `--original` brings the old loop back, with its 30 fps.

## What assumed 30 frames a second

A correct clock is needed but not enough: about 170 instructions changed something by a fixed
amount in each frame. [`tools/recompile/frame_steps.txt`](../tools/recompile/frame_steps.txt) lists
them, with what each one is, and the translator corrects them. Some examples:

| Kind | Example | At 240 fps it would |
|---|---|---|
| A fixed step | Letters in dialogs | go 8 times faster |
| Friction, or part of the way | Camera shakes | end 8 times sooner |
| Once in each frame | Sparks | make 8 times more |
| Two short steps in a row | Spyro turning while he runs | be about 6 times slower |

`src/runtime/frame_steps.h` has the sum for each kind. Two things needed more than that and are
written again in C++, in `src/game`: trails, which keep a list of a few points, and Spyro's speed in
the air.

Grabbing a ledge was another kind: going somewhere *in one frame*. At 180 fps that needs six times the
speed, and the game also limits how much a speed can change in a second. Spyro could not stop in time, went
past the ledge and back, and started to climb with a speed of thousands of units a second instead of 300. Now
he goes as fast as in the original, and "at once" means one frame, however short it is.

What hangs from Spyro, his crest above all, moves with springs. How far a spring swings depends on how long its steps
are, so no sum can correct that: with many frames the crest went through his body. `src/game/loose_bones.cpp` moves it as
many times a second as the original, and shows a smooth curve between one step and the next. How much it bends while he
runs, turns and jumps, in degrees:

| | Mean | 95% of the time, less than | Most |
|---|---:|---:|---:|
| The original, at 30 fps | 25–32 | 56–66 | 65–117 |
| Before, at 180 fps | 51 | 114–121 | 174–176 |
| Now, at 180 fps | 18–20 | 44–45 | 55–56 |

All of these were found in three ways: looking in the translated code for functions that never ask how long
the frame was; counting how often each function is called at different frame rates; and playing the same
moves at several and comparing where Spyro ends.

If something looks too fast, too slow or too long at a high frame rate, try `--limit 30`. If that fixes
it, it is probably another one for the list.

## How close it is

The same moves in the first level, by script. After running for 1 s, jumping, gliding, turning back and
charging:

| Frames per second | 30 | 60 | 120 | 180 | 240 |
|---|---:|---:|---:|---:|---:|
| Highest point of a long jump | 2099 | 2096 | 2098 | 2098 | 2099 |
| Where he is after turning back (z) | 12302 | 12325 | 12330 | 12331 | 12332 |
| Where he ends (x) | 20469 | 20595 | 20620 | 20628 | 20631 |

Spyro is about 100 units wide. The more frames, the closer the results are to each other, and the
original's 30 is the one that differs: it did everything in larger steps. Moves that depend on a precise
moment, such as when a jump becomes a glide, can change by one of the original's frames.

Not compared yet: fights with enemies, flying as Cynder and the later levels.

## Being fast enough

180 fps leaves 5.6 ms for each frame. On our test PC (Ryzen 7 7800X3D, RX 6800 XT, 1920x1080) the
heaviest places of the first level took 12 ms, and now take 3.7:

| What changed | ms per frame |
|---|---:|
| Before | 12.3 |
| Translated code keeps the console's registers in variables | 9.4 |
| Another thread prepares the picture, as the console's graphics chip did | 6.0 |
| Smaller vertices | 5.4 |
| Another one sends it to the graphics card | 4.5 |
| Shaders made for what the game is using | 3.7 |

[Architecture](architecture.md#srcgraphics) explains how those fit together.

That was with little antialiasing and nobody to fight. With the highest one, the same PC could not hold
180 fps. These are the first version on GitHub and the one of 31 December 2026, measured one after the other:

| 1920x1080, highest antialiasing | First version | 31 December |
|---|---:|---:|
| A fight with three enemies and fire | 10 to 12 ms | 3.4 to 3.9 ms |
| Four places without enemies nearby, or with two | 4.9 to 7.4 ms | 1.4 to 2.1 ms |

What made the difference:

- **Antialiasing.** The picture was drawn 16 times as large. Now it is 4 times as large, and the graphics
  card looks at 4 places of each pixel.
- **Models that never change** stay in the graphics card, instead of being read again in every frame.
- **Better translated code.** The game's thread uses floats where the console did, and several at once.
- **Copies and clears** of the whole picture do not go twice over it.

And the day after, in frames per second:

| 1920x1080 | 31 December | 1 January |
|---|---:|---:|
| Six places of the first level, highest antialiasing, on average | 501 | 686 |
| Earth level, highest antialiasing, three places | 277, 278, 213 | 364, 391, 357 |

- **Drawing once and not twice.** What is mixed with the picture was drawn again only to write its alpha.
  Thousands of leaves of grass were like that.
- **Copies that nobody uses** are not made, and the glow is not worked out at the size of the antialiasing.
- **Looking for changes in memory**, which goes over megabytes in every frame, uses the processor's AES
  instructions.

At the start of 15 parts of all the levels, with the highest antialiasing, it runs at between 357 and 1068 fps.
The same program can give 5% more or less on another moment of the same day, so only measurements taken one
after the other can be compared.

With the highest antialiasing the graphics card sets the pace, and without it, the processor. Some ideas did
not help and are not in the code: sending each picture in parts, letting the card choose the detail of
textures, and telling it only about the textures that each shader uses.

### FSR

In frames per second, without limit, with a Radeon RX 6800 XT:

| | No antialiasing | 16x | FSR, native | FSR, quality | FSR, performance |
|---|---:|---:|---:|---:|---:|
| 3840x2160, earth level | 542 | 85 | 158 | 178 | 188 |
| 3840x2160, ice level | 641 | 181 | 164 | 186 | 197 |
| 1920x1080, two places of the first level | 877 in one | 690, 719 | 571, 562 | 619, 641 | 643, 658 |

FSR itself takes the card almost the same time in every scene, so it is worth it where the rest is heavy. It is
not a way to run faster than without antialiasing, which this game already does very fast.

FSR Generative shows as many pictures of its own as the game makes. The limit of frames, and the monitor, count
both: at 180 Hz the game runs at 90. It never goes under 30 for this, and in menus and while loading nothing is
made up. So on a PC that can already reach what the monitor shows, it makes the game
answer later and gives nothing back.

### The enhancements

Frames per second at 1920x1080, without limit, with a Radeon RX 6800 XT. The fights are in the
first level, and the others are the starts of other levels:

| | Original | Soft particles | Contact shadows | Soft shadows | See farther | Detailed light | Sun rays | Bounced light | The first eight |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| The heaviest fight, 16x | 272 to 342 | 300 | 274 | 309 | 317 | 257 | 268 | 223 | 148 |
| Another fight, 16x | 648 to 671 | | | | 659 | 441 | 576 | 420 | 241 |
| The start of `earth_03`, 16x | 384 to 394 | | | | | | 309 | 291 | 187 |
| The start of `ice_06`, 16x | 600 to 613 | | | | | | 587 | 396 | 240 |
| The volcano, in `fire_08`, 16x | 492 to 507 | | | | | | 390 | 349 | 198 |

The same fight varies some 10% from one day to another. Contact shadows take the card 0.3 to 0.7 ms in each picture,
and soft particles up to 0.3 ms. Together they cost the same as the contact shadows alone, because both need to know
how far everything is, and that is worked out once. Soft shadows take 0.3 to 0.4 ms. The smooth glow takes less than
0.1 ms: in the arena of the fire boss, 510 fps instead of 535.

Detailed light is the most expensive, some 0.8 ms, because it reads the texture of each pixel five times instead of
once. Seeing farther costs nothing in the first level, where there is always a wall near. In open levels there is
more to draw: 950 shapes more at the start of `earth_03`, and 800 at that of `ice_06`.

The rays of the sun take up to 0.6 ms, and nothing when it is behind the camera, as at the start of `ice_06`. The
light that bounces takes 0.8 to 0.9 ms everywhere.

Reflections cost where there is something that reflects, at 16x:

| | Original | Reflections |
|---|---:|---:|
| The fortress, in `elec_05` | 466 | 369 |
| The crystal cave, in `elec_03` | 693 | 482 |
| Convexity | 446 | 334 |

Film focus takes 0.4 ms, and only in cutscenes: that of `fire_08` goes from 278 to 250 fps with the other ones on.

Hot air costs only where there is lava: 503 to 381 fps in `fire_08`, 0.6 ms. Rich colours takes less than 0.1 ms. With
all twelve, at 16x: 192 fps at the start of `earth_03`, 227 at that of `ice_06` and 168 in `fire_08`.

What each of the next six adds to a picture, with all the others on, at 16x:

| | `earth_03` | `ice_06` |
|---|---:|---:|
| Sun shadows | 0.4 ms | |
| Glowing mist | 0.3 ms | |
| Living ground | 0.1 ms | 0.3 ms |
| Rounder models | 0.1 ms | |
| Global light, instead of contact shadows and bounced light | 1.1 ms | |
| Deluxe Spyro | 0.1 ms | |

With all eighteen:

| | Original, 16x | Enhanced, 16x | Enhanced, FSR Quality |
|---|---:|---:|---:|
| The start of `earth_03` | 394 | 119 to 125 | 250 |
| The start of `ice_06` | 589 | 133 | 260 |
| The volcano, in `fire_08` | 507 | 117 | 256 |

Nearly all of it is the work of the graphics card at 16x, so FSR gives back more than half.

HD textures add 0.25 ms: 123 to 119 fps in `earth_03`, and 135 to 130 in `ice_06`, with all the others on and at 16x. They are
made before, when the game is installed. The first picture of a level takes
longer: 24 ms instead of 12 in `earth_03`. It was 42 until `TextureStock` had large ones ready too.

### The slowest frames

They matter as much as the average. `--times` also prints each frame that takes much longer than usual, and
what held it up. It was never the game's own work, except when it loads a level, which still takes it about
0.1 s behind the loading screen. It was always something being asked for at the last moment, so now it is
asked for before:

| What | Held up | Now |
|---|---:|---|
| General shaders, the first time the game is played | 258 ms and 91 ms | Made while the logos are shown |
| Up to 50 textures for the first picture of a level | 16 to 29 ms | 7 to 10 ms: some are always ready |
| The first drawing with each shader, which the driver leaves for then | up to 11 ms | Done by another thread, with a drawing that is never sent |
| FSR, the first time in a PC | 1724 ms | Used once, with nothing to draw, before the logos |
| The enhancements, with the first flame | 32 ms | Used once, on a tiny picture, when they are chosen |
| SDL's memory and tables of textures | up to 9 ms | Asked for at the start |

## Waiting

By default the game waits for the monitor (VSync), so it runs at as many frames as the monitor shows.
Two details matter more than they seem to:

- The picture is sent before asking for the window's memory. The graphics card holds back everything that
  is sent together with that memory until the monitor lets go of it. Before, the start of the first level
  ran at 90 fps instead of 180 with the graphics card idle half of the time.
- With `--limit`, waits have to be exact. Windows' usual way to sleep woke up to 12 ms late.
  `precise_sleep` uses its high-resolution timer and spends the last 0.7 ms looking at the clock.

While the graphics card draws a picture, the next one is prepared, and no more than that. With more on
their way, what the player does would take longer to be seen. `--times` says every second how long frames
take, and in what.
