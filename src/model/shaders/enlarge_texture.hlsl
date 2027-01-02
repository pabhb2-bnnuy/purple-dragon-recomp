// What goes between the layers of the model that makes textures larger.
#include "numbers.hlsli"

RWByteAddressBuffer first : register(u0);
RWByteAddressBuffer second : register(u1);
RWByteAddressBuffer third : register(u2);

// first += second * factor. If `number` is not zero, what comes out goes to the third too.
[numthreads(kGroup, 1, 1)] void add(uint3 id : SV_DispatchThreadID) {
    const uint i = id.y * kRow * kGroup + id.x;
    if (i * (is_half ? 8 : 4) >= size.x * size.y * 64) return;
    Some some = load_some(first, i);
    const Some more = load_some(second, i);
    some.low += more.low * factor;
    some.high += more.high * factor;
    store_some(first, i, some);
    if (number) store_some(third, i, some);
}

// The second is twice as wide and tall as the first, with each pixel four times. `size` is that of the first, and its
// width is even. Each thread takes two numbers, and makes two rows of four.
[numthreads(8, 8, 1)] void twice(uint3 id : SV_DispatchThreadID) {
    if (id.x * 2 >= size.x || id.y >= size.y * 64) return;
    const uint at = id.y * size.x + id.x * 2;
    const uint channel = id.y / size.y, y = id.y % size.y;
    const uint to = (channel * size.y * 2 + y * 2) * size.x * 2 + id.x * 4;
    const uint2 bits = is_half ? (first.Load(at * 2) >> uint2(0, 16)) & 0xffff : first.Load2(at * 4);
    for (uint row = 0; row < 2; ++row) {
        const uint place = to + row * size.x * 2;
        if (is_half) second.Store2(place * 2, bits * 0x10001);
        else second.Store4(place * 4, bits.xxyy);
    }
}

// From three planes to four bytes for each pixel.
[numthreads(8, 8, 1)] void finish(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    const uint pixels = size.x * size.y, i = id.y * size.x + id.x;
    const float3 colour = float3(load(first, i), load(first, pixels + i), load(first, pixels * 2 + i));
    const uint3 bytes = uint3(saturate(colour) * 255 + 0.5);
    second.Store(i * 4, bytes.x | bytes.y << 8 | bytes.z << 16 | 0xff000000);
}
