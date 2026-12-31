# BNI settings

Text settings, made smaller: 290 files that describe the menus, enemies, levels, sounds and more. Each one
was a text file like this, and keeps its structure and its words. Numbers are big-endian. Read and written
by `src/formats/ini_file.cpp`.

```text
[UserInterface]
OptionsScreen
    id = OptionsScreen
    MarkerButtonGroup
        position = 320.0, 260.0, 0.0
```

## Header (0x44 bytes)

Places are counted from the end of the header.

| Offset | Meaning |
|---:|---|
| 0x00 | Name of the original file (text, 32 bytes). Often empty |
| 0x20 | 100. Perhaps a version |
| 0x24 | Number of lines |
| 0x28 | Size of the rest of the file |
| 0x2C | Where the strings are |
| 0x30 | Where the values are |
| 0x34, 0x38 | Where there is a table to find sections fast, and its size |
| 0x3C, 0x40 | Where the list of the first line of each section is, in the order of their names ?, and its size |

## Lines (16 bytes each)

| Offset | Meaning |
|---:|---|
| 0x0 | How many values it has. -1 is the end of a list of lines, and has nothing else |
| 0x2 | Name of the section, in the first line of each one |
| 0x4 | Name of the line |
| 0x6 | Its first value |
| 0x8 | The first of the lines inside it |
| 0xA | The console that it is for: `GC`, `P2`, `XB`, `PC` or `PP`. Other consoles ignore it |
| 0xC | 0. The game keeps a pointer here |

A value is the number of a string. Strings end with a zero and start at multiples of 4, and their number is
that place divided by 4. 0xFFFF is none.

## Menus

The files called `.ui.bni` have a line for each thing on the screen, and inside it, its position, size and
what happens when it is chosen: `OnActivate` with a target, a message and an argument, or an order for the
game's console. That is how our page of options works: see `src/game/pc_menu.cpp`.

## How sure are we?

The reader understands all 290 files. For those with one section, which are the only ones that we write,
reading, writing and reading again gives the same: `purple-extract verify` checks it. The game accepts the
menus that we write.
