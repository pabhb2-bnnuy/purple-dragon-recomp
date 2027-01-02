// The numbers of a model: one plane after another, with 16 or 32 bits each.
cbuffer Constants : register(b0) {
    uint2 size;    // in pixels
    uint is_half;  // whether the numbers have 16 bits
    uint number;   // what each shader says
    float factor;
    uint3 unused;
};

float load(RWByteAddressBuffer buffer, uint i) {
    if (!is_half) return asfloat(buffer.Load(i * 4));
    return f16tof32(buffer.Load(i / 2 * 4) >> (i % 2 * 16));
}

// To change all of them where they are, each thread takes 16 bytes: 8 numbers or 4.
static const uint kGroup = 64, kRow = 32768;  // groups in a row: more than 65535 are not allowed

struct Some {
    float4 low, high;
};
Some load_some(RWByteAddressBuffer buffer, uint at) {
    const uint4 bits = buffer.Load4(at * 16);
    Some some;
    some.low = is_half ? f16tof32(bits) : asfloat(bits);
    some.high = is_half ? f16tof32(bits >> 16) : 0;
    return some;
}
void store_some(RWByteAddressBuffer buffer, uint at, Some some) {
    buffer.Store4(at * 16, is_half ? f32tof16(some.low) | f32tof16(some.high) << 16 : asuint(some.low));
}
