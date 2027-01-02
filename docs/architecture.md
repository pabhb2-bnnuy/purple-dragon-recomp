# Architecture

Small libraries with one job each. Dependencies point one way, and only `app` knows about all of
them.

```text
src/app ──► src/graphics ──► src/core, src/formats, SDL3
   ├──────► src/game ──────► src/core, src/runtime, src/formats
   └──────► src/runtime ───► src/formats, src/sound, src/video, src/saves
                 └─────────► the translated game   made from the player's disc, in build/

src/hd ──► src/model, src/textures, src/video ──► src/formats

tools/viewer ──► src/renderer ──► SDL3, src/core, src/formats
tools/extract ─► src/formats
```

`src/core`, `src/formats`, `src/presence`, `src/sound` and `src/saves` depend on nothing, and `src/video` only on `src/formats`.

## How the game runs

```text
disc image ─► spyro06.elf ─► tools/recompile ─► C ─► the compiler ─► purple-dragon-recomp.exe
```

1. While building, `tools/recompile` turns each function of the original program into a C function
   that works on the console's registers and memory.
2. `src/runtime` replaces the console's libraries. It finds functions by name in the program's
   symbols and puts ours in their place: `machine.replace("VIWaitForRetrace", ...)`.
3. The game's code runs as it was. When it draws, it writes commands for the console's graphics chip,
   and `src/graphics` draws them on the PC's graphics card.

Functions of the game itself are replaced with readable C++ in the same way, in `src/game`. The ones that
have nothing to do with playing are in `src/runtime/replacements.cpp`: the first one decodes the videos,
and `tests/test_original.cpp` runs both versions and compares them.

`tools/recompile` has these parts:

| File | What it does |
|---|---|
| `program.py` | Reads the program |
| `instructions.py` | Turns each instruction into C |
| `registers.py` | Finds out which registers each function needs, so that they can be ordinary variables |
| `decimals.py` | Chooses how to keep each decimal: the console had pairs of doubles, but nearly always used them as floats, which a PC adds and multiplies four at a time |
| `addresses.py` | Finds out which loads and stores surely go to memory, so that nobody has to look at each one |
| `recompile.py` | Puts it all together, and applies `frame_steps.txt` |

`decimals.py` and `addresses.py` are only for speed: without them the game does the same, slower.

## `src/core`
Pure logic. `FrameClock` and `FrameLimiter` are *given* the time instead of asking for it, so tests
can run ten seconds at 5000 fps instantly. `Worker` does things in another thread, one after another.
`Settings` are the player's options, and the text of the file where they are kept. `RecordFile` keeps things
that take a while to make. `SlowNote` notes what may have held up a frame, for `--times`.

## `src/game`
The game's own functions, written again. `MainLoop` drives it at any frame rate, `trails.cpp` and
`spyro_speed.cpp` do what cannot be corrected with a simple rule, and so does `loose_bones.cpp` for his crest. [Timing](timing.md) explains why.
`ground_marks.cpp` corrects a mistake of the original: footprints, and the earth of each step, covered the fire.
`finished_jump.cpp` corrects another: if a level told Spyro not to move while he was jumping, he stayed in the air.
`drawing_marks.cpp` tells the renderer when the level is complete and which shapes are particles, shadows or glow, with
settings that the graphics chip did not have. It writes them only if an enhancement needs them.
`far_view.cpp` makes things be seen from farther away, and moves the fog. The game decides with the same numbers
which enemies wake up, so they only change while it looks for what to draw.
`sun.cpp` knows where the sun is painted in each sky, as the game does not say it. In the skies without one, the light
comes from where the main light of the level does.

The rest is for the options:

- `MenuFiles` changes the [files that describe the menus](formats/bni.md) on their way to the game.
- `ButtonPrompts` makes the game show the buttons of another controller. The game writes them as letters of a font,
  `font_buttons`: this changes where each letter is and how wide, and the three texts that call a button by its name.
  `draw_button_icons`, in `src/textures`, draws them from shapes, and the renderer puts that picture instead of the
  font's. `Input` knows which controller was used last.
