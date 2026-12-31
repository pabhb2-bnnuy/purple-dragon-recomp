// Does in shaders what the console's graphics chip did with fixed circuits: it moves and lights
// vertices, and mixes textures and colours in up to 16 steps. One pair of shaders reads the
// game's settings as data, so it can draw anything at once. GxPipelines also compiles this file
// while the game runs, with the most important settings written in it: such a shader is several
// times faster, but it is good for a single combination and takes a while to be ready.

// ---- Vertices ----

// Rows; each matrix is three of them. Only as many as the shape needs have something, and the first
// four are the last ones (see GxRows).
cbuffer Positions : register(b0, space1) { float4 positions[64]; };
cbuffer Normals : register(b2, space1) { float4 normals[32]; };
cbuffer Finals : register(b3, space1) { float4 finals[64]; };  // a second set for texture coordinates
#define POSITION_ROW(i) positions[((i) + 4) & 63]

struct Light {
    float4 colour;
    float4 angle;     // how it fades away from its direction
    float4 distance;  // and with distance
    float4 position;
    float4 direction;
};

cbuffer Transform : register(b1, space1) {
    float4 projection[4];
    float4 ambient[2];
    float4 material[2];
    Light lights[8];
    uint4 channels;             // settings of colour 0, colour 1, alpha 0 and alpha 1
    uint4 texgen[8];            // settings; settings of the second matrix
    uint colour_count;
    uint texgen_count;
    uint use_finals;
};

// What a shader for a single combination has written in it. GxPipelines defines all or none.
#ifndef SPECIAL
#define UNROLL
#define COLOUR_COUNT colour_count
#define CHANNELS channels
#define TEXGEN_COUNT texgen_count
#define TEXGENS texgen
#define USE_FINALS use_finals
#define STAGES for (uint i = 0; i < stage_count; ++i) run_stage(mixer, stages[i]);
#define LAST_STAGE stages[stage_count - 1]
#define SWAPS swaps
#define ALPHA_TESTS (alpha_test >> 16)
#define FOG (fog_settings >> 20)
#define LOGIC logic_operation
#else
static const uint CHANNELS[4] = {CHANNEL_LIST};
static const uint2 TEXGENS[8] = {TEXGEN_LIST};
#endif

struct VertexInput {
    float4 position : TEXCOORD0;  // the last number of these two is always 1
    float4 normal : TEXCOORD1;
    float4 colour0 : TEXCOORD2;
    float4 colour1 : TEXCOORD3;
    float2 uv[8] : TEXCOORD4;
    uint4 matrices[3] : TEXCOORD12;
};

// A pixel can have several samples, with one colour for all those that a shape covers. If the shape
// is cut by its texture, like leaves, each needs its own. EACH_SAMPLE is the distance between them.
#ifdef EACH_SAMPLE
#define PLACE sample
#else
#define PLACE
#define EACH_SAMPLE 1
#endif

struct PixelInput {
    float4 position : SV_Position;
    PLACE float4 colour0 : TEXCOORD0;
    PLACE float4 colour1 : TEXCOORD1;
    PLACE float3 uv[8] : TEXCOORD2;
};

float4 light_channel(uint settings, float4 vertex, float4 ambient_colour, float4 material_colour,
                     float3 position, float3 normal) {
    float4 surface = (settings & 1) ? vertex : material_colour;
    if (!(settings & 2)) return surface;
    float4 sum = (settings & 64) ? vertex : ambient_colour;
    uint mask = (settings >> 2 & 15) | (settings >> 11 & 15) << 4;
    uint diffuse = settings >> 7 & 3, fading = settings >> 9 & 3;
    UNROLL for (uint i = 0; i < 8; ++i) {
        if (!(mask >> i & 1)) continue;
        Light light = lights[i];
        float3 towards = light.position.xyz - position;
        float strength = 1;
        if (fading == 1) {  // highlights
            towards = normalize(light.position.xyz);
            float amount = dot(normal, towards) >= 0 ? max(0, dot(normal, light.direction.xyz)) : 0;
            float3 powers = float3(1, amount, amount * amount);
            strength = max(0, dot(light.angle.xyz, powers)) / max(dot(light.distance.xyz, powers), 1e-6);
        } else {
            float squared = max(dot(towards, towards), 1e-12), range = sqrt(squared);
            towards /= range;
            if (fading == 3) {
                float amount = max(0, dot(towards, light.direction.xyz));
                strength = max(0, dot(light.angle.xyz, float3(1, amount, amount * amount))) /
                           max(dot(light.distance.xyz, float3(1, range, squared)), 1e-6);
            }
        }
        float facing = dot(towards, normal);
        sum += light.colour * strength * (diffuse == 0 ? 1 : diffuse == 1 ? facing : max(0, facing));
    }
    return surface * saturate(sum);
}

