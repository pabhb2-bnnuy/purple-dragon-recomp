// What DirectML does not do, or does slowly, to make a picture of a video larger.
#include "numbers.hlsli"

RWByteAddressBuffer original : register(u0);  // red, green and blue, from 0 to 1
RWByteAddressBuffer detail : register(u1);    // 48 numbers for each pixel: 3 colours of 4x4
RWByteAddressBuffer result : register(u2);
ByteAddressBuffer slopes : register(t0);      // for each step between two layers, 64

// Between two layers: what is below zero gets smaller, more or less for each of the 64 numbers of a pixel.
[numthreads(kGroup, 1, 1)] void bend_negative(uint3 id : SV_DispatchThreadID) {
    const uint i = id.y * kRow * kGroup + id.x;
    const uint channel = i * (is_half ? 8 : 4) / (size.x * size.y);
    if (channel >= 64) return;
    const float slope = asfloat(slopes.Load((number * 64 + channel) * 4));
    Some some = load_some(detail, i);
    some.low = max(some.low, 0) + min(some.low, 0) * slope;
    some.high = max(some.high, 0) + min(some.high, 0) * slope;
    store_some(detail, i, some);
}

uint to_byte(float value) { return uint(clamp(value + 0.5, 0, 255)); }

// After the last one: the model says what to add to the picture made four times larger. Here it is done, and the
// picture goes to brightness in rows, and below the two colours, at half size (NV12). Each thread makes 4x4 pixels.
[numthreads(8, 8, 1)] void finish(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    const uint pixels = size.x * size.y, row = size.x * 4;
    const uint i = id.y * size.x + id.x;
    const float3 colour = float3(load(original, i), load(original, pixels + i), load(original, pixels * 2 + i));
    uint4 light = 0;
    float3 means[4] = {(float3)0, (float3)0, (float3)0, (float3)0};  // of 2x2 pixels
    for (uint place = 0; place < 16; ++place) {
        float3 one = colour;
        for (uint c = 0; c < 3; ++c) one[c] += load(detail, (c * 16 + place) * pixels + i);
        one = floor(saturate(one) * 255 + 0.5);
        const uint x = place % 4, y = place / 4;
        light[y] |= to_byte(dot(one, float3(0.299, 0.587, 0.114))) << (x * 8);
        means[y / 2 * 2 + x / 2] += one / 4;
    }
    for (uint y = 0; y < 4; ++y) result.Store((id.y * 4 + y) * row + id.x * 4, light[y]);
    for (uint half_of = 0; half_of < 2; ++half_of) {
        uint colours = 0;
        for (uint x = 0; x < 2; ++x) {
            const float3 mean = means[half_of * 2 + x];
            const uint blue = to_byte(128 + dot(mean, float3(-0.168736, -0.331264, 0.5)));
            const uint red = to_byte(128 + dot(mean, float3(0.5, -0.418688, -0.081312)));
            colours |= (blue | red << 8) << (x * 16);
        }
        result.Store((size.y * 4 + id.y * 2 + half_of) * row + id.x * 4, colours);
    }
}
