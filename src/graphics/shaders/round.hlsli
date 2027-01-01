// Makes models rounder: each triangle becomes many, on a curve that goes through its corners and is as steep there as
// they say. They are "PN triangles", by Vlachos and others (2001). Each edge depends only on its two ends, so there are
// no gaps between triangles. See RoundModels, which writes the corners.

// SDL (3.4.22) needs groups of 8 of everything: see kTextureCount. All of them are the same.
ByteAddressBuffer round_corners : register(t0, space0);
static const uint kCornerSize = 64;

float3 load3(uint at) { return asfloat(round_corners.Load3(at)); }

// Which triangle of a shape a vertex is in, and how near it is to each of its corners, when each has `n` by `n`.
struct RoundPlace {
    uint corner;  // the first one
    float3 parts;
};

RoundPlace round_place(uint id, uint first, uint n) {
    uint small = id / 3 % (n * n), triangle_number = id / 3 / (n * n), end = id % 3;
    uint row = uint(sqrt(small + 0.5)), at = small - row * row, column = at / 2;
    // In each row there is one that looks up, one that looks down, and so on.
    uint2 place = uint2(row, column);
    if (at % 2 == 0) place += end == 0 ? uint2(0, 0) : end == 1 ? uint2(1, 0) : uint2(1, 1);
    else place += end == 0 ? uint2(0, 0) : end == 1 ? uint2(1, 1) : uint2(0, 1);
    RoundPlace result;
    result.corner = first + triangle_number * 3;
    result.parts = float3(n - place.x, place.x - place.y, place.y) / n;
    return result;
}

// How far the curve between two corners goes away from the straight line, near the first one.
float3 rise(float3 from, float3 to, float3 up) {
    float3 way = to - from;
    float most = 0.3 * length(way);
    return -clamp(dot(way, up), -most, most) * up / 3;
}

float3 round_off(float3 p[3], float3 up[3], float3 parts) {
    float3 flat = p[0] * parts.x + p[1] * parts.y + p[2] * parts.z;
    float3 near01 = rise(p[0], p[1], up[0]), near10 = rise(p[1], p[0], up[1]);
    float3 near12 = rise(p[1], p[2], up[1]), near21 = rise(p[2], p[1], up[2]);
    float3 near20 = rise(p[2], p[0], up[2]), near02 = rise(p[0], p[2], up[0]);
    float a = parts.x, b = parts.y, c = parts.z;
    float3 edges = 3 * a * b * (a * near01 + b * near10) + 3 * b * c * (b * near12 + c * near21) +
                   3 * c * a * (c * near20 + a * near02);
    float3 middle = (near01 + near10 + near12 + near21 + near20 + near02) / 4;
    return flat + edges + 6 * a * b * c * middle;
}