PixelInput vertex_main(VertexInput input) {
    // AMD's driver stops working if the shader chooses among its inputs with a number that it has
    // worked out, so it chooses from a copy.
    float2 uvs[8] = {input.uv[0], input.uv[1], input.uv[2], input.uv[3],
                     input.uv[4], input.uv[5], input.uv[6], input.uv[7]};
    uint matrices[9] = {input.matrices[0].x, input.matrices[0].y, input.matrices[0].z,
                        input.matrices[0].w, input.matrices[1].x, input.matrices[1].y,
                        input.matrices[1].z, input.matrices[1].w, input.matrices[2].x};
    float4 raw = input.position;
    uint m = matrices[0];
    float3 position = float3(dot(POSITION_ROW(m), raw), dot(POSITION_ROW(m + 1), raw),
                             dot(POSITION_ROW(m + 2), raw));
    uint n = m & 31;
    float3 normal = float3(dot(normals[n].xyz, input.normal.xyz),
                           dot(normals[(n + 1) & 31].xyz, input.normal.xyz),
                           dot(normals[(n + 2) & 31].xyz, input.normal.xyz));
    normal = dot(normal, normal) > 0 ? normalize(normal) : float3(0, 0, 0);

    PixelInput output;
    float4 seen = float4(position, 1);
    output.position = float4(dot(projection[0], seen), dot(projection[1], seen),
                             dot(projection[2], seen), dot(projection[3], seen));

    float4 colours[2] = {input.colour0, input.colour1};
    float4 lit[2];
    UNROLL for (uint c = 0; c < 2; ++c) {
        lit[c] = colours[c];
        if (c < COLOUR_COUNT) {
            lit[c].rgb = light_channel(CHANNELS[c], colours[c], ambient[c], material[c], position, normal).rgb;
            lit[c].a = light_channel(CHANNELS[c + 2], colours[c], ambient[c], material[c], position, normal).a;
        }
    }
    output.colour0 = lit[0];
    output.colour1 = lit[1];

    float3 made[8];
    UNROLL for (uint i = 0; i < 8; ++i) {
        made[i] = float3(0, 0, 1);
        if (i >= TEXGEN_COUNT) continue;
        uint settings = TEXGENS[i].x, kind = settings >> 4 & 7, source = settings >> 7 & 31;
        if (kind >= 2) {
            made[i] = float3(lit[kind & 1].rg, 1);
            continue;
        }
        float4 from = source == 0 ? raw : source == 1 ? input.normal
                    : source >= 5 ? float4(uvs[(source - 5) & 7], 1, 1) : float4(0, 0, 1, 1);
        uint t = matrices[1 + i];
        float3 uv = float3(dot(POSITION_ROW(t), from), dot(POSITION_ROW(t + 1), from),
                           (settings & 2) ? dot(POSITION_ROW(t + 2), from) : 1);
        if (USE_FINALS) {
            uint second = TEXGENS[i].y;
            if (second & 256) uv = normalize(uv);
            uint p = second & 63;
            float4 again = float4(uv, 1);
            uv = float3(dot(finals[p], again), dot(finals[(p + 1) & 63], again),
                        dot(finals[(p + 2) & 63], again));
        }
        made[i] = uv;
    }
    for (uint o = 0; o < 8; ++o) output.uv[o] = made[o];
    return output;
}

// ---- Pixels ----

Texture2D textures[8] : register(t0, space2);
SamplerState samplers[8] : register(s0, space2);

struct Stage {
    uint colour;     // what goes in, and how it is mixed
    uint alpha;
    uint order;      // which texture, coordinate and vertex colour
    uint constants;  // which constants
};

cbuffer Pixels : register(b0, space3) {
    int4 registers[4];
    int4 constants[4];
    float4 fog_colour;
    float fog_a;
    float fog_b;
    float fog_c;
    uint fog_settings;
    uint alpha_test;
    int fixed_alpha;      // written instead of the result; -1 for none
    uint logic_operation;
    uint stage_count;
    float4 scales[8];     // texture coordinates; x and y, then detail bias
    uint4 swaps;          // four orders for the channels, 2 bits each
    Stage stages[16];
};

