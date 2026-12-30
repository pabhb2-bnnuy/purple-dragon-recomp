# MDL and MDG models

Each model is two files: `.mdl` describes it and `.mdg` holds the triangles. Numbers are big-endian.
Read by `src/formats/model.cpp`.

## `.mdl`

| Offset | Size | Meaning |
|---:|---:|---|
| 0x00 | 4 | `MDL3` |
| 0x04 | 2 | Number of parts |
| 0x06 | 2 | Number of materials |
| 0x0A | 2 | Number of reference points |
| 0x0C | 2 | Number of custom entries ? |
| 0x30 | 12 | Lowest corner of the box around the model |
| 0x40 | 12 | Size of that box |
| 0x50 | 4 | Offset of the parts, 0x40 bytes each |
| 0x54 | 4 | Offset of the offsets of the material names |
| 0x58, 0x60 | 4 | Offsets of the reference points and custom entries |
| 0x68 | 4 | Offset of the mesh table |

In a part, 0x30 is the offset of its name, 0x38 its kind (1 byte) and 0x3A its bone (2 bytes).

| Kind | Parts | Meaning |
|---:|---:|---|
| 0 | 13,585 | Rigid |
| 1, 2 | 380 | Bends with the bones |
| 5 | 24 | Also changes shape, such as Spyro's snout when he talks |

The mesh table has one offset into the `.mdg` for each part and material, or 0 for none. They are
at `part + material × number of parts`.

## `.mdg`

After the magic `MDG3` come the meshes. Each starts with a header:

| Offset | Size | Meaning |
|---:|---:|---|
| 0x06 | 2 | Number of strips |
| 0x10 | 4 | Size of the strips |
| 0x14 | 4 | Size of the colours |
| 0x18 | 4 | Size of the positions |
| 0x1C | 4 | Size of the texture coordinates |
| 0x20 | | Strips, then those three lists in that order |

A strip is `0x98`, a 2-byte count and 9 bytes per vertex: position index (2), normal (3 signed
bytes, divided by 64), colour index (2) and texture coordinate index (2).

- **Position:** three floats. In parts that bend, 8 more bytes hold two bones and the
  weight between them (1 byte each); the rest is unknown.
- **Colour:** RGBA, one byte each. The game's lighting is partly painted into it.
- **Texture coordinates:** two signed 2-byte numbers, divided by 4096.

The world is **left-handed**: x right, y up, z forward, and the front of a triangle is clockwise.

## How sure are we?

All 1,214 models decode: 13,989 meshes and 2,372,741 triangles. An independent script counts the
same. For the handedness, 5,354 triangles agree with their normals and 11 do not, in a sample of three models.
Fields marked with ? are guesses. Vertices are shown as stored, in the pose the model was made in.
