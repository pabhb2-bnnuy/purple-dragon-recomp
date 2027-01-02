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

## 30 December 2026: can it be done?

**Asked for:** proof that the project is possible: the base of the engine on PC, and a textured model
in a window. Then stop and look at the results.

**What worked**
- Checking a format against the whole disc instead of one file. "All 1,214 models decode" says much
  more than "Spyro looks right".
- Looking at the pictures. The files decoded without an error, but Spyro had no snout: the AI had
  decided to skip the parts used for talking, thinking they were duplicates.
- Counting before choosing. The game uses only 153 kinds of processor instruction, which made
  translating all of it by machine worth a try. The translator took one session.

**What didn't**
- The first plan, porting the decompiled source by hand, does not hold up: only one of the game's own
  files is verified there.
- A check failed on the matrix function and the translator looked guilty. It was the test, which gave
  the function a kind of matrix it does not support.

**Learned:** when a check fails, find out which side is wrong before changing either.

**Next:** the person decides [how to bring over the rest](feasibility.md#proposal).

## 31 December 2026: the game starts

**Asked for:** "you give it the ISO and the program makes it native". The person accepted the plan of
translating the original first.

**What worked**
- Replacing the console's libraries by name. The game reached its main loop after about 300 functions
  were dealt with, most of them in one line.
- A way to play by script: `--press`, `--shots` and `--speed` let the AI go into the level, take
  pictures and look at them, without a person at the keyboard each time.
- Measuring before making it faster. A small profiler showed where the time went, and the level went
  from about 18 fps to a steady 30.

**What didn't**
- The first level showed the sky and Spyro over a black floor. Four guesses were wrong: which side of
  the triangles was hidden, depth, fog and the camera. What solved it was drawing only the first part
  of the frame and seeing that everything after a clear was lost.
- The program then crashed because of a limit inside SDL that it does not check. Reading SDL's source
  was faster than trying things.
- A new test found that the very first graphics setting was ignored. It had been there all along.

**Learned:** when several guesses fail, stop guessing and cut the problem in half.

**Checked by the person:** Spyro sinks into the plants at the side of the path. The AI could not tell
whether that was a bug in the port. It is not: they are decoration, with no collision.

**Not checked:** nobody has compared the picture side by side with a real console.

**Next:** sound, saved games and the first level from start to end.

## 31 December 2026: sound, videos and saved games

**Asked for:** go on with the plan, and fix the title screen: "normally there is a background, and now
it is black".

**What worked**
- Following the clue to the end. The background is a video. Videos wait for the sound chip, and there
  was none, so a black picture was fixed by writing the sound.
- Comparing with the original instead of trusting our own version. The new video decoder differed by up
  to 19 levels in the middle columns of some blocks. The mistake was the console's: one wrong sign. When
  ours repeats it, 99.998% of the values are the same and the rest differ by 1.
- Letting the AI play by orders. It sees the name and place of each object, which says more than a
  picture and costs less.

**What didn't**
- Steering Spyro by himself around rocks and roots was slow and clumsy. Taking him to each checkpoint with
  the game's own function was a better use of the time, but it is not the same as playing.
- One of the AI's editing scripts cut a test in the wrong place. It was restored from a copy.

**Checked by script:** new game, save, restart, load and automatic saving; the camera lesson; music, voices
and effects in the level; 12 checkpoints, from the first caves to the temple, with their scenes and
enemies.

**Not checked:** a person has not listened to it or played the level through. Nobody has compared the
sound with a real console.

**Next:** a person plays the first level. Then the unlocked frame rate.

## 31 December 2026: a person plays

**Asked for:** "this is going perfectly, performance is a bit poor and there is some effect of reflections
and bloom that overlaps, and I would like to use my controller instead of the keyboard".

**What worked**
- A person playing found at once three things that the AI had not seen in all its runs by script.
- Performance was two problems. The frames were expensive (18 to 20 ms), and the waits between them were
  worse: Windows woke the game up to 12 ms late. In the same place, at 1920x1080, it went from 21 to 23
  fps to a steady 30, with 12 to 14 ms of work in each frame.
- The glow keeps two copies of the screen one after the other in memory, and reads them as one picture.
  We only had the first, and stretched it, so bright things had a ghost lower on the screen. Now
  consecutive copies are joined.
- The controller is an Xbox one by Bluetooth. Windows sees it, but says that it is not connected through
  the interface that games normally use, and SDL waits for that one. When that happens we read it another
  way.

**What didn't**
- An earlier entry says "a steady 30". Measured again now, second by second, it was not. One good
  measurement is not enough to call something done.
- It tried to play the level by itself before that, and wrote a path finder to do so. It walks, but its
  jumps have never been tested. The person was right: it was faster if they played.

**Not checked:** that every button of the controller is where it should be, which needs a person. Whether
Sparx should look so white: it is not the glow, because he looks the same without it.

**Next:** the unlocked frame rate.

## 31 December 2026: any frame rate

**Asked for:** "unlimited FPS: a new clock, and make each frame cheaper".

**What worked**
- The game's clock was the easy part. The hard one was the 170 places that changed something by a
  fixed amount in each frame. They are now in a list, one line each with what it is, and the translator
  corrects them. A list can be read, checked and extended; patches spread around cannot.
- Measuring before each change, and comparing pictures after it. From 12.3 ms per frame to 3.7, in five
  steps, and `--original` still draws exactly the same pictures as before all of them.
- Playing the same moves at 30, 60, 120, 180 and 240 fps and putting the results side by side. Reading the
  code had missed that Spyro turned six times slower at 240, because two harmless-looking steps came one
  after the other.

**What didn't**
- The first correction for turning in the air was wrong, and so was the second: it made double jumps lower.
  The same function does two jobs, one in every frame and one once. A rule for the list was not enough,
  and it had to be written in C++.
- Tests that go as fast as they can hid a problem. They said 3.7 ms per frame, but a real run with VSync
  gave 90 fps instead of 180 at the start of the level: the picture was sent too late.
- Two ways to crash the graphics card. AMD's driver does not accept shaders that choose an input by a
  computed number. And SDL writes past the end of its memory when textures are used in groups of different
  sizes. The second one appeared when five copies of the game ran at once, and Windows restarted the driver.

**Learned:** measure what the player will see, not only what is easy to measure.

**Checked by script:** running, turning, jumping, gliding and the camera at five frame rates; a real run at
1920x1080 with VSync in the first level, at a steady 180 fps.

**Not checked:** how it feels, which needs a person. Fights with enemies, flying as Cynder and the later levels
at high frame rates. Other graphics cards.

**Next:** the options, in the game's own menu.

## 31 December 2026: options in the game's menu

**Asked for:** the options, inside the game's own menu.

**What worked**
- Reading how the game builds its menus before writing anything. They are text files in a compact form, so
  the page is made of the game's own buttons, and it worked the first time it was opened.
- Looking for the numbers of a wide television in the game's code. It has them in 13 places. Changing those
  numbers, instead of the functions that use them, was enough for the menus, fades and pauses of any shape.
- Making the picture smaller again after drawing it larger is the simplest antialiasing there is, and it
  works with everything. On our test PC, at 1920x1080 and with 9 times the pixels, the start of the first
  level runs at 220 fps.

**What didn't**
- The frame limit was broken for a while, and the tests did not see it: setting the same limit again in
  every frame started its schedule again, so every frame waited too long. A counter that said 28 when it
  should say 30 gave it away. Now there is a test for it.
- The first mouse camera looked down when the mouse went up, because it copied the stick, which moves the
  camera and not the view.

**Checked by script, with pictures:** every option from the menu itself; 4:3, 16:10, 16:9 and 21:9 in the
main menu, videos, pause and first level; the page in English, Spanish, French and German; borderless and
full screen, with the monitor's resolution coming back afterwards; a steady 180 fps with VSync and 144
with a limit; that `--original` still draws exactly the same pictures.

**Not checked:** how the mouse feels, which needs a person. The later levels in wide pictures or with a
larger field of view. The page is translated, but the USA version of the game always starts in English.

**Next:** texture packs up to 4K.

## 31 December 2026: skipping cutscenes

**Asked for:** a button to skip them, on the controller and on the keyboard.

**What worked:** looking first at what the game has. It can already skip the cutscenes of the levels, with L
and after three seconds, but nothing on the screen says so. Our button uses that same way, without the
wait. The prologue and the logos could not be skipped, so for those we send the event that they send when
they end.

**What didn't:** the person tried it and it did nothing. The game notes the first button pressed in a video,
even where that does nothing, and we took that note for "it is already going away". So after pressing any
other button, which is what anybody does before looking for the right one, the prologue and the logos could
not be skipped. The scripts only ever pressed the right button.

**Checked by script:** the logos, the prologue, and five cutscenes and one video of the first level, some as
soon as they start and some one after another. Two of them were also left to end by themselves, and the hero
was in the same place afterwards. `Esc` was pressed in the real window. Now also after pressing other
buttons, and after a pause.

**Not checked:** the button of a real controller, and the cutscenes of the later levels.

## 31 December 2026: a name

**Asked for:** "call it Purple Dragon Recomp, because this is a recomp, isn't it?" It is: the game's own code
is translated to C and compiled for PC. Until now the project had a provisional name, Emberwing, which is
still in the older commits.

## 31 December 2026: much faster

**Asked for:** to go on with making the game faster, "the most important thing of all", with as much effort
as it takes.

**What worked**
- Measuring where people play, not where it is easy. A fight with fire went down to 80 fps, while the place
  that we always measured looked fine. It now stays over 250.
- Writing down what holds up each slow frame. We thought that the graphics driver was making shaders in the
  middle of the game. It was memory, asked for in hundreds of small pieces.
- Checking the new translator against the old one while the game played, function by function.
- Making the tests repeat exactly. Two runs of the same program never gave the same pictures inside a
  level, so every comparison ended in "probably luck". The cause was silly: asking for the time, only to
  print it, moved the game's clock. With that fixed, the version on GitHub and the new one were compared
  for 84 seconds, and then running, gliding and fighting at 180 fps. The 16 pictures are the same, byte by
  byte, and so are the places of the hero and the enemies. That was without antialiasing, which is done in
  another way now and cannot be exactly the same.

**What didn't**
- The AI believed a single measurement. Another way to read textures looked 5% faster in one run, and it was
  already in a commit when two runs one after the other showed no difference. It was taken out.
- Sending each picture to the graphics card in parts sounded sure to help, and made it slower.
- A power cut in the middle of the work filled more than 40 files with zeros, and one was source code. Small commits
  made that a matter of minutes.

**Not checked:** how it feels, which needs a person. Other graphics cards. The later levels.

**Next:** how fast the camera turns, to taste.

## 1 January 2027: faster still, and smoother

**Asked for:** "it goes too well now, could we optimize it even more? I want it to be a VERY polished port",
and more fps everywhere.

**What worked**
- Measuring the graphics card alone, leaving out one thing at a time, in the same moments of the same
  fights. The heaviest thing in many places was not on the screen: a copy of the picture for an effect that is
  nearly always behind the camera.
- Going to the other levels. An order for the test scripts starts from any part of any level, as the game does
  with a saved game. The earth level was the slowest by far, because of its grass, and nobody would have
  known from the first level. It runs up to two thirds faster now.
- Measuring each step before changing it. Textures seemed slow to read, and there was a plan to read them
  with several threads. Reading them took nearly nothing: it was making them, in the driver.
- Playing "for the first time". The driver remembers shaders between runs, so our measurements never showed
  what a new player would see: a stop of a quarter of a second. Changing the shaders a little made the driver
  forget.

**What didn't**
- Seven parts of levels stayed on "Loading" forever. It looked like a serious mistake, and it was in the test
  order: it imitated the game's hidden menu of levels, which does not play the scenes that those parts start with.
- We thought that preparing a picture and drawing it did not overlap. They did already.
- Telling the card only about the textures that each shader uses needed a change in SDL, and made no
  difference. It was taken out.

**Checked by script:** without antialiasing, 20 pictures of the first level and 45 of the others are the same as
before, byte by byte. With the highest one, the glow changes by 6 of 255 at most. All 44 parts of the levels
were looked at, one picture of each.

**Not checked:** how it feels, which needs a person. Other graphics cards. The heaviest fights of the later
levels.

**Next:** how fast the camera turns, to taste.

## 1 January 2027: how fast the camera turns

**Asked for:** an option to change how sensitive the camera is, to taste.

**What worked**
- PC Options has a new line for the stick and the arrow keys, from 40% to 300%. The one for the mouse goes in
  steps of 10 or 20 instead of slow, normal and fast. The file of settings takes any number between them.
- The game never turns the camera sideways faster than half a turn in a second, and the stick is already close to
  that. Asking it for more would have done nothing, so what is missing is added after.

**Checked by script:** half the speed turns half as far and three times the speed, three times as far, at 30 and at
180 fps. At 100% the camera ends where it did before, to the last bit.

**Not checked:** how it feels, with a real controller and a real mouse.

**Next:** texture packs, up to 4K.

## 1 January 2027: ledges

**Asked for:** Spyro did not stay still when he grabbed a ledge, and sometimes climbed it at a crazy speed.
Found by a person playing, at 180 fps.

**What worked**
- Reading what the game does in that moment before trying anything. It puts him in his place in one frame,
  which is a good idea at 30 fps and not at 180.
- Measuring it. In six ledges of the first level, he climbed with a speed of 300 at 30 fps, and of up to 19,655 at 180.

**What didn't**
- Our comparisons of frame rates had running, jumping and gliding, but no ledges. They said that all was well.
- Finding a ledge by script took longer than the correction. Many of the first ones were invisible walls.

**Checked by script:** the same six ledges at 60, 180 and 240 fps now end as at 30: he holds on for 1.9 s and climbs
with a speed of 300, also when the player jumps as soon as he grabs it. 45 pictures of other levels did not change.

**Not checked:** ledges that move, such as platforms.

## 1 January 2027: FSR

**Asked for:** to choose between antialiasing as it was, FSR, and FSR with generated frames, in a version that
works with any graphics card.

**What worked**
- Reading the licences before the code. FSR 4 was left out for that and because it needs certain cards.
- Nobody had to change the game. It never says how things move, but it sends the matrices of every model in every
  picture, and comparing them is enough to know how the camera and each character have moved.
- Looking at the made-up pictures alone. The library can show only those, and the numbers on the screen and the
  characters were clean in them.

**What didn't**
- Following a thousand bunches of grass took 10 ms, because each one was compared with all the others. They come in
  the same order in each picture, and looking there first takes 0.1 ms.
- For some frames the camera seemed not to move. It was the sky, which turns with it and never gets nearer, and
  it got as many votes as the ground. Now the votes have to be much more alike, and the grass votes too.
- AMD's library could not take the window, and the message said nothing. SDL was asking for it a second time.
- It stopped the game for 1.7 s when the first scene appeared. We only saw it by giving the program a new name, because
  the driver remembers each program that it has seen.
- A level stayed on "Loading" with generated frames. The game loads a little in each frame, and at 15 of its own it
  takes minutes. Now it never goes under 30.

**Checked by script:** with FSR off, 45 pictures of other levels are the same as before, byte by byte. That is only so
while the PC does nothing else: with the processor busy, two runs of the old version were not the same either.
Six levels in movement with FSR, changing every option while it runs, 60 sizes of the window one after another,
minimizing it, and starting without AMD's library.

**Not checked:** NVIDIA and Intel cards. How it feels to play with the made-up pictures. Changing the size of the
window with the mouse goes at about 13 fps while it lasts, with generated frames.

## 1 January 2027: footprints

**Asked for:** Spyro's footprints were drawn over the fire.

**What worked**
- Looking at the original first. It did the same: it leaves fire, smoke and footprints for the end of each picture,
  in no special order, and most of the fire came before. Now the footprints come first. `--original` keeps it as it was.

**What didn't**
- Explanations that sounded good. One was that more frames left more footprints in the same place, and another
  that the game sorted them by a wrong distance. The second one was even written in C++ before seeing that nothing
  changed. Printing who draws what, and when, took one run and gave the answer.

**Checked by script:** pictures of fire over footprints in two levels, and in one of them with FSR. Of 45 pictures of
other levels only two changed, and only in the footprints: the dust had been cutting one in half.

**Later the same day:** it still happened when Spyro walked towards the screen with fire. What covered it then were the
bits of earth and snow that his steps raise, which are in the same list. We had looked for footprints, because that was
the word we had been given, and our pictures were of Spyro standing still. Now they come right after the footprints.

## 1 January 2027: better graphics, for who wants them

**Asked for:** a page of graphics enhancements in the options. The original look stays the default and must not change
at all. Everything else has to respect the style of 2006, work with any antialiasing, FSR and picture shape, and stay
over 180 fps. In three parts, stopping after each one. This is the first: soft particles and contact shadows.

**What worked**
- Comparing both looks in the same instant. Scripts play the same way each time, so two games with different
  settings give two pictures that can be compared pixel by pixel. A grey map of where the second is darker showed what
  the eye did not.
- Two notes for the renderer, written in settings that the graphics chip never had: "the level is complete" and
  "these are particles". The renderer does not have to guess.

**What didn't**
- The first contact shadows drew thin dark lines on flat ground, where its large triangles meet. What
  is only a little higher than the surface no longer counts.
- Spyro had none at first. The game draws the characters after its own shadows, and we had put our mark before.
- Ice crystals that shine turned grey. What is very bright gets no shadow now.
- With 16x, flames had steps around Spyro's neck, and so did the shadows of the grass: the distances have one number for each pixel of the window, and
  that picture has four. Nobody had asked about it. It showed when making a picture larger to present the work.
- The first flame stopped the game for 32 ms. We saw it only by giving the program a new name, as with FSR.

**A scare:** two of 45 pictures with the original look were not the same as before. It would have been easy to say that
pictures vary, since one of them had done it in the past. They did not: each version gave its own, every time. It was
the first run of a new program, while the driver was still preparing its shaders. From the second run they are equal.

**Checked by script:** with the original look, 45 pictures in 15 parts of the levels are the same as before, byte by
byte. Menus and logos are the same in both looks. The same 45 pictures with the enhancements, every kind of
antialiasing, both kinds of FSR, 4:3, 21:9 and 32:9, and changing it from the pause. The slowest place measured runs at
272 fps. [All the numbers](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. The six languages were written, but seen on screen only in English. One
frame of 362 ms in one measurement, which did not happen again in four more, and we do not know why.

## 1 January 2027: shadows with soft edges, and a smoother glow

**Asked for:** the second part of the enhancements, with the same rules.

**What worked**
- Reading how the game does it before adding anything. It already has real shadows, with the shape of each
  character: it counts in the alpha of the picture how many shadows cover each pixel, and then darkens it all at once.
  Only that last step had to be ours, so the shadows are as dark and fall in the same places as always.
- Spreading the shadow over the ground instead of over the screen. Far away it is spread less, and it does not
  climb onto what is in front.
- Removing things to look at them. With the glow taken out of one picture and not of the other, the difference is the
  glow alone. Made eight times brighter, it had stripes and steps.

**What didn't**
- The first shadows were too soft: Spyro's tail had none left. They are less than half as soft now.
- The first comparison showed differences all over the picture. The test was wrong: the settings of an older test
  had turned on the contact shadows too.

**To be honest about the glow:** it is a small change. It was less bad than we thought, and making it stronger or wider
would not have been the same game. The stripes are gone, and most people will not notice.

**Checked by script:** with the original look, 45 pictures in 15 parts of the levels are the same as before, byte by
byte. One was different the first time that the new program ran, as the last time. The same 45 places enhanced, every kind
of antialiasing, both kinds of FSR, 4:3 and 32:9, and changing it from the pause. The slowest place measured runs at
265 fps. [All the numbers](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. The new texts, on screen in other languages than English. The heaviest
fights of the later levels. And there was again one long frame, of 240 ms, waiting for the card. It did not
come back in two more measurements nor in two long ones, and we still do not know why.

## 1 January 2027: seeing farther, and light with relief

**Asked for:** the last part of the enhancements. First, only whether it could be done. We advised against the light for
each pixel, as it was hardly visible. The answer was to do both, and to make them something to be impressed by, even if
they leave 2006 a little, as long as they are made from what the game already has.

**What worked**
- Asking what the textures already know. Whoever painted them drew cracks, scales and ripples with their light and
  shadow. Taking what is dark as deep gives relief to all of it, with no new textures.
- Using the game's own lights. For each thing it finds the fire, crystals and Sparx that are near, and then mostly
  ignores them. Now Sparx lights up the dark walls that he flies by.
- Looking for everything that reads a number before changing it. The distance at which things are drawn also decides
  which enemies wake up. It only changes while the game looks for what to draw, so they wake up where they always did.

**What didn't**
- The first version put a blue haze on the ground. One of the three lights of each level comes from below.
- The sky had relief too, and looked like plaster.
- Pale sand shone so much that Spyro's shadow was lost in it. Now only the relief shines, and what is already pale
  gets less.
- A light around the edge of the characters, which never reached them. We took it out.
- One of our tests wrote the setting of FSR wrong, so it tested something else. We saw it and did it again.

**Checked by script:** with the original look, 45 pictures in 15 parts of the levels are the same as before, byte by
byte. In one round of three, one picture was different. It was not in the next one, and we do not know why.
Enhanced, 15 parts of levels, without antialiasing and with it, both kinds of FSR, 4:3 and 32:9, and changing it
from the pause. The page on screen in Spanish, German and French. The slowest place measured runs at 204 fps.
[All the numbers](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. Dutch and Italian on screen. The heaviest fights of the later levels.
Leaves and grass do not have relief: they are lit in another way.

## 1 January 2027: rays of the sun

**Asked for:** one more enhancement, chosen after playing with the others. We said that it would be wise to make the
light with relief cheaper first. The answer was to cut nothing: who needs more frames has FSR.

**What worked**
- Looking for the sun in the game before making one up. The game has all it takes to draw a sun with its glare, and it
  waits for a point called `r_sun` in the model of the sky. No sky of the disc has it, so nobody has ever seen it.
- Unrolling each sky into a flat picture. Most have a sun painted, so the rays come out of it. In the fire levels
  there is none, and the light comes out of the mouth of the volcano.
- Taking the colour of the light from the sky itself, and letting the rays have a little more or less light, as
  the air is never the same everywhere.

**What didn't**
- The first version did nothing at all. The list of effects ended at the glow, and the new one was after it. We had looked
  at the pictures and thought that the rays were only weak.
- The second one had them behind us: they were only there with the volcano at our back.
- They were as blue as the sky, and then so strong that the way out of a tunnel was lost in white in a flying level. Now
  there is a limit, so that what is behind the light can always be seen.
- With only the rays chosen, there were none. Measuring each enhancement alone showed it: they cost exactly nothing.

**A small mystery, solved in part:** one picture with the original look, always the same one, was sometimes different from
the version we compare with. So we compared that version with itself, and it gives two or three pictures there too, one of
them equal to our "wrong" one, byte by byte. It is not from the enhancements. What makes it vary, we do not know.

**Checked by script:** with the original look, 45 pictures in 15 parts of the levels are the same as before, byte by
byte. In two rounds before the last one that picture was different, and once another one, which was equal in 18 more
tries. Enhanced, 15 parts of levels, without antialiasing and with it, both kinds of FSR, 4:3 and 32:9, and changing
it from the pause. The page on screen in the six languages. The slowest place measured runs at 188 fps, or 315 with FSR.
[All the numbers](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. A whole level played with the rays. The heaviest fights of the later levels.

## 1 January 2027: light that bounces

**Asked for:** four more enhancements, chosen from a list and done one at a time: light that bounces, reflections,
cutscenes like those of a film, and hot air with richer colours.

**What worked**
- Asking the game when the level is whole. Lava is rather dark when it is drawn: the game adds its glow later, with the
  particles. Our light needs to come after that, and before what goes over the picture. There is a function of the
  game for each of those parts, so now it marks where one ends.
- Counting as a light what has a strong colour, more than what is bright. White snow lights nothing, and a red door does.

**What didn't**
- It stopped the graphics card. SDL can make smaller copies of a texture by itself, but here it ended with an
  invalid command. We make the only one that we need ourselves.
- In the first three versions, the pictures without and with the light were the same, and we only made it stronger. The
  option was on in both: in Custom, what the settings file does not mention is on.
- Crystals lit each other and the floor got nothing. Now what shines by itself takes no light.
- Far cliffs, all of them pale, lit each other until they were white.

**Checked by script:** with the original look, 44 of 45 pictures are the same as before, byte by byte. The other one is
in `earth_06`, and it had already varied once. Enhanced, several levels, without antialiasing and with it, FSR, 4:3 and
32:9. It takes the card 0.8 to 0.9 ms in each picture. [All the numbers](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. A whole level played with it. The sky gives no light, and neither does what is
outside the picture, so a light can fade as it goes out of it.

## 1 January 2027: reflections

**What worked**
- Knowing what to polish. The game does not say it, but its materials have names and textures, so we looked at all of them
  and made a list: ice, pools, crystals, and the floors of the fortress of the electric levels.
- Drawing those surfaces again, apart, to know which way they face. What is worked out from the distances alone shows each
  triangle, and a pool has to have waves.

**What didn't**
- It crashed, but only sometimes, in Convexity, inside the driver of the graphics card. A version that says where it falls
  took us to SDL: it has a table of 2048 places for each picture, and it noticed that it was full only if it ended
  exactly there. Everything that we draw took 8 places, and the new step took one. Now it takes 8 too, and we fix
  SDL's check when it is built.
- For four versions nothing could be seen, and we made it stronger each time, again. The amount of reflection was in the
  alpha of a texture, and those textures were written without alpha.
- Old plates of metal in the fire levels were on the list, and the walls of a cave became a fairground mirror.
- Tiles that fade into the sand reflected over the sand too.

**Checked by script:** with the original look, 44 of 45 pictures are the same, byte by byte. The other one is a storm in
`elec_05`, and there the old version is not always equal to itself either. Enhanced, several levels, with each kind of
antialiasing, FSR, 4:3 and 32:9. [All the numbers](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. The swamp and the water of the later levels, which are on the list by
their textures. Each room of each level.

## 1 January 2027: cutscenes as in a film

**What worked**
- The cutscenes of the disc never blur anything, though the game has an event for it. But their camera says where it
  is and what it looks at, and the list of characters says where each one is. That is all a lens needs.
- Blurring before the energy, the texts and the subtitles are drawn. None of them had to be left out by hand.

**What didn't**
- Trusting what the camera looks at. Sometimes it is a place far behind, and the one who speaks was blurred. Now the
  nearest character is in focus, with any other that is near.
- Measuring each character from its front to its back at once: a very near one put the limit of who is near too close,
  and the one beside it was left out. Now the middle of each one counts.
- Waiting for the game to say that a cutscene is over. It does not if the player leaves the level in the middle of it,
  and the next level was blurred while playing. It was seen by chance, in the pictures for something else.

**Checked by script:** while playing, also just after skipping a cutscene, the pictures with and without it are the same.
With the original look, 44 of 45 pictures are the same, byte by byte. The other one is the third of `earth_06`. It has come
out in two ways since before this change, one in every few times. Repeated 9 times, the new version always gave the same as
the old one. We have not found what makes it change, and have not seen the oldest version do it. Enhanced, two cutscenes, and
one of them with each kind of antialiasing, FSR, 4:3 and 32:9. [What it costs](timing.md#the-enhancements).

**Not checked:** most of the cutscenes, so in some the focus may be on the wrong one. NVIDIA and Intel cards. 4K.

## 1 January 2027: hot air and colours

**What worked**
- Using the list of materials that reflect to say also which ones are lava, and drawing them again the same way.
- Looking for lava down the picture from each pixel. That alone gives columns of hot air that end at some height, and
  leaves still whoever stands before them.

**What didn't**
- Guessing which materials are lava by their names. The one that is called lava is a tower, and the rivers are
  `RFire_0005`. A version that paints each material with its number told us.
- Making all the colours more vivid by the same amount. The grey floors of dark places turned maroon.

**Checked by script:** both of them in nine parts of levels, and all the enhancements with each kind of antialiasing, FSR,
4:3 and 32:9, and with FSR Generative. The page of options, with its 13 rows, still fits in the six languages, and changing from
Original to Enhanced in the pause menu works at once. With the original look, 44 of 45 pictures are the same, byte by
byte. The other one is the storm in `elec_05`, which already changed from one time to another.
[What they cost](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. Lava in the places of each level that we have not been to, so some may be
missing from the list.

## 1 January 2027: six larger enhancements

**Asked for:** to look for what modern games do, and then to do all of what we proposed except HDR: shadows of the sun,
light in the air, a world that reacts, rounder characters, light that goes everywhere, and a better Spyro. Nothing held
back for the frames per second, because there is FSR.

**What worked**
- Asking what the game already knows before making anything up. It has the place of the sun, a list of its lights, a
  function for each step on the ground, and the wind.
- Reading Spyro's only texture as a map of what he is made of: violet is skin, yellow is gold, and red is wing. Nobody
  had to paint anything.
- Looking at him from near. Scales drawn as boxes looked like bricks, which could not be seen from the usual distance.

**What didn't**
- Calling the game from inside one of its own functions. The answer goes where its first argument was, so the level
  was drawn with the wrong one. Now it is kept and put back.
- Rounding the models that stay in the graphics card. It worked, and Spyro was the same as before: the game moves
  the skin of its characters itself and sends them again in each picture. The curves had to be worked out for those.
- Bending each plant of the lawn. The game draws it in large pieces with many plants each, so now each vertex bends.
  At first it bent to the wrong side: the game's camera looks ahead and the chip looks back.
- Taking the height of the water for its depth.
- Keeping the old light that bounces on top of the new one. It went into the holes that had just been made dark,
  and the volcano was flat again. Now it does not go into what is covered.
- Orange rocks counted as fire, and had no shadows, only because they have a lot of red.
- The tracks in the snow also darkened the legs of who made them.
- One page with 18 options. In all the languages but English, the last names were missing: the game keeps the texts of
  its menus in 2 KB. We saw it only because we looked at the page in all six.

**Checked by script:** with the original look, 44 of 45 pictures are the same, byte by byte, and the other one,
in `earth_06`, already came out in two ways. Another one differed once in 4 pixels, by almost nothing: it depends on the
moment when each shader is ready, and with all of them ready it is the same. Enhanced, the six new ones one by one in
several levels, and all together with each kind of antialiasing, FSR, 4:3 and 32:9. Both pages of options in the six
languages. Changing from Enhanced to Original and back in the pause menu works at once.
[What they cost](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. Whole levels, the heaviest fights of the later ones, and most of the
cutscenes. After an update, the first time in each level the relief and Spyro's scales take some seconds to appear,
until their shaders are made. After that they are kept.

## 1 January 2027: less of a snake, and a trail

**Asked for:** Spyro without scales all over him, mushrooms that do not bend like grass, and a violet trail from his wings
when he glides.

**What worked**
- Looking for a place for the trail in Spyro's model. There was one at the tip of each wing, with the name `WTStart`:
  "wing trail". The people who made the game had thought of it, and only used it for his attacks.

**What didn't**
- Scales that cover everything. They were well made and looked wrong: he is a cartoon, and he became a reptile.
- Believing the name of a function. What the game draws as "grass" is all that covers the ground: also mushrooms, moss,
  crystals, rocks and icicles. All of them bent. Now only grass, wheat and ferns do.
- Violet light before a pale sky, which is white.

**Checked by script:** the mushrooms of `swamp_05` are as in the original, and grass still bends in `earth_03`. Gliding in
two levels. With the original look nothing changes.

**Not checked:** the trail in flights as a whole, and the later levels.

## 1 January 2027: HD textures, for everything

**Asked for:** to look at how to make the textures larger. And after seeing a test, that all of them should be like that:
also the energy, the menus and the letters.

**What worked**
- Trying it before building anything. Three models with eight textures, side by side, took a few minutes, and showed that the
  one that had learnt from GameCube games was the best.
- Asking by the content of each texture and not by its name. The letters, the menus and the world go through the same place, so
  "everything" was no more work than a part.
- Making them while the game goes on. Nobody has to wait or run anything first.

**What didn't**
- In the test, the medallion of the energy had a thin line across it. It is a quarter of a circle drawn four times, and we had
  told the model that it went on at the other side. Now that is decided by looking at the edges.
- The model changed the colours of the snow a little. Now they are corrected afterwards.
- With textures four times larger, the relief of Detailed Light was four times finer, and nearly gone.
- The model's program only looks for models in folders that are called "models", and says nothing if they are not.
- We opened its pictures before it had finished writing them.
- A black ball in the jungle seemed to be a broken texture. It was the smoke of a cannon, and the original has it too.

**Checked by script:** with the original look, 42 of 45 pictures are the same, byte by byte. The old version also makes two of the
other three in both ways, and the last one differs in 4 pixels, by almost nothing. HD textures in twelve places, in the
pause menu and in the options in six languages, with each kind of antialiasing, FSR, 4:3 and 32:9. Turning them off and on from the
pause menu works at once. Closing the game while it makes them, and going on the next time. [What they cost](timing.md#the-enhancements).

**Not checked:** NVIDIA and Intel cards. 4K. Cards with little memory. Each of the 583 textures, one by one. The videos are not
textures, and stay as they were.

## 2 January 2027: the buttons of your controller

**Asked for:** that the icons of the buttons are those of the controller in use: Xbox, Nintendo Switch or PlayStation.

**What worked**
- Looking at how the game writes them first. All of them, in tutorials, menus and questions, are letters of a single font.
  Changing one picture and a table of widths changes them everywhere, in the six languages.
- Drawing them with code, from shapes that know how far each point is from their edge. The light, the outlines and the smooth
  edges come from that same number, and there is no picture of anybody else's in the project.

**What didn't**
- The arrows were small crosses with one arm lit. In the menus there are two together, and nobody could have told them apart.
  Now they are keys, as in the original.
- In a test, the icons seemed to change one step late. Drawing them takes a tenth of a second, and the test ran a hundred
  times faster than the game does. At its real speed they change at once.

**Checked by script:** virtual controllers of PlayStation 4 and 5, Switch Pro, Xbox and GameCube, connected, used in turns and
disconnected. The title, a tutorial, the pause and the options with each kind, with and without HD textures, and the options in
six languages. With GameCube's buttons, a tutorial and the pause are the same as before, byte by byte.

**Not checked:** real controllers of PlayStation and Switch. Each of the tutorials, one by one. With the keyboard alone, the
game still shows GameCube's buttons.

## 2 January 2027: HD videos, for everybody

**Asked for:** videos of more quality in all the game. And, when there was already an option for it in the menu, that it was
not an option: they should just look well.

**What worked**
- Comparing models with pictures of nine scenes before writing anything. The one for videos was in the program that we already
  download for the textures. It takes away the squares that the compression left, and it was also the fastest.
- Measuring before choosing how to keep them. Windows' own H.264 writes 378 pictures of 1536x1536 each second and reads 305, so
  there was no need for anything else.
- Letting the game do its work as always: it decodes its own video and decides when each picture is shown. We only put the
  large one in its place, so the sound is in time without doing anything.

**What didn't**
- At first the graphics card waited while the pictures were prepared. Now the next ones are prepared meanwhile, and all take
  half an hour instead of forty minutes.
- The title of the window said "HD 11%", and the first person who saw it had to ask what that was. Now it says what it is making.
- A damaged file would have stayed there forever. Now it goes away, and is made again the next time.

**Checked by script:** each large picture, made small again, against the one on the disc, to know that it is in its place and
that nothing trembles more than before. The logos, the title, the menu when its video starts again, and the prologue, also with
FSR, 4:3 and 32:9. Without large videos, the pictures are the same as before, byte by byte. Damaged and missing files, and
closing the game in the middle. Playing them costs nothing that can be measured, except for 0.07 s when each one starts, in black.
While they are made, a heavy level with all the enhancements goes from 205 frames each second to 142 at its worst, without
stutters.

**Not checked:** graphics cards of NVIDIA and Intel, and editions of Windows without videos.

## 2 January 2027: everything when the game is installed

**Asked for:** making the HD videos much faster, and all of it, with the textures, in the same moment that the game is
installed. Nothing while playing. And that the installer brings whatever is missing in the PC, telling first.

**What worked**
- Measuring where the time went. It was not the disc nor writing the videos, but the graphics card, and how the other program
  used it: 37 pictures each second. DirectML, which Windows already has, gave 92 with the same model.
- Looking inside that, too. More than a third of the time went to the simplest step, the one between two layers. Written by
  hand, it takes the speed to 122.
- Keeping everything in memory. Before, each picture was written twice as a PNG file.
- Saying no to an option. Making them while the game goes on needed priorities, another process, and a text in the title. All
  that code is gone.

**What didn't**
- A newer version of the other program's library. Windows Defender deleted it as a virus. It was never opened, and we did not
  look for a way around.
- Adding a margin to each picture, for its edges. It did not come closer to the result of before, and took longer.

**Checked by script:** the pictures against those of the other program: 54 dB, which is only rounding. All the videos, against
the disc. An installation from nothing: 112 s to download and compile, 70 s for the textures, and the rest for the videos.
The list of missing tools, with pretend ones: all missing, saying no, and one that fails.

**Not checked:** really installing the tools, on a PC that does not have them. Graphics cards of NVIDIA and Intel. Windows 10.

## 2 January 2027: from nine minutes to three and a half

**Asked for:** HD textures and videos made "very, very, very fast", even if the videos lose a little.

**What worked**
- Asking what the time depends on. For the videos, it is how many pixels the model gets. So instead of a faster model, it gets
  smaller pictures: five sizes were compared, with numbers and side by side. At 320x320 it makes 295 each second, and not 122.
- Using again what we had learnt. DirectML had been good for the videos, and it was also good for the textures: 18 seconds instead
  of 70. What made it possible was putting many of them in one sheet, because preparing the model for 24 sizes would have taken
  nearly as long as using it.
- Doing two things at once. While the compiler uses the processor, the graphics card had nothing to do. Now what makes the HD files
  is a small program apart, which is ready half a minute after starting.

**What didn't**
- The first idea: to make again only what changes from one picture to the next. Before writing it, a script measured how much
  that is. In nearly all the videos, all of the picture changes.
- Starting the game on any other day took 14 seconds, because now CMake was asked twice if something was new. It is not asked now
  if the disc is the same, and it takes 2.

**Checked by script:** all the 44,063 pictures are there, and one of each six, in its place against the disc: 34 to 45 dB, as
before. The 580 textures against those of the other program: 52 dB, and 38 the worst, one of the effects. An installation from nothing:
3 minutes and 25 seconds until the game opens. Cutting it in the middle and going on, a game that cannot be compiled,
and a folder with some videos of before and some of now. The logos, the menu and the prologue, in the game.

**Not checked:** graphics cards of NVIDIA and Intel, or with little memory: the textures need about 1 GB. Windows 10.

## 2 January 2027: the controller vibrates

**Asked for:** the game has an option for the vibration, and it did nothing. Also, to forget about choosing keys and buttons:
it is not in the roadmap any more.

**What worked**
- Reading what the game does before the console's library. It had already worked out the strength of two motors, as it was
  made for other consoles too. On a GameCube that became "on" or "off". Now modern controllers get the real strengths.
- Giving the orders ourselves to an Xbox controller by Bluetooth, because the library that reads it cannot make it vibrate.

**Checked by script:** charging gives all of both motors, and other things less, the same at 30 and 180 frames a second. With the
option off, nothing. A real Xbox controller took the orders in both ways.

**Not checked:** how it feels, which only a person can say. Controllers of PlayStation and Nintendo.

## 2 January 2027: four things that looked broken

**Asked for:** characters that were a little transparent in the cutscenes that the game draws. Spyro in the air for ever, if one
pressed jump without stopping at the start of a new game, and then the camera could not find Sparx. A white trail besides the
violet one. The crest of Spyro going into his body at 180 frames a second.

**What worked**
- Looking at the order in which things are drawn. The shade was worked out before the characters of a cutscene were there, so
  it had the shape of what was behind them.
- Trying the jump with a script, 26 times in a row. It was a mistake of the original: the level takes the control away from him,
  and that also stopped his fall. Now he lands first.
- Measuring the crest at 30 and at 180 frames a second. It bent twice as much.

**What didn't**
- For the characters, doing all of that after them. They were solid, but darker than before, because what is only for the
  level, such as the sun's shadows, then went over them too. Now only the shade waits.
- Taking the other colours away from the trail just before the game chose its own way of mixing them, for the first shape. That
  was the white one.

**Checked by script:** two cutscenes before and after, with the same light. The jumps, and that the camera then looks up and down and
finds Sparx. Two glides, with both wings violet. The crest: its numbers are in [timing](timing.md).

**Not checked:** all the cutscenes of the game.

## 2 January 2027: no memory cards

**Asked for:** not to see anything about memory cards, because this is a PC. Only the notice that the game already has, which says
that it saves by itself.

**What worked**
- Changing the texts where the game keeps them, after it has read them. Of its 489 texts, 35 talked about cards, slots or taking the
  card out. Changing them in the six languages is one function that can be tested without the game.
- Looking at the icon from near. It was a small drawing of a GameCube Memory Card. Now it is a violet and gold floppy disk, drawn
  from shapes as the buttons are.

**Checked by script:** no mention is left in the six languages, and no text is longer than before. In the game, in English: a new
game, saving, loading, going on without saving, the icon while it saves, and the message when the file cannot be written.

**Not checked:** the other five languages on the screen, as the American disc does not let you choose them.

## 2 January 2027: an icon

**Asked for:** an icon, minimalist and violet.

**What worked**
- A dragonfly, seen from above, in two violets. It is a drawing of our own, and not one of the game's characters, because those
  have an owner.
- Showing three at a time, in the real sizes and over light and dark.

**What didn't**
- Dragons. With facets it was too much, a flat one looked like a demon, and a round one like a cow.
- A tail. When it is small, it is an arrow.

**Checked:** that Windows gives it for the program's file and for its window, large and small.

## 2 January 2027: Discord knows what you play

**Asked for:** that Discord shows the game, with its icon, and not as an option.

**What worked**
- Talking to Discord without its library. It is a pipe, and five kinds of messages.
- Asking the game how it calls each level, instead of a list of ours.
- A pretended Discord inside a test, which refuses us, says nothing, or is closed and opened again.

**What didn't**
- An option to turn it off. It was made, and taken out the same day: Discord already has its own.

**Checked:** the names of six worlds, the menu and the cutscenes, by script. A real Discord took the number of our application, and
gave back its name and what we had said.

**Not checked:** the levels where one flies. Discord on other systems.
