# Roadmap

Each phase ends with something you can run. There are no dates: this is a hobby and an experiment.

## ✅ Phase 0: Groundwork
Build, tests, documentation, `purple-extract`, the frame clock and a first window.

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
- [x] Make each frame cheaper: from 12 to 3.7 ms in the heaviest places of the first level, on our test
      PC. [How](timing.md#being-fast-enough)
- [x] Drive the game with the new clock, at any frame rate
- [x] Fix the code that assumes 30 frames a second ([what it was](timing.md#what-assumed-30-frames-a-second))
- [x] Compare running, turning, jumping and gliding at 30, 60, 120, 180 and 240 fps
- [ ] Compare fights, flying as Cynder and the later levels. This needs a person who plays them

## Phase 4: Options in the game's menu
- [x] A page of our own in the game's Options, in the main menu and in the pause, in its six languages
- [x] Resolution, fullscreen and borderless, VSync, frame limit
- [x] Any picture shape from 4:3 to 32:9, field of view, antialiasing
- [x] A camera for the mouse, except when flying
- [x] A button to skip cutscenes, also the prologue and the logos, which the original does not let you skip
- [x] How fast the camera turns, to taste: for the stick, and in finer steps for the mouse
- [x] FSR instead of antialiasing, for any brand of graphics card, and with pictures in between for who wants them
- [x] The buttons of the player's controller, in all the game: Xbox, PlayStation, Switch or GameCube
- [x] The controller vibrates, if the game's own option is on
- [x] Discord shows that you are playing, and in which level
- [x] Saving as on a PC: the game does not talk about memory cards, in any of its languages
- [ ] Things that the original also leaves in the middle of a wide picture: the icon of the automatic
      saving, and the glare of the sun near the edges

## Phase 5: Much faster
Before the 4K textures, which will need the room. On our test PC, at 1920x1080 with the highest antialiasing,
a fight in the first level went down to 80 fps. Now it stays over 300.
[How](timing.md#being-fast-enough)

- [x] Measure the heaviest places again, fights included: the processor, the graphics card, and the slowest
      frames and not only the average
- [x] Take work away from the game's thread, starting with the functions that cost the most
- [x] Take work away from the graphics card, above all with antialiasing
- [x] No stutters while playing: the slowest frames close to the usual ones, also the first time. Loading a
      level still stops for a moment, about 0.1 s, behind the loading screen
- [x] Check that everything still looks and plays the same: in the first level, exactly
      the same without antialiasing
- [x] Measure the later levels: over 350 fps at the start of 15 of their parts
- [ ] Play the later levels. Their heaviest fights have not been measured

## Phase 6: Better graphics, for who wants them
A page in the options, where **Original** is the default and looks exactly as before. The colours, the models and
the mood of 2006 stay, though what is added may be easy to notice, if it is made from what the game
already has. It has to work with any antialiasing, FSR, picture shape and brand of graphics card.

- [x] The page, with Original, Enhanced, and Custom to choose each one
- [x] Soft particles: fire and smoke do not end in a straight line where they touch something
- [x] Contact shadows: a little darker where things meet, like under a rock
- [x] Shadows with soft edges, and a glow without steps or stripes
- [x] See farther: things do not appear as Spyro walks, and there is less fog
- [x] Light worked out for each pixel, with relief and shine that come from the game's own textures and lights
- [x] Rays of the sun between trees, rocks and ruins
- [x] Light that bounces: lava, crystals and fire give their colour to what is near
- [x] Reflections in ice, pools, crystals and polished floors
- [x] Cutscenes with the background out of focus, as in a film
- [x] Air that trembles over lava, and richer colours
- [x] Shadows that the sun casts from trees, rocks and ruins
- [x] Mist that the sun, fire and crystals light up
- [x] Grass, snow and water that notice who walks on them
- [x] Characters with curves instead of corners
- [x] Light that goes everywhere: each thing lights up and darkens those around it
- [x] Spyro with skin and gold that shine, and wings that let the light through and leave a trail when he glides

## Phase 7: HD textures
- [x] Load larger textures instead of the game's: up to 4096x2048, for those of 1024x512
- [x] Make them from the player's own copy, when the game is installed
- [x] Also for the energy, the menus and the letters
- [x] The videos, two and a half times larger, for everybody
- [ ] Load textures that other people draw

## Phase 8: 1.0
- [ ] The whole game finished from start to end
- [x] An installer that asks for the player's disc image, brings what is missing in the PC, and makes all the HD

## Later
Mods, Linux and Steam Deck, more languages.