- `PcMenu` adds pages to them. It knows nothing about what the options do: it gets a list of texts and
  choices from `src/app/options_page.cpp`. **To add an option**, put it in `Settings` and in that list.
- `Picture` makes the game draw for any shape of picture, and widens the view.
- `PlayerCamera` turns the camera as far as the mouse has moved, and changes how fast the stick turns it.
- `Rumble` knows how much the game wants the controller to vibrate. The game works it out for two motors, as it was made
  for several consoles, though a GameCube controller has only one. `PadShaker`, in `src/app`, gives it to the controller in
  short orders, so that it stops by itself if the game does.
- `save_notices.cpp` changes what the game says about memory cards, once it has read its texts. The new ones are in
  `src/saves/save_texts.cpp`, in six languages. None is longer than the one it replaces, as there is no more room.
  The icon of the automatic saving was a card too, so the renderer puts `draw_save_icon` instead.
- `Whereabouts` knows if the player is in the menu, in a cutscene or playing, and how the game calls the level.
- `CutsceneSkip` skips a cutscene as the game itself does, so that whatever comes after it still happens.

## `src/formats`
Everything reads through `ByteSource`, a block of bytes with random access. Sources stack:

```text
RkvArchive ► SliceSource (one file on the disc) ► CisoSource ► FileSource
```

Because of that, the game reads straight from the player's image without unpacking it. Bounds are checked in one place, `ByteSource::read`, and damaged input throws `FormatError`.

On top of those, `decode_texture`, `parse_material` and `parse_model` turn a file's bytes into plain
structures. They know nothing about graphics cards.

## `src/runtime`
`Machine` holds the console's memory and the translated functions. `Threads` runs the game's threads
as Windows fibers: one at a time and only switching at known points, so the game always sees the same
order of things. `Console` has the clock and the stand-ins for the console's libraries: `os.cpp` for
the system, `cards.cpp` for memory cards and `devices.cpp` for everything else.

A console interrupts the program whenever something happens. Here that is only possible when the game
calls one of our functions, so a loop that just waits for a value in memory to change would never
end. The translator finds those loops and adds a call to them.

## `src/sound`
The game's own sound library is translated too. Every 5 ms it leaves a list of commands for the sound
chip, and `Mixer` carries them out: it reads each voice from the sound memory, changes its pitch and
adds it to the mix. `src/app/speaker.cpp` sends the result to the sound card about 45 ms later, and
adjusts its speed very slightly so that it neither runs out nor falls behind.

## `src/video`
Decodes the pictures of `.thp` videos: the logos, some scenes and the background of the title. The
console's decoder has a small mistake that draws faint vertical lines, and ours does not.

Large copies are shown instead of them:

- `make_videos`, in `src/hd`, makes them when the game is installed, in parts of ten seconds. Everything goes at once:
  some threads read pictures from the disc (`ThpFile`) and make them smaller, one gives them to the graphics card, and another writes them.
- Smaller, yes: they have marks of compression and not much detail, so 320x320 pixels say nearly the same as 512x512, and
  the model needs 2.5 times less for them. They come out of it with 1280x1280.
- `VideoWriter` keeps them in H.264. That and `VideoReader` are Media Foundation, which is part of Windows. If an edition of
  Windows does not have it, the game shows its own videos.
- `VideoWatch`, in `src/game`, says which picture of which video the game has just decoded.
- `VideoPlayer` has that one ready. It reads some ahead, in another thread.
- `GxRenderer::add_video_picture` puts it instead of the game's three textures: brightness and two colours.

The game goes on decoding its own videos, and decides when each picture is shown. That keeps the sound in time.

