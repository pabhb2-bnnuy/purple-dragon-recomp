// Draws what gives shade as the sun sees it: only how far from the sun it is.

// The same rows as in gx.hlsl.
cbuffer Positions : register(b0, space1) { float4 positions[64]; };
cbuffer Map : register(b1, space1) { float4 to_map[3]; };  // see SunMaps

struct CastInput {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

CastInput cast_vertex(float4 raw : TEXCOORD0, float2 uv : TEXCOORD4, uint4 matrices : TEXCOORD12) {
    uint row = matrices.x + 4;
    float4 seen = float4(dot(positions[row & 63], raw), dot(positions[(row + 1) & 63], raw),
                         -dot(positions[(row + 2) & 63], raw), 1);
    CastInput output;
    output.position = float4(dot(to_map[0], seen), dot(to_map[1], seen), dot(to_map[2], seen), 1);
    output.uv = uv;
    return output;
}

cbuffer Cast : register(b0, space3) { float cut; };  // from which alpha it is solid, or 0 if all of it is
Texture2D leaves : register(t0, space2);
SamplerState leaves_sampler : register(s0, space2);

void cast_pixel(CastInput input) {
    if (cut > 0 && leaves.Sample(leaves_sampler, input.uv).a < cut) discard;
}
