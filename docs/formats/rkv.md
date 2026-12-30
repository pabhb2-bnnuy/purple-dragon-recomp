# RKV2 archives

Krome's container for almost everything in the game. The GameCube disc has two: `data_gc.rkv`
(14,799 files) and `media_gc.rkv` (44, all music).

Numbers are little-endian, even on GameCube, whose processor is big-endian. Files inside an archive
have their own byte order.

## Header (128 bytes)

| Offset | Size | Meaning |
|---:|---:|---|
| 0x00 | 4 | `RKV2` |
| 0x04 | 4 | Number of files |
| 0x08 | 4 | Size of the name table |
| 0x0C | 4 | Unknown; 0 |
| 0x10 | 4 | Unknown; 16 |
| 0x14 | 4 | Offset of the file table; 128 |
| 0x18 | 4 | Size of both tables with padding: the first file starts this far after the header |
| 0x1C | 100 | Zeros |

## File table

One 20-byte entry per file, in name order:

| Offset | Size | Meaning |
|---:|---:|---|
| 0x00 | 4 | Offset of the name in the name table |
| 0x04 | 4 | Unknown; 0 in every entry |
| 0x08 | 4 | Size |
| 0x0C | 4 | Offset from the start of the archive; a multiple of 32 |
| 0x10 | 4 | CRC-32 (zlib) of the contents |

The name table comes right after: NUL-terminated names, starting with an empty one.

## How sure are we?

The reader in `src/formats/rkv.cpp` opens both archives, and the CRC-32 of all 14,843 files matches,
which confirms the size, offset and CRC fields. The unknown fields are never used.

The PS2 version's archives have the same header and entry layout.

## What is inside `data_gc.rkv`

By file extension. Meanings marked with ? are guesses from the name.

| Extension | Files | Probably |
|---|---:|---|
| `.gsb` | 7,574 | Sound and speech ? |
| `.mdl`, `.mdg` | 1,214 each | [Models](mdl.md): description and geometry |
| `.min` | 803 | [Material settings](min.md) |
| `.sub` | 704 | Subtitles ? |
| `.tex` | 583 | [Textures](tex.md) |
| `.anm`, `.ang` | 531 each | Animations ? |
| `.bbi` | 528 | Unknown |
| `.cgr` | 482 | Unknown; collision ? |
| `.bni` | 290 | Compiled settings ? |
| `.bpk`, `.pkg` | 144 each | Packages of files to load together ? |