## `src/presence`
`DiscordLink` tells Discord what the player is doing. It needs no library: Discord listens to the programs of the same PC, in a
pipe, and each message is a size and a text in JSON. It works in its own thread, so the game never waits for it, and it looks
again every 15 seconds if Discord is not open. `src/app/main.cpp` has the number of our application there, which gives it
its name and its icon. `tests/test_discord.cpp` has a pretended Discord that it talks to.

## `src/saves`
`MemoryCard` keeps each saved file as a `.gci` in a folder. A file is written under another name
first, so a power cut cannot leave half of it, and deleting one keeps it as `.bak`. The name is for the game, which still
thinks that it has a card. The player never sees one.

## `src/graphics`
The console's processor and its graphics chip worked at the same time, and so do these, each in its own
thread:

```text
the game ─► GxThread ───────────────► GxSender ─────────────► graphics card
            GxCommands, GxRenderer    records SDL_GPU commands
            prepare a GxFrame         and shows the picture
```

`GxCommands` reads the stream of commands and keeps the chip's settings. It knows nothing about
graphics cards, so tests feed it by hand. `GxRenderer` turns the result into a `GxFrame`, a list of what
has to be drawn, and `GxSender` draws it with SDL_GPU, on Direct3D 12 for now. When the game finishes a
frame it waits until the one before has been sent.

- One pair of shaders does what the chip did with fixed circuits. The game's settings are data for
  them, so there are no pauses to compile shaders while playing.
- That is slow for the graphics card, so `GxPipelines` also makes shaders for the exact settings that the
  game is using, in low-priority threads. They are the same source with the settings as constants. While
  one is not ready, the general one draws the same picture. `--one-shader` uses only that one. All of them
  are kept in `shaders.bin`, next to `settings.ini`, and made again when the program starts. That file can
  be deleted at any time.
- `TextureStock` has empty textures ready, because making them takes long and a level needs many at once.
- The alpha of what is mixed with the picture is nearly always the same, and a graphics card cannot mix the
  colour and write another alpha in one go. So it is left for later, and a single rectangle writes it for
  everything, before anything reads it.
- What the shaders need to know, like matrices, is different for nearly every shape. Each block of numbers
  has first what is always needed, and only that part is sent.
- Shapes are collected for a whole frame, and those drawn alike are joined.
- The picture is drawn at the window's size, not enlarged from the original 640 pixels. `GxView` says its
  shape and size, and how many times larger to draw it for antialiasing.
- Copies of the picture, for glows and reflections, stay in the graphics card and are found by the
  address they would have in memory. When the game reads several consecutive ones as one, they are joined.
  Those that nobody reads before the next copy to the same place are not made.
- With FSR there are two pictures. The scene is drawn smaller, each time moved by a part of a pixel. `GxScene`
  finds where the scene ends and what goes over it starts, and that part is drawn at full size after FSR.
  FSR also needs to know where each pixel was in the last picture, and the game does not say it. `GxMotion` works
  it out from the matrices of the same model in both pictures: most of them agree, and that is the camera.
- `Fsr` is the only file that talks to AMD's library. It needs Direct3D's own objects, which SDL keeps to itself,
  so `cmake/PatchSDL.cmake` adds three functions to SDL that give them, and a way to let AMD make the window's pictures.
- The rows below the picture, where the game prepares its glow, are a surface of their own.
- `GxEffects` is for the enhancements that the player can choose, in `effects.hlsl`. It works out how far each
  pixel is, and from that the contact shadows, before the particles are drawn. Particles use the same distances
  to fade near what is behind them. That needs a shader made for them, so until it is ready they are drawn as in
  the original. With the original look nothing of this runs.
  The game leaves in the alpha of the picture where the shadows of things fall, and then darkens it with one large
  shape. With soft shadows we draw that step instead: the same darkness, spread over the surface where it falls. The
  glow is the game's own too, and only the last step, where it is added to the picture, is ours.
