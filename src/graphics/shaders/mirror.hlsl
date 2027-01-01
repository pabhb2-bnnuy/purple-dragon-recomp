// Draws again the surfaces that reflect, to know which pixels they cover, which way they face and how much they
// reflect. effects.hlsl finds then what is seen in them.

// The same rows as in gx.hlsl.
cbuffer Positions : register(b0, space1) { float4 positions[64]; };
cbuffer Projection : register(b1, space1) { float4 projection[4]; };
cbuffer Normals : register(b2, space1) { float4 normals[32]; };

struct MirrorInput {
    float4 position : SV_Position;
    float3 normal : TEXCOORD0;
    float3 east : TEXCOORD1;   // two directions of the model, for the camera
    float3 south : TEXCOORD2;
    float2 spot : TEXCOORD3;   // where it is on the ground
    float alpha : TEXCOORD4;
};

float3 turn(uint row, float3 way) {
    return float3(dot(normals[row].xyz, way), dot(normals[(row + 1) & 31].xyz, way),
                  dot(normals[(row + 2) & 31].xyz, way));
}

MirrorInput mirror_vertex(float4 raw : TEXCOORD0, float4 normal : TEXCOORD1, float4 colour : TEXCOORD2,
                          uint4 matrices : TEXCOORD12) {
    uint row = matrices.x + 4;
    float4 seen = float4(dot(positions[row & 63], raw), dot(positions[(row + 1) & 63], raw),
                         dot(positions[(row + 2) & 63], raw), 1);
    MirrorInput output;
    output.position = float4(dot(projection[0], seen), dot(projection[1], seen), dot(projection[2], seen),
                             dot(projection[3], seen));
    output.normal = turn(matrices.x & 31, normal.xyz);
    output.east = turn(matrices.x & 31, float3(1, 0, 0));
    output.south = turn(matrices.x & 31, float3(0, 0, 1));
    output.spot = raw.xz;
    output.alpha = colour.a;
    return output;
}

cbuffer Mirror : register(b0, space3) {
    float slope;    // from depth to distance
    float offset;
    float amount;   // from 0 to 1
    float seconds;  // or less than 0 if it has no waves
    float faint;    // 1 if it is mixed with what is under it
};
Texture2D<float> distances : register(t0, space2);

// Some waves that go different ways, each a little faster than the one before.
float2 waves(float2 spot) {
    float2 sum = 0;
    for (int i = 0; i < 5; ++i) {
        float2 way = float2(cos(i * 2.4), sin(i * 2.4)) * (0.02 + 0.013 * i);
        sum += normalize(way) * cos(dot(way, spot) + seconds * (0.9 + 0.35 * i));
    }
    return sum / 5;
}

float4 mirror_pixel(MirrorInput input) : SV_Target0 {
    float here = offset / (input.position.z + slope);
    if (abs(distances.Load(int3(input.position.xy, 0)) - here) > 2 + here * 0.01) discard;  // something covers it
    float3 normal = dot(input.normal, input.normal) > 0.01 ? normalize(input.normal) : 0;
    if (seconds >= 0 && any(normal)) {
        float2 moved = waves(input.spot) * 0.05;
        normal = normalize(normal + moved.x * normalize(input.east) + moved.y * normalize(input.south));
    }
    return float4(normal.xy, -normal.z, amount * lerp(1, input.alpha, faint));
}
