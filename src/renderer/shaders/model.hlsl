// Draws the game's models. SDL_GPU fixes the register spaces: 1 for vertex uniforms,
// 2 for pixel textures and 3 for pixel uniforms.

cbuffer Frame : register(b0, space1) {
    float4x4 view_projection;
    float4x4 view;
};

cbuffer Surface : register(b0, space3) {
    float4 surface_colour;
    float3 light_direction;  // towards the light
    float alpha_cutoff;
    float environment_map;
};

Texture2D surface_texture : register(t0, space2);
SamplerState surface_sampler : register(s0, space2);

struct VertexInput {
    float3 position : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float4 colour : TEXCOORD3;
};

struct PixelInput {
    float4 position : SV_Position;
    float3 normal : TEXCOORD0;
    float3 view_normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float4 colour : TEXCOORD3;
};

PixelInput vertex_main(VertexInput input) {
    PixelInput output;
    output.position = mul(view_projection, float4(input.position, 1));
    output.normal = input.normal;
    output.view_normal = mul((float3x3)view, input.normal);
    output.uv = input.uv;
    output.colour = input.colour;
    return output;
}

float4 pixel_main(PixelInput input) : SV_Target0 {
    // Approximates how the game places reflections, from the normal as the camera sees it.
    float2 reflected = normalize(input.view_normal).xy * float2(0.5, -0.5) + 0.5;
    float2 uv = environment_map > 0 ? reflected : input.uv;
    float4 colour = surface_texture.Sample(surface_sampler, uv);

    // One soft light so that shapes read. The game's own lights come with its levels.
    float light = 0.7 + 0.3 * dot(normalize(input.normal), light_direction);
    colour.rgb *= input.colour.rgb * surface_colour.rgb * light;
    // The game doubles alpha: halfway is already opaque.
    colour.a = saturate(colour.a * input.colour.a * surface_colour.a * 2);
    if (colour.a <= alpha_cutoff) discard;
    return colour;
}