- Detailed light is in `gx.hlsl` itself, after `#ifdef RICH`, and only in the shaders made for a single combination:
  until one is ready, that shape is drawn as in the original. It takes the relief from the first texture of each
  shape, as if what is dark were deep. The game paints most of its light in the vertices, so the relief only makes that
  light stronger or weaker, and the average stays. The lights that are near, like fire, come from the game, which
  finds them for each shape even if it then ignores them.
- The rays of the sun are in `effects.hlsl`, and are added before the particles are drawn. From each pixel we look
  at the picture on the way to the sun, in 24 times 8 places, and there is as much light as sky is seen there. It
  is done with half as many pixels across and down, and then added with every one.
- The bounced light is added once the level is whole, with its particles, because the game adds the glow of lava and
  fire after everything solid. What is bright and has a strong colour counts as a light. From each pixel we look at 16
  places around, and add the light of each by how far it is and which way the surface faces. Only what is on the
  screen gives light.
- Reflections are also added when the level is whole. `game/polish.cpp` has the list of materials that reflect, by their
  name. Their shapes are drawn again with `mirror.hlsl`, only to know which pixels they cover and which way they face.
  From each of those we follow the light back over the picture until it meets something, or the sky. What is not on
  the screen cannot be reflected, so there the surface looks as usual.
- Film focus works in the cutscenes that the game draws, not while playing or in videos. `game/film_camera.cpp` follows
  the camera and the characters of the cutscene, and says from how far to how far things are in focus. The rest is
  blurred before the energy, the texts and the subtitles are drawn, so none of those is.
- Hot air uses the same list of materials as the reflections, which also says what is lava. Each pixel looks down the
  picture for lava that is not far below and in front of what it shows, and if there is some it is moved a little, by
  noise that rises. What is in front of the lava stays still.
- Rich colours is the last thing before the energy and the texts, and only needs the finished picture.
- Sun shadows draw what gives shade four times, as the sun sees it, each time with more of the world: `SunMaps`. They go
  over the level before the mist. `game/shade_casters.cpp` adds what the camera does not see but still gives shade.
  Characters are not in the maps: the game already draws their shadow.
- The mist goes over the picture after the shadows, and uses the same maps, so that there are beams of light between the
  trees. The lights that are near come from the game: `game/lights.cpp`.
- `game/living_ground.cpp` tells the picture who has touched the ground, and where. Grass bends in the vertex shader. Snow
  and water use `GroundMap`, a picture of the ground around the camera, seen from above, that remembers.
- `RoundModels` cuts each triangle of a character in sixteen, on a curve ("PN triangles"). SDL_GPU has no tessellation, so
  `round.hlsli` reads the corners from a list. The game moves the skin of its characters itself, so that list
  is written for each picture. What is walked on is left as it is, or Spyro would float or sink.
- Global light takes the place of the contact shadows and the bounced light. From each pixel it looks along some lines
  of the picture, and keeps which parts of the half circle over the surface are covered, in 32 bits. What is covered
  gets no light from the sky, and takes the colour of what covers it. The glow of fire and crystals is not a thing with
  a shape, so it still goes the old way, but not into what is covered.
- Deluxe Spyro is in `gx.hlsl`, after `#ifdef SKIN`. The game marks what has his material. His only texture says what each
  part is made of. There are also scales, but they can only be seen from very near.
- The trail of his wings is `game/wing_trails.cpp`. The model already has places for it at the tips, and the game has the
  ribbons, which it uses for his attacks. Ours are drawn twice: what is behind first loses the colours that violet does
  not have, or before a pale sky they would be white.
- The game says when each part of the picture is done with marks: see `core/drawing_marks.h`. In its cutscenes, the
  characters are drawn after everything else. Shade and global light have to wait for them, or what is behind would be
  seen through them, but sun shadows and the ground go before, as they are not for them.

Shaders are HLSL, compiled during the build with the Windows SDK's `dxc`.

## `src/textures`
HD textures. Nothing of this is used with the original look.

- `make_textures`, in `src/hd`, makes them when the game is installed. It reads the 580 textures from the disc, and gives
  them to `TextureEnlarger`.
