// What DirectML does not do, or does slowly, to make a picture of a video larger.
RWByteAddressBuffer original : register(u0);  // red, green and blue, one after another, from 0 to 1
RWByteAddressBuffer detail : register(u1);    // 48 numbers for each pixel: 3 colours of 4x4
RWByteAddressBuffer large : register(u2);     // the picture four times larger: 4 numbers of 16 bits for each pixel
RWByteAddressBuffer result : register(u3);
ByteAddressBuffer slopes : register(t0);      // for each step between two layers, 64

cbuffer Sizes : register(b0) {
    uint2 small_size;
    uint is_half;  // whether the numbers have 16 bits
    uint between;  // which step between two layers
};

static const uint kTimes = 3;

float load(RWByteAddressBuffer buffer, uint i) {
    if (!is_half) return asfloat(buffer.Load(i * 4));
    return f16tof32(buffer.Load(i / 2 * 4) >> (i % 2 * 16));
}

// Between two layers: what is below zero gets smaller, more or less for each of the 64 numbers of a pixel. Each
// thread takes 16 bytes, where they are.
static const uint kGroup = 64, kRow = 32768;  // groups in a row: more than 65535 are not allowed

float4 bend(float4 value, float slope) { return max(value, 0) + min(value, 0) * slope; }

[numthreads(kGroup, 1, 1)] void bend_negative(uint3 id : SV_DispatchThreadID) {
    const uint i = id.y * kRow * kGroup + id.x;
    const uint pixels = small_size.x * small_size.y;
    const uint channel = i * (is_half ? 8 : 4) / pixels;
    if (channel >= 64) return;
    const float slope = asfloat(slopes.Load((between * 64 + channel) * 4));
    const uint4 bits = detail.Load4(i * 16);
    if (is_half) {
        const uint4 low = f32tof16(bend(f16tof32(bits), slope)), high = f32tof16(bend(f16tof32(bits >> 16), slope));
        detail.Store4(i * 16, low | high << 16);
    } else {
        detail.Store4(i * 16, asuint(bend(asfloat(bits), slope)));
    }
}

// After the last one: the model says what to add to the picture made four times larger.
[numthreads(8, 8, 1)] void add_detail(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= small_size)) return;
    const uint pixels = small_size.x * small_size.y;
    const uint i = id.y * small_size.x + id.x;
    const float3 colour = float3(load(original, i), load(original, pixels + i), load(original, pixels * 2 + i));
    for (uint place = 0; place < 16; ++place) {
        float3 all = colour;
        for (uint c = 0; c < 3; ++c) all[c] += load(detail, (c * 16 + place) * pixels + i);
        const uint3 halves = f32tof16(all);
        const uint2 at = id.xy * 4 + uint2(place % 4, place / 4);
        large.Store2((at.y * small_size.x * 4 + at.x) * 8, uint2(halves.x | halves.y << 16, halves.z));
    }
}

float3 large_pixel(int2 at) {
    const uint2 p = uint2(clamp(at, 0, int2(small_size * 4) - 1));
    const uint2 halves = large.Load2((p.y * small_size.x * 4 + p.x) * 8);
    return f16tof32(uint3(halves.x, halves.x >> 16, halves.y));
}

// Smooth, and with edges that are a little sharper.
float4 cubic(float t) {
    const float a = -0.75;
    const float4 d = float4(1 + t, t, 1 - t, 2 - t);
    const float2 near = ((a + 2) * d.yz - (a + 3)) * d.yz * d.yz + 1;
    const float2 far = ((a * d.xw - 5 * a) * d.xw + 8 * a) * d.xw - 4 * a;
    return float4(far.x, near.x, near.y, far.y);
}

float3 pixel(uint2 at) {
    const float2 place = (at + 0.5) * 4 / kTimes - 0.5;
    const int2 first = int2(floor(place));
    const float4 across = cubic(place.x - first.x), down = cubic(place.y - first.y);
    float3 colour = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) colour += large_pixel(first + int2(x, y) - 1) * across[x] * down[y];
    }
    return floor(saturate(colour) * 255 + 0.5);
}

uint to_byte(float value) { return uint(clamp(value + 0.5, 0, 255)); }

// Then it is made three times larger than the original, as brightness in rows, and below the two colours, at half
// size (NV12). 4x2 pixels at a time: two times four bytes of brightness, and four of colour.
[numthreads(8, 8, 1)] void finish(uint3 id : SV_DispatchThreadID) {
    const uint2 size = small_size * kTimes;
    if (id.x * 4 >= size.x || id.y * 2 >= size.y) return;
    uint2 light = 0;
    uint colours = 0;
    for (uint half_of = 0; half_of < 2; ++half_of) {
        float3 mean = 0;
        for (uint i = 0; i < 4; ++i) {
            const uint x = half_of * 2 + i % 2;
            const float3 colour = pixel(uint2(id.x * 4 + x, id.y * 2 + i / 2));
            light[i / 2] |= to_byte(dot(colour, float3(0.299, 0.587, 0.114))) << (x * 8);
            mean += colour / 4;
        }
        const uint blue = to_byte(128 + dot(mean, float3(-0.168736, -0.331264, 0.5)));
        const uint red = to_byte(128 + dot(mean, float3(0.5, -0.418688, -0.081312)));
        colours |= (blue | red << 8) << (half_of * 16);
    }
    result.Store(id.y * 2 * size.x + id.x * 4, light.x);
    result.Store((id.y * 2 + 1) * size.x + id.x * 4, light.y);
    result.Store((size.y + id.y) * size.x + id.x * 4, colours);
}
