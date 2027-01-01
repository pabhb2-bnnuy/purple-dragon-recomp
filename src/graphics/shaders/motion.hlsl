// Writes how far each pixel has moved since the last picture: where it was, less where it is, as
// parts of the picture. FSR uses it to find the same point in the pictures before.

struct PixelInput {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// ---- Everything that stays in its place, and only moves because the camera does ----

cbuffer Still : register(b0, space3) {
    float4 to_previous[4];  // rows. From what the camera sees now to what it saw, both as the card keeps them
    float2 jitter;          // of the picture, as a part of it
};
Texture2D<float> depths : register(t0, space2);

float2 still_main(PixelInput input) : SV_Target0 {
    float depth = depths.Load(int3(input.position.xy, 0));
    float2 now = input.uv - jitter;
    float4 seen = float4(now * float2(2, -2) + float2(-1, 1), depth, 1);
    float3 before = float3(dot(to_previous[0], seen), dot(to_previous[1], seen), dot(to_previous[3], seen));
    return before.xy / before.z * float2(0.5, -0.5) + 0.5 - now;
}

// ---- What moves by itself: it is drawn again, where it was the nearest ----

// The same rows as in gx.hlsl, those of now and those of the last picture.
cbuffer Positions : register(b0, space1) { float4 positions[64]; };
cbuffer Before : register(b1, space1) { float4 positions_before[64]; };
cbuffer Projection : register(b2, space1) { float4 projection[4]; };
cbuffer ProjectionBefore : register(b3, space1) {
    float4 projection_before[4];
    float2 stretch;  // size of what the camera sees, as a part of the picture
};

struct MovingInput {
    float4 position : SV_Position;
    float3 now : TEXCOORD0;
    float3 before : TEXCOORD1;
};

MovingInput moving_vertex(float4 raw : TEXCOORD0, uint4 matrices : TEXCOORD12) {
    uint row = matrices.x + 4;
    float4 seen = float4(dot(positions[row & 63], raw), dot(positions[(row + 1) & 63], raw),
                         dot(positions[(row + 2) & 63], raw), 1);
    float4 seen_before = float4(dot(positions_before[row & 63], raw), dot(positions_before[(row + 1) & 63], raw),
                                dot(positions_before[(row + 2) & 63], raw), 1);
    MovingInput output;
    output.position = float4(dot(projection[0], seen), dot(projection[1], seen), dot(projection[2], seen),
                             dot(projection[3], seen));
    output.now = output.position.xyw;
    output.before = float3(dot(projection_before[0], seen_before), dot(projection_before[1], seen_before),
                           dot(projection_before[3], seen_before));
    output.now.xy *= stretch;
    output.before.xy *= stretch;
    return output;
}

float2 moving_pixel(MovingInput input) : SV_Target0 {
    return (input.before.xy / input.before.z - input.now.xy / input.now.z) * float2(0.5, -0.5);
}
