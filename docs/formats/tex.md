# TEX textures

One picture per file. Numbers are big-endian. Read by `src/formats/texture.cpp`.

| Offset | Size | Meaning |
|---:|---:|---|
| 0x00 | 4 | Pixel format: 0 is RGB5A3 (51 files), 2 is CMPR (532 files) |
| 0x04 | 4 | Width |
| 0x08 | 4 | Height |
| 0x14 | 4 | Not zero: smaller copies (mipmaps) follow, down to 8 pixels on the shorter side |
| 0x18 | 4 | Unknown; sometimes 1 |
| 0x20 | | Pixels, in the GameCube's own layout: RGB5A3 in 4x4 tiles, CMPR in 8x8 |

## How sure are we?

For all 583 textures on the disc, the size worked out from the header is exactly the size of the file.
The colours and tile order are checked by eye: characters and scenery look right.

We only decode the largest picture. The graphics card makes the smaller ones.
