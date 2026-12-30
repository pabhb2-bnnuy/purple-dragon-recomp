# Devlog

What it is like to build this with an AI: what worked, what didn't and what we learned.

## 30 December 2026: groundwork

**Asked for:** a native PC port with real high frame rates, 4K textures and options in the game's
own menu, that others can maintain. First the plan, then the foundations.

**What worked**
- Looking before building. Reading the disc and searching for earlier work took a few minutes and
  changed the whole plan: there was already an Xbox port and a GameCube decompilation.
- Checking a dream against evidence. The decompiled source showed that the engine already measures
  real time, so an unlocked frame rate is realistic. It also showed the rounding that would have
  made the game run 10% slow at 180 fps.
- Working out the RKV format by testing guesses. One unknown field turned out to be a CRC-32, and
  that gave us a way to check every file on the disc.

**What didn't**
- The AI first recommended the PS2 version, mostly because that was the disc image at hand. The
  question "so which one is best?" made it compare them properly and change its mind.
- The first timing run lost up to 0.17 s of game time in 3 s. The measurement was extended to show the
  longest frame, and it did not happen again. The likely cause is a hitch the first time the program
  ran, but that was not proved.

**Learned:** ask which option is *best*, not only which one works with what you have. And ask for
numbers: the odd timing only showed up because the program printed them.

**Next:** phase 1, showing a character from the disc on screen.