float4 sample_texture(uint map, float2 uv, float2 dx, float2 dy) {
    float detail = exp2(scales[map].z) * EACH_SAMPLE;
    dx *= detail;
    dy *= detail;
    switch (map) {
    case 0: return textures[0].SampleGrad(samplers[0], uv, dx, dy);
    case 1: return textures[1].SampleGrad(samplers[1], uv, dx, dy);
    case 2: return textures[2].SampleGrad(samplers[2], uv, dx, dy);
    case 3: return textures[3].SampleGrad(samplers[3], uv, dx, dy);
    case 4: return textures[4].SampleGrad(samplers[4], uv, dx, dy);
    case 5: return textures[5].SampleGrad(samplers[5], uv, dx, dy);
    case 6: return textures[6].SampleGrad(samplers[6], uv, dx, dy);
    default: return textures[7].SampleGrad(samplers[7], uv, dx, dy);
    }
}

int4 swap(int4 colour, uint order) {
    uint s = SWAPS[order];
    return int4(colour[s & 3], colour[s >> 2 & 3], colour[s >> 4 & 3], colour[s >> 6 & 3]);
}

int3 constant_colour(uint choice) {
    if (choice < 8) return (255 * (8 - int(choice)) + 4) / 8;
    if (choice < 12) return 0;
    if (choice < 16) return constants[choice & 3].rgb;
    return constants[choice & 3][choice >> 2 & 3].xxx;
}
int constant_alpha(uint choice) {
    if (choice < 8) return (255 * (8 - int(choice)) + 4) / 8;
    if (choice < 16) return 0;
    return constants[choice & 3][choice >> 2 & 3];
}

int3 mix(int3 a, int3 b, int3 c, int3 d, uint settings) {
    uint bias = settings >> 16 & 3, op = settings >> 18 & 1, scale = settings >> 20 & 3;
    int offset = bias == 1 ? 128 : bias == 2 ? -128 : 0;
    int3 between = (a << 8) + (b - a) * (c + (c >> 7));
    int shift = scale == 3 ? 0 : int(scale);
    between = ((between << shift) + (op ? 127 : 128)) >> 8;
    int3 result = ((d + offset) << shift) + (op ? -between : between);
    return scale == 3 ? result >> 1 : result;
}

bool passes(int value, uint test, int reference) {
    switch (test) {
    case 0: return false;
    case 1: return value < reference;
    case 2: return value == reference;
    case 3: return value <= reference;
    case 4: return value > reference;
    case 5: return value != reference;
    case 6: return value >= reference;
    default: return true;
    }
}

struct Mixer {
    int4 regs[4];
    int4 vertex_colours[2];
    float2 uvs[8], dx[8], dy[8];
};

Stage make_stage(uint colour, uint alpha, uint order, uint constants) {
    Stage stage = {colour, alpha, order, constants};
    return stage;
}

void run_stage(inout Mixer mixer, Stage stage) {
    uint map = stage.order & 7, coordinate = stage.order >> 3 & 7, channel = stage.order >> 7 & 7;
    int4 tex = 255;
    if (stage.order & 64) {
        float2 scale = scales[map].xy;
        tex = int4(round(sample_texture(map, mixer.uvs[coordinate] * scale, mixer.dx[coordinate] * scale,
                                        mixer.dy[coordinate] * scale) * 255));
    }
    int4 vertex = channel < 2 ? mixer.vertex_colours[channel & 1] : int4(0, 0, 0, 0);
    vertex = swap(vertex, stage.alpha & 3);
    tex = swap(tex, stage.alpha >> 2 & 3);
    int3 constant = constant_colour(stage.constants & 31);
    int constant_a = constant_alpha(stage.constants >> 5 & 31);

    int3 colours[16] = {mixer.regs[0].rgb, mixer.regs[0].aaa, mixer.regs[1].rgb, mixer.regs[1].aaa,
                        mixer.regs[2].rgb, mixer.regs[2].aaa, mixer.regs[3].rgb, mixer.regs[3].aaa,
                        tex.rgb,     tex.aaa,     vertex.rgb,  vertex.aaa,
                        int3(255, 255, 255), int3(128, 128, 128), constant, int3(0, 0, 0)};
    int alphas[8] = {mixer.regs[0].a, mixer.regs[1].a, mixer.regs[2].a, mixer.regs[3].a, tex.a, vertex.a, constant_a, 0};

    uint cs = stage.colour, as = stage.alpha;
    int4 a = int4(colours[cs >> 12 & 15], alphas[as >> 13 & 7]) & 255;
    int4 b = int4(colours[cs >> 8 & 15], alphas[as >> 10 & 7]) & 255;
    int4 c = int4(colours[cs >> 4 & 15], alphas[as >> 7 & 7]) & 255;
    int4 d = int4(colours[cs & 15], alphas[as >> 4 & 7]);

    int3 colour;
    int alpha;
    int2 packed16 = int2(a.g << 8 | a.r, b.g << 8 | b.r);
    int2 packed24 = int2(a.b << 16 | packed16.x, b.b << 16 | packed16.y);
    if ((cs >> 16 & 3) == 3) {  // compares instead of mixing
        uint width = cs >> 20 & 3;
        bool equal = cs >> 18 & 1;
        int2 pair = width == 0 ? int2(a.r, b.r) : width == 1 ? packed16 : packed24;
        bool3 yes = equal ? pair.x == pair.y : pair.x > pair.y;
        if (width == 3) yes = equal ? a.rgb == b.rgb : a.rgb > b.rgb;
        colour = d.rgb + c.rgb * int3(yes);
    } else {
        colour = mix(a.rgb, b.rgb, c.rgb, d.rgb, cs);
    }
    if ((as >> 16 & 3) == 3) {
        uint width = as >> 20 & 3;
        bool equal = as >> 18 & 1;
        int2 pair = width == 0 ? int2(a.r, b.r) : width == 1 ? packed16
                  : width == 2 ? packed24 : int2(a.a, b.a);
        alpha = d.a + ((equal ? pair.x == pair.y : pair.x > pair.y) ? c.a : 0);
    } else {
        alpha = mix(a.aaa, b.aaa, c.aaa, d.aaa, as).x;
    }
    colour = (cs >> 19 & 1) ? clamp(colour, 0, 255) : clamp(colour, -1024, 1023);
    alpha = (as >> 19 & 1) ? clamp(alpha, 0, 255) : clamp(alpha, -1024, 1023);
    mixer.regs[cs >> 22 & 3].rgb = colour;
    mixer.regs[as >> 22 & 3].a = alpha;
}

