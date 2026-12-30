# MIN materials

How a surface is drawn: 803 files of 488 bytes. Numbers are little-endian. Read by
`src/formats/material.cpp`.

A bit mask at 0x1E0 says which fields the file sets. The others keep the game's defaults.

| Bit | Field at | Meaning | Default |
|---:|---:|---|---|
| | 0x00 | Name (text) | |
| 0x2 | 0x24 | Blending: 1 adds, 2 subtracts, others use alpha | 3 |
| 0x4 | 0x28 | Where the texture coordinates come from: 2 is reflections, 3 the model | 3 |
| 0x8 | 0x30 | Colour: four floats | white |
| 0x10 | 0x40 | Texture matrix | none |
| 0x80 | 0x2C | Alpha at or below this is not drawn (float) | |
| 0x100 | 0xE0 | Hidden side: 0 none, 1 back, 2 front | 1 ? |
| 0x200 | 0xE1 | Not drawn at all ? | 0 |
| 0x400 | 0xE2, 0xE3 | Do not repeat the texture, across and down | 0 |
| 0x800 | 0xE4 | Writes depth | 1 |
| 0x1000 | 0xE5 | Tests depth | 1 |
| 0x8000 | 0xE8 | Texture name (text) | the material's name |
| 0x10000 | 0x108 | A second material's name ? | |
| 0x10000000 | 0x1BC | Kind of material (text) | `MK2_Standard` |

**Many materials have no `.min` file.** Models then name a texture directly, and every setting is
the default. Of the names used by models, 1,938 have only a texture, 1,595 only a `.min`, 1,287 both
and 111 neither.

## How sure are we?

The layout comes from the code that loads it, as seen in the decompilation, and all 803 files decode.
Fields marked with ? are guesses. We do not use the texture matrix, the other coordinate sources,
the hidden flag or the kind of material yet.