- `sheets.cpp` puts many of them in each sheet of 576x320, and cuts the largest. Preparing the model for a size takes
  half a second, and there are 24 sizes: this way there is only one.
- `enlarge.cpp` does what the model does not know. Most textures go on at the other side, so each one gets a margin with
  what comes next, or a mirror of itself if it does not go on: that is found by looking at the edges. Alpha goes apart. What
  cannot be seen takes the colour of what is next to it. And the model changes the colours a little, so afterwards they
  are corrected to be, seen from afar, those of the game.
- `bc7.cpp` packs them, a byte for each pixel, in a way that graphics cards read as it is, with their smaller copies.
- `TexturePack` is the file. The name of each texture is the hash of its pixels as the console has them in memory, so the
  renderer needs to know nothing about files: when it finds a texture that it has not seen, it asks if there is a large one.

The rest of the renderer goes on working with the sizes of the game's textures. Only the relief of Detailed Light had to know,
because it looks at the points next to each one.

What is not a texture stays as it is: the videos.

## `src/model` and `src/hd`
What makes the HD textures and videos. The game does not have any of this: it only reads the files.

- `ModelRunner` runs a model with DirectML, which is part of Windows and uses the best way that the driver of each card
  knows: a list of layers, and shaders of ours between them. Everything stays in the memory of the graphics card.
- `VideoEnlarger` is a small model, with 18 layers. The step between two of them is a shader of ours, because with DirectML
  it took more than a third of the time. So is the last one, which leaves the picture as a video wants it.
- `TextureEnlarger` is HDcube, with 351 layers, which has learnt from GameCube and Wii textures. It is given to the card
  in 27 parts: Windows stops a card that works for two seconds without a pause, and a slow one could need that.
- `purple-hd-maker` is the program, in `src/hd`. It needs neither SDL nor the translated game, so it is ready in some
  seconds. `play.ps1` starts it then, and the rest of the game is compiled meanwhile.

## `src/app`
Owns the window, the speaker, the controls and the options. `Display` makes the window and the picture
follow the settings, and `SettingsFile` keeps them in `settings.ini`.

The command line changes some of them for that time only. Others are for tests:

| Option | For |
|---|---|
| `--drive <file>` | Plays by the orders in a file, such as `go`, `fight`, `near` or `shot`. The game stops while there are none, so an AI can look and then decide. The orders are in `driver.h` |
| `--press`, `--shots` | Presses buttons at given times, and saves pictures |
| `--speed`, `--seconds` | Runs the game's clock faster, and ends by itself |
| `--limit <fps>`, `--no-vsync` | The most frames in a second, and not waiting for the monitor. The orders `rate` and `count` of `--drive` change the first while playing, and count how often functions are called. `level` starts from any part of any level |
| `--window`, `--fullscreen`, `--size <w>x<h>` | Where to start |
| `--original` | The game's own loop, menu and picture, at 30 fps, to compare with |
| `--one-shader` | Draws everything with the general shader |
| `--even` | Time in the game only passes while it waits, so every frame is alike on any PC, and goes as fast as it can. Two runs give exactly the same pictures, so any difference between two versions is real |
| `--times` | Says every second how long frames take, and in what |
| `--record <file.wav>`, `--mute` | Saves the sound, or does not play it |
| `--saves <folder>` | Keeps saved games and settings somewhere else, so that tests never touch yours |

## `assets` and `tools/icon`
`icon.png` is for Discord. `icon.svg` is the drawing, and `icon.ico` has it in nine sizes, each drawn on its own so that the small ones are sharp. If you
change the drawing, run `tools/icon/make_icon.ps1`: it only needs Windows. It understands paths with a colour, and nothing
else of SVG. `src/app/icon.rc` puts it in the program, and the window takes it from there.

## `src/renderer` and `tools/viewer`
The model viewer from phase 1, which reads models by itself, without the game's code. It is useful to
check formats, and for the texture packs later.