// The colour of a pixel, before it is mixed with what is behind. Ends here if it is invisible.
float4 shade(PixelInput input) {
    Mixer mixer;
    for (uint n = 0; n < 8; ++n) {
        mixer.uvs[n] = input.uv[n].xy / (input.uv[n].z == 0 ? 1 : input.uv[n].z);
        mixer.dx[n] = ddx(mixer.uvs[n]);
        mixer.dy[n] = ddy(mixer.uvs[n]);
    }
    mixer.vertex_colours[0] = int4(round(saturate(input.colour0) * 255));
    mixer.vertex_colours[1] = int4(round(saturate(input.colour1) * 255));
    for (uint r = 0; r < 4; ++r) mixer.regs[r] = registers[r];
    STAGES

    // The last stage's own output is what is drawn, whichever register it wrote.
    Stage last = LAST_STAGE;
    int4 result = int4(mixer.regs[last.colour >> 22 & 3].rgb,
                       mixer.regs[last.alpha >> 22 & 3].a) & 255;

    bool first = passes(result.a, ALPHA_TESTS & 7, alpha_test & 255);
    bool second = passes(result.a, ALPHA_TESTS >> 3 & 7, alpha_test >> 8 & 255);
    uint join = ALPHA_TESTS >> 6 & 3;
    bool visible = join == 0 ? first && second : join == 1 ? first || second
                 : join == 2 ? first != second : first == second;
    if (!visible) discard;

    float3 colour = result.rgb / 255.0;
    uint fog = FOG >> 1 & 7;
    if (fog != 0) {
        float depth = input.position.z;
        float distance = (FOG & 1) ? fog_a * depth : fog_a / (fog_b - depth);
        float amount = saturate(distance - fog_c);
        if (fog == 4) amount = 1 - exp2(-8 * amount);
        else if (fog == 5) amount = 1 - exp2(-8 * amount * amount);
        else if (fog == 6) amount = exp2(-8 * (1 - amount));
        else if (fog == 7) amount = exp2(-8 * (1 - amount) * (1 - amount));
        colour = lerp(colour, fog_colour.rgb, amount);
    }
    return float4(colour, (fixed_alpha >= 0 ? fixed_alpha : result.a) / 255.0);
}

float4 pixel_main(PixelInput input) : SV_Target0 { return shade(input); }

// The chip can also combine the bits of a pixel with those behind it. Graphics cards no longer do
// that, so this reads what is behind from a copy, which takes the place of the last texture.

float4 logic_main(PixelInput input) : SV_Target0 {
    int4 s = int4(round(shade(input) * 255));
    int4 d = int4(round(textures[7].Load(int3(input.position.xy, 0)) * 255));
    int4 result = 0;
    // Each bit of the operation says the answer for one combination of the two bits.
    if (LOGIC & 1) result |= s & d;
    if (LOGIC & 2) result |= s & ~d;
    if (LOGIC & 4) result |= ~s & d;
    if (LOGIC & 8) result |= ~s & ~d;
    return (result & 255) / 255.0;
}
