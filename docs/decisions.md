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

FSR Generative does make up pictures. It is there because a person asked for it, it is never on by itself,
and the number of frames on the screen says how many are made up.

## 5. GPL-3.0
Improvements to the port stay open for everybody.

## 6. SDL_GPU for graphics
It comes with SDL3, which we already use, and covers Direct3D 12, Vulkan and Metal with one set of
code. We only build the Direct3D 12 shaders for now; Linux will need the Vulkan ones.

## 7. Translate the game from the player's disc, then replace it
**December 2026.** Phase 1 showed that the decompiled source is not ready to build on, and that the
original program can be translated to C by machine. So the player gives the disc image, and their PC
makes the game from it. Then we replace its functions with readable C++ one at a time, always with a
game that works. [The comparison](feasibility.md#proposal).

The price is that every player has to compile it, and that the translated part can never be shared.

## 8. Replace the console's libraries, not its chips
The game's code reaches the console through Nintendo's libraries, whose names we know. Replacing
functions like "read from the disc" is far less work than imitating the disc drive, and it is what a
port would have anyway. Graphics are the exception: the game writes some commands directly, so we read
the chip's own command stream.

## 9. Our options are a page of the game's own menu
Drawing our own window over the game would have been easier, but it would look like something else. The
game builds its menus from files that say what is on each page, so we add a page to that file while it
loads. The game draws it, moves through it and plays its sounds, and we only answer two questions: which
choice does this option have, and what happens with this other one.

The price is that the page follows the game's rules: about a dozen options fit, and each one is a list of choices.

## 10. FSR 3.1, and not FSR 4
**January 2027.** FSR 4 is better, but it only works with some AMD cards, and its licence does not go well with
the GPL. FSR 3.1 works with any brand and is under the MIT licence. AMD publishes it as a signed library, which
is the one that its drivers know, so the build downloads that one and checks that it has not changed.

The price is that we add some lines to SDL when we build it, because it has no public way to reach what AMD's
library needs. If SDL changes there, the build says so and stops.

## 11. HD textures are made on the player's PC
**January 2027.** Packs of larger textures are usually passed on already made. But these are the game's own drawings, and
passing them on would be passing on a part of the game. So we pass on what makes them, and each player has those of their
own disc. It takes some seconds, once.

At first another program ran the model. [Now ours does](#13-the-models-run-in-our-program). HDcube was chosen after comparing it with the two general models of
Real-ESRGAN with eight of the game's textures: one made them too smooth, and the other drew black lines around everything.

The price is 75 MB more to download when the game is built.

## 12. Large videos for everybody, kept as videos
**January 2027.** All that changes how the game looks is an option, except this. The videos are the same ones, and nobody
would choose to see the marks of their compression.

They are made once and kept, when the game is installed, because nobody wants to play with half of it. The model is one that learnt
from videos, and it does not tremble from one picture to the next. Windows already knows how to write and read
H.264, so there is nothing else to download.

They were made three times larger at first, from all their pixels. It took six minutes, and the person asked for much less time,
even if they lost a little. The model takes as long as the pixels that it is given, so now it gets five eighths of them in each
direction, and makes them four times larger: 1280x1280 and not 1536x1536. We compared five sizes. With this one, somebody
has to look for the difference from very near. With half of the pixels, teeth were lost.

The price is 1.4 GB of disk, and two and a half minutes that the compiler needs anyway.

## 13. The models run in our program
**January 2027.** The program that makes the textures also made the videos at first, with 37 pictures each second. A newer
version of its library could have been faster, but Windows Defender took its download for a virus. That may well be wrong, but
nobody should have to turn off their antivirus to play. DirectML is already in Windows 10 and 11, and gave 92. With some
shaders of our own it gave 122, and no picture goes through a file.

Then the same was done for the textures: from 70 seconds to 18. That program is not needed any more.

The price is some code that is hard to read: [`model_runner.cpp`](../src/model/model_runner.cpp). The order of the layers of each
model is also written in our code, so another model needs more than another file.

## 14. The installer asks for the tools, and winget brings them
**January 2027.** The game has to be compiled on each PC, because what comes from the disc cannot be passed on. That needs a
compiler and three tools more, and it was up to each person to find them. Now `play.cmd` looks for them, says what is missing,
and asks. winget is in Windows, brings each one from its maker and checks it, so we do not keep addresses nor files.
