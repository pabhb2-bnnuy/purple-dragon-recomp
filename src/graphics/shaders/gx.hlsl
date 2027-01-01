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

#ifdef PIXEL_SIDE  // with RICH, pixels need the lights too
#define TRANSFORM_PLACE register(b1, space3)
#else
#define TRANSFORM_PLACE register(b1, space1)
#endif
cbuffer Transform : TRANSFORM_PLACE {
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
#define DIVIDED(i) true
#else
static const uint CHANNELS[4] = {CHANNEL_LIST};
static const uint2 TEXGENS[8] = {TEXGEN_LIST};
// Whether the third number of a texture coordinate can be anything but 1: see vertex_main.
#define DIVIDED(i) (USE_FINALS || ((TEXGENS[i].x >> 4 & 7) < 2 && (TEXGENS[i].x & 2)))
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
#ifdef RICH
    float3 place : TEXCOORD10;  // from the camera
    float3 normal : TEXCOORD11;
    float4 raw0 : TEXCOORD12;  // the colours before the lights
    float4 raw1 : TEXCOORD13;
#endif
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

#ifdef GRASS
// The rows have something else for grass. The first four, in their first three numbers, are the camera's right, up,
// back and place in the world. Their last ones are how many treads there are, the time, and where the wind goes.
// Then comes each tread: its place, and its strength and direction in one number.
float3 bend_grass(float3 position, float3 raw, uint m) {
    const float kReach = 75, kMost = 2.2;
    float3 up = float3(POSITION_ROW(m).y, POSITION_ROW(m + 1).y, POSITION_ROW(m + 2).y) * raw.y, ground = position - up;
    float3x3 camera = float3x3(finals[0].xyz, finals[1].xyz, finals[2].xyz);
    float3 there = mul(ground, camera) + finals[3].xyz, blade = mul(up, camera);
    float2 bend = 0;
    float pressed = 0;
    for (uint i = 0; i < uint(finals[0].w); ++i) {
        float4 tread = finals[4 + i];
        float3 apart = there - tread.xyz;
        float away = length(apart.xz);
        if (away > kReach || abs(apart.y) > 80) continue;
        float turn = floor(tread.w) * 6.2831853 / 64, strength = (frac(tread.w) - 0.25) * 2;
        float2 to = apart.xz / max(away, 8) + float2(cos(turn), sin(turn)) * 0.6;
        float much = strength * min((1 - away / kReach) * 2, 1);
        bend += to * much;
        pressed = max(pressed, much);
    }
    bend *= kMost / max(length(bend), 1);

    // Soft waves, as the wind goes over it.
    float2 wind = float2(finals[2].w, finals[3].w);
    float along = dot(there.xz, wind), across = there.x * wind.y - there.z * wind.x, t = finals[1].w;
    float wave = sin(along * 0.008 - t * 2.2 + sin(across * 0.005 + t * 0.3) * 1.5);
    bend += wind * (max(wave, 0) * 0.22 + sin(along * 0.021 - t * 3.7 + across * 0.011) * 0.05);

    float high = length(blade);
    float3 bent = blade + high * float3(bend.x, 0, bend.y);
    bent *= high / max(length(bent), 0.001) * (1 - 0.65 * saturate(pressed));
    return ground + mul(camera, bent);
}
#endif

// All but where it is and where it faces, as the camera sees them.
PixelInput work_out(VertexInput input, float3 position, float3 normal) {
    // AMD's driver stops working if the shader chooses among its inputs with a number that it has
    // worked out, so it chooses from a copy.
    float2 uvs[8] = {input.uv[0], input.uv[1], input.uv[2], input.uv[3],
                     input.uv[4], input.uv[5], input.uv[6], input.uv[7]};
    uint matrices[9] = {input.matrices[0].x, input.matrices[0].y, input.matrices[0].z,
                        input.matrices[0].w, input.matrices[1].x, input.matrices[1].y,
                        input.matrices[1].z, input.matrices[1].w, input.matrices[2].x};
    float4 raw = input.position;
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
#ifdef RICH
    output.place = position;
    output.normal = normal;
    output.raw0 = input.colour0;
    output.raw1 = input.colour1;
#endif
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

float3 turn(float3 direction, uint m) {
    return float3(dot(POSITION_ROW(m).xyz, direction), dot(POSITION_ROW(m + 1).xyz, direction),
                  dot(POSITION_ROW(m + 2).xyz, direction));
}

float3 unit(float3 a) { return dot(a, a) > 0 ? normalize(a) : 0; }

float3 find_position(VertexInput input) {
    uint m = input.matrices[0].x;
    return float3(dot(POSITION_ROW(m), input.position), dot(POSITION_ROW(m + 1), input.position),
                  dot(POSITION_ROW(m + 2), input.position));
}

float3 find_normal(VertexInput input) {
    uint n = input.matrices[0].x & 31;
    return unit(float3(dot(normals[n].xyz, input.normal.xyz), dot(normals[(n + 1) & 31].xyz, input.normal.xyz),
                       dot(normals[(n + 2) & 31].xyz, input.normal.xyz)));
}

#ifndef ROUND

PixelInput vertex_main(VertexInput input) {
    float3 position = find_position(input);
#ifdef GRASS
    position = bend_grass(position, input.position.xyz, input.matrices[0].x);
#endif
    return work_out(input, position, find_normal(input));
}

#else

#include "round.hlsli"

float4 unpack_bytes(uint four) { return float4(four & 255, four >> 8 & 255, four >> 16 & 255, four >> 24) / 255; }

VertexInput load_corner(uint i) {
    uint at = i * kCornerSize;
    VertexInput input;
    input.position = float4(load3(at), 1);
    input.normal = float4(load3(at + 12), 1);
    uint2 colours = round_corners.Load2(at + 24);
    input.colour0 = unpack_bytes(colours.x);
    input.colour1 = unpack_bytes(colours.y);
    uint3 four = round_corners.Load3(at + 32);
    UNROLL for (uint n = 0; n < 3; ++n) {
        input.matrices[n] = uint4(four[n] & 255, four[n] >> 8 & 255, four[n] >> 16 & 255, four[n] >> 24);
    }
    UNROLL for (uint u = 0; u < 8; ++u) input.uv[u] = 0;
    input.uv[0] = asfloat(round_corners.Load2(at + 44));
    return input;
}

// The rows of `finals` have something else here: the first corner of the shape, and in how many parts each side is.
PixelInput vertex_main(uint id : SV_VertexID) {
    RoundPlace place = round_place(id, asuint(finals[0].x), asuint(finals[0].y));
    VertexInput corners[3];
    PixelInput outputs[3];
    float3 positions_seen[3], up[3], normal = 0;
    VertexInput input = (VertexInput)0;
    UNROLL for (uint i = 0; i < 3; ++i) {
        corners[i] = load_corner(place.corner + i);
        positions_seen[i] = find_position(corners[i]);
        up[i] = unit(turn(load3((place.corner + i) * kCornerSize + 52), corners[i].matrices[0].x));
        float3 faces = find_normal(corners[i]);
        normal += faces * place.parts[i];
        outputs[i] = work_out(corners[i], positions_seen[i], faces);
        input.colour0 += corners[i].colour0 * place.parts[i];
        input.colour1 += corners[i].colour1 * place.parts[i];
    }
    PixelInput output = work_out(input, round_off(positions_seen, up, place.parts), unit(normal));
    UNROLL for (uint t = 0; t < TEXGEN_COUNT; ++t) {
        if ((TEXGENS[t].x >> 4 & 7) >= 2) continue;  // it comes from the light
        output.uv[t] = outputs[0].uv[t] * place.parts.x + outputs[1].uv[t] * place.parts.y +
                       outputs[2].uv[t] * place.parts.z;
    }
    return output;
}

#endif

// ---- Pixels ----

Texture2D textures[8] : register(t0, space2);
SamplerState samplers[8] : register(s0, space2);

struct Stage {
    uint colour;     // what goes in, and how it is mixed
    uint alpha;
    uint order;      // which texture, coordinate and vertex colour; 1024 if all but the alpha is to be ignored
    uint constants;  // which constants
};

cbuffer Pixels : register(b0, space3) {
    float4 registers[4];
    float4 constants[4];
    float4 fog_colour;
    float fog_a;
    float fog_b;
    float fog_c;
    uint fog_settings;
    uint alpha_test;
    float fixed_alpha;    // written instead of the result; -1 for none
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

// The chip works with whole numbers, from -1024 to 1023. Graphics cards are faster with floats, and
// up to 2^24 those are exact, so this has whole numbers in floats.

// The lowest 8 bits, which is all that the chip looks at in most of what goes in. `sure` if there is
// nothing above them.
float3 low_bits(float3 value, bool sure) { return sure ? value : value - 256 * floor(value / 256); }
float low_bits(float value, bool sure) { return sure ? value : value - 256 * floor(value / 256); }

float4 swap(float4 colour, uint order) {
    uint s = SWAPS[order];
    return float4(colour[s & 3], colour[s >> 2 & 3], colour[s >> 4 & 3], colour[s >> 6 & 3]);
}

// The first ones are eighths of 255.
static const float kEighths[8] = {255, 223, 191, 159, 128, 96, 64, 32};
float3 constant_colour(uint choice) {
    if (choice < 8) return kEighths[choice & 7];
    if (choice < 12) return 0;
    if (choice < 16) return constants[choice & 3].rgb;
    return constants[choice & 3][choice >> 2 & 3].xxx;
}
float constant_alpha(uint choice) {
    if (choice < 8) return kEighths[choice & 7];
    if (choice < 16) return 0;
    return constants[choice & 3][choice >> 2 & 3];
}

float3 mix(float3 a, float3 b, float3 c, float3 d, uint settings) {
    uint bias = settings >> 16 & 3, op = settings >> 18 & 1, scale = settings >> 20 & 3;
    float offset = bias == 1 ? 128 : bias == 2 ? -128 : 0;
    float times = scale == 1 ? 2 : scale == 2 ? 4 : 1;
    float3 between = a * 256 + (b - a) * (c + step(128, c));
    between = floor((between * times + (op ? 127 : 128)) / 256);
    float3 result = (d + offset) * times + (op ? -between : between);
    return scale == 3 ? floor(result / 2) : result;
}

bool passes(float value, uint test, float reference) {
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
    float4 regs[4];
    bool sure_colours[4], sure_alphas[4];  // see low_bits
    float4 vertex_colours[2];
    float2 uvs[8], dx[8], dy[8];
};

Stage make_stage(uint colour, uint alpha, uint order, uint constants) {
    Stage stage = {colour, alpha, order, constants};
    return stage;
}

void run_stage(inout Mixer mixer, Stage stage) {
    uint map = stage.order & 7, coordinate = stage.order >> 3 & 7, channel = stage.order >> 7 & 7;
    float4 tex = 255;
    if (stage.order & 64) {
        float2 scale = scales[map].xy;
        tex = round(sample_texture(map, mixer.uvs[coordinate] * scale, mixer.dx[coordinate] * scale,
                                   mixer.dy[coordinate] * scale) * 255);
        if (stage.order & 1024) tex = tex.aaaa;
    }
    float4 vertex = channel < 2 ? mixer.vertex_colours[channel & 1] : float4(0, 0, 0, 0);
    vertex = swap(vertex, stage.alpha & 3);
    tex = swap(tex, stage.alpha >> 2 & 3);
    uint constant_choice = stage.constants & 31, constant_a_choice = stage.constants >> 5 & 31;
    float3 constant = constant_colour(constant_choice);
    float constant_a = constant_alpha(constant_a_choice);

    float3 colours[16] = {mixer.regs[0].rgb, mixer.regs[0].aaa, mixer.regs[1].rgb, mixer.regs[1].aaa,
                          mixer.regs[2].rgb, mixer.regs[2].aaa, mixer.regs[3].rgb, mixer.regs[3].aaa,
                          tex.rgb, tex.aaa, vertex.rgb, vertex.aaa,
                          float3(255, 255, 255), float3(128, 128, 128), constant, float3(0, 0, 0)};
    bool sure_colours[16] = {mixer.sure_colours[0], mixer.sure_alphas[0], mixer.sure_colours[1], mixer.sure_alphas[1],
                             mixer.sure_colours[2], mixer.sure_alphas[2], mixer.sure_colours[3], mixer.sure_alphas[3],
                             true, true, true, true, true, true, constant_choice < 12, true};
    float alphas[8] = {mixer.regs[0].a, mixer.regs[1].a, mixer.regs[2].a, mixer.regs[3].a, tex.a, vertex.a, constant_a, 0};
    bool sure_alphas[8] = {mixer.sure_alphas[0], mixer.sure_alphas[1], mixer.sure_alphas[2], mixer.sure_alphas[3],
                           true, true, constant_a_choice < 16, true};

    uint cs = stage.colour, as = stage.alpha;
    float4 a = float4(low_bits(colours[cs >> 12 & 15], sure_colours[cs >> 12 & 15]),
                      low_bits(alphas[as >> 13 & 7], sure_alphas[as >> 13 & 7]));
    float4 b = float4(low_bits(colours[cs >> 8 & 15], sure_colours[cs >> 8 & 15]),
                      low_bits(alphas[as >> 10 & 7], sure_alphas[as >> 10 & 7]));
    float4 c = float4(low_bits(colours[cs >> 4 & 15], sure_colours[cs >> 4 & 15]),
                      low_bits(alphas[as >> 7 & 7], sure_alphas[as >> 7 & 7]));
    float4 d = float4(colours[cs & 15], alphas[as >> 4 & 7]);

    float3 colour;
    float alpha;
    float2 packed16 = float2(a.g * 256 + a.r, b.g * 256 + b.r);
    float2 packed24 = float2(a.b * 65536 + packed16.x, b.b * 65536 + packed16.y);
    if ((cs >> 16 & 3) == 3) {  // compares instead of mixing
        uint width = cs >> 20 & 3;
        bool equal = cs >> 18 & 1;
        float2 pair = width == 0 ? float2(a.r, b.r) : width == 1 ? packed16 : packed24;
        bool3 yes = equal ? pair.x == pair.y : pair.x > pair.y;
        if (width == 3) yes = equal ? a.rgb == b.rgb : a.rgb > b.rgb;
        colour = d.rgb + c.rgb * float3(yes);
    } else {
        colour = mix(a.rgb, b.rgb, c.rgb, d.rgb, cs);
    }
    if ((as >> 16 & 3) == 3) {
        uint width = as >> 20 & 3;
        bool equal = as >> 18 & 1;
        float2 pair = width == 0 ? float2(a.r, b.r) : width == 1 ? packed16
                    : width == 2 ? packed24 : float2(a.a, b.a);
        alpha = d.a + ((equal ? pair.x == pair.y : pair.x > pair.y) ? c.a : 0);
    } else {
        alpha = mix(a.aaa, b.aaa, c.aaa, d.aaa, as).x;
    }
    bool clamps_colour = cs >> 19 & 1, clamps_alpha = as >> 19 & 1;
    mixer.regs[cs >> 22 & 3].rgb = clamps_colour ? clamp(colour, 0, 255) : clamp(colour, -1024, 1023);
    mixer.regs[as >> 22 & 3].a = clamps_alpha ? clamp(alpha, 0, 255) : clamp(alpha, -1024, 1023);
    mixer.sure_colours[cs >> 22 & 3] = clamps_colour;
    mixer.sure_alphas[as >> 22 & 3] = clamps_alpha;
}

#ifdef RICH
// Light for each pixel, which the game does not have: it lights the corners of each shape, or has the
// light painted in them. All of this comes from what is already there: the relief from the drawing in
// the texture, where what is darker is deeper, and the shine from the level's own lights.
static const float kRelief = 12, kShine = 1, kGlare = 1.5;

float grey(float3 colour) { return dot(colour, float3(0.299, 0.587, 0.114)); }

struct Surface {
    float3 smooth, rough;  // which way it faces, without and with the relief
    float3 to_eye;
    float gloss;           // pale parts of a texture shine more
};

Surface find_surface(PixelInput input, Mixer mixer) {
    Surface surface;
    float3 across = ddx(input.place), down = ddy(input.place);
    surface.to_eye = -normalize(input.place);
    float3 flat = normalize(cross(across, down));
    if (dot(flat, surface.to_eye) < 0) flat = -flat;
    surface.smooth = dot(input.normal, input.normal) > 0.01 ? normalize(input.normal) : flat;
    surface.rough = surface.smooth;
    surface.gloss = 0.3;
#ifdef RELIEF_MAP
    float2 scale = scales[RELIEF_MAP].xy, uv = mixer.uvs[RELIEF_COORDINATE] * scale;
    float2 dx = mixer.dx[RELIEF_COORDINATE] * scale, dy = mixer.dy[RELIEF_COORDINATE] * scale;
    float2 size;
    textures[RELIEF_MAP].GetDimensions(size.x, size.y);
    // A point of the texture to each side, or a pixel if they are smaller than that.
    float2 far = max(1 / size, abs(dx) + abs(dy));
    float left = grey(sample_texture(RELIEF_MAP, uv - float2(far.x, 0), dx, dy).rgb);
    float right = grey(sample_texture(RELIEF_MAP, uv + float2(far.x, 0), dx, dy).rgb);
    float up = grey(sample_texture(RELIEF_MAP, uv - float2(0, far.y), dx, dy).rgb);
    float below = grey(sample_texture(RELIEF_MAP, uv + float2(0, far.y), dx, dy).rgb);
    // Which way the texture goes over the surface.
    float3 a = cross(down, surface.smooth), b = cross(surface.smooth, across);
    float3 along_u = a * dx.x + b * dy.x, along_v = a * dx.y + b * dy.y;
    float longest = max(dot(along_u, along_u), dot(along_v, along_v));
    if (longest > 0) {
        float2 rises = float2(right - left, below - up);
        // The console's textures are compressed in little squares, which are not part of the drawing.
        float amount = dot(rises, rises);
        rises *= amount / (amount + 0.004);
        float3 slope = (rises.x * along_u + rises.y * along_v) / sqrt(longest);
        surface.rough = normalize(surface.smooth - kRelief * slope);
    }
    surface.gloss = saturate((left + right + up + below) * 0.25 + 0.1);
#endif
    return surface;
}

// Mostly what the relief adds: if all of a floor shone at once, it would only be paler.
float shine(Surface surface, float3 towards) {
    float3 middle = normalize(towards + surface.to_eye);
    float2 facing = saturate(float2(dot(surface.rough, middle), dot(surface.smooth, middle)));
    float2 shines = pow(facing, 28);
    return max(0, shines.x - 0.7 * shines.y) * saturate(dot(surface.smooth, towards) * 4);
}

// Two of the level's three far lights come from above, one from each side. The other one comes from
// below. The first one rules, or the relief of one would undo that of the other.
static const float kAbove[3] = {0, 1, 0.3};

float3 towards_far(uint i) { return normalize(lights[i].position.xyz + float3(0, 1e-6, 0)); }  // never nothing

// How much lighter or darker the relief makes it. It is around 1, as the light itself is already painted.
float relief(Surface surface) {
    float rough = 0.25, smooth = 0.25;
    [unroll] for (uint i = 1; i < 3; ++i) {
        float3 towards = towards_far(i);
        float r = dot(surface.rough, towards) * 0.5 + 0.5, s = dot(surface.smooth, towards) * 0.5 + 0.5;
        rough += kAbove[i] * r * r;
        smooth += kAbove[i] * s * s;
    }
    return rough / smooth;
}

float3 enrich(float3 colour, PixelInput input, Surface surface, bool lit) {
    float3 painted = saturate(input.colour0.rgb);
    float3 light = relief(surface), added = 0;
    // The shine has the colour of the light that is painted there, and is not seen where there is none.
    [unroll] for (uint i = 1; i < 3; ++i) {
        added += painted * kAbove[i] * shine(surface, towards_far(i));
    }
    uint near = fog_settings >> 24;
    [unroll] for (uint n = 3; n < 8; ++n) {
        [branch] if (near >> n & 1) {
            float3 towards = lights[n].position.xyz - input.place;
            float squared = max(dot(towards, towards), 1e-6);
            towards /= sqrt(squared);
            float strength = 1 / max(dot(lights[n].distance.xyz, float3(1, sqrt(squared), squared)), 1e-3);
            float3 arrives = lights[n].colour.rgb * min(strength, 4);
            if (!lit) light += arrives * kGlare * saturate(dot(surface.rough, towards));
            added += arrives * shine(surface, towards);
        }
    }
    // What is black, like a shadow on the ground, has no shine.
    added *= kShine * surface.gloss * saturate(grey(colour) * 4);
    // What is already pale gets less, so that it does not end up white.
    float3 result = colour * light / (1 + colour * max(0, light - 1));
    return result + added * (1 - saturate(result));
}
#endif

#ifdef SKIN
// Spyro has a single texture for all of him, and its drawing says what each part is made of. All of it is small in the
// picture, so that what makes it look alive is how the light goes around him, and not its details.

// Rows of round scales, each over the next one, as those of a fish. Gives how the surface leans, how near the edge of
// its scale it is, and a number for each scale.
static const float kScales = 50;  // of them, in the width of the texture
float4 scales_at(float2 uv) {
    static const float kRadius = 0.57;
    float2 at = uv * kScales;
    float first = floor(at.y * 2);
    [unroll] for (int i = -1; i < 2; ++i) {
        float row = first + i, shift = frac(row * 0.5), column = round(at.x - shift);
        float2 from = at - float2(column + shift, row * 0.5);
        float away = length(from);
        if (away > kRadius) continue;
        float which = frac(sin(dot(float2(column, row), float2(12.9898, 78.233))) * 43758.5453);
        return float4(from / kRadius, smoothstep(0.65, 1, away / kRadius), which);
    }
    return 0;
}

float3 dress(float3 colour, PixelInput input, Surface surface, Mixer mixer) {
    float2 uv = mixer.uvs[RELIEF_COORDINATE], dx = mixer.dx[RELIEF_COORDINATE], dy = mixer.dy[RELIEF_COORDINATE];
    float3 drawing = sample_texture(RELIEF_MAP, uv * scales[RELIEF_MAP].xy, dx * scales[RELIEF_MAP].xy,
                                    dy * scales[RELIEF_MAP].xy).rgb;
    float2 on = frac(uv);
    bool mouth = on.x > 0.62 && on.y < 0.14 || on.x > 0.88 && on.y < 0.64 && on.y > 0.45;
    bool eye = on.x < 0.115 && on.y < 0.245 || on.x > 0.46 && on.x < 0.62 && on.y > 0.24 && on.y < 0.375;
    float most = max(drawing.r, max(drawing.g, drawing.b)) + 0.001;
    float violet = smoothstep(1.3, 1.9, drawing.b / (drawing.g + 0.02)) * (drawing.b > drawing.r * 0.95);
    float membrane = smoothstep(0.3, 0.42, drawing.b / most) * smoothstep(0.72, 0.62, drawing.g / most) *
                     smoothstep(0.18, 0.1, abs(drawing.g - drawing.b) / most) * (drawing.r >= most - 0.001) *
                     (on.y < 0.35) * !mouth * !(on.x < 0.25 && on.y > 0.19);
    float gold = smoothstep(0.55, 0.65, drawing.g / most) * smoothstep(0.6, 0.45, drawing.b / most) * !eye;
    if (eye) violet = membrane = 0;

    float3 normal = surface.rough, up = surface.to_eye;
    float tint = 0;
    float3 across = ddx(input.place), down = ddy(input.place);
    if (violet > 0) {
        float4 scale = scales_at(uv);
        // From the directions of the texture to those of the surface.
        float3 a = cross(down, surface.smooth), b = cross(surface.smooth, across);
        float3 along_u = a * dx.x + b * dy.x, along_v = a * dx.y + b * dy.y;
        float longest = max(dot(along_u, along_u), dot(along_v, along_v));
        float seen = saturate(1.4 - max(length(dx), length(dy)) * kScales * 2.2) * violet;  // not if they are too small
        float3 lean = scale.x * along_u + scale.y * along_v;
        if (longest > 0) normal = normalize(normal + lean / sqrt(longest) * 0.5 * seen);
        tint = (scale.w - 0.5) * seen;
        colour *= 1 - scale.z * 0.3 * seen;
    }
    float3 painted = mixer.vertex_colours[0].rgb / 255;
    float bright = saturate(grey(painted) * 1.6);
    float facing = saturate(dot(normal, up)), edge = pow(1 - facing, 4);

    uint packed = uint(scales[6].w);
    float3 sun = float3(packed >> 16 & 255, packed >> 8 & 255, packed & 255) / 255, towards_sun = scales[6].xyz;
    float3 towards[3] = {towards_far(1), towards_far(2), normalize(towards_sun + float3(0, 1e-6, 0))};
    float3 arrives[3] = {painted, painted * 0.3, sun * 0.9};

    float3 added = 0, through = 0;
    float3 flat = normalize(cross(across, down));
    if (dot(flat, up) < 0) flat = -flat;
    float sharp = eye ? 220 : violet > 0.5 ? 46 : 24, strong = eye ? 1.2 : violet * 0.75 + gold * 0.6 + membrane * 0.2;
    // Scales change their colour a little with the side from which they are seen, like those of a beetle.
    float3 sheen = lerp(float3(0.75, 0.45, 1), float3(0.35, 0.7, 1), saturate(facing * 1.3 - 0.2 + tint * 0.8));
    float3 metal = eye ? 1 : violet * sheen + gold * float3(1, 0.78, 0.35) + membrane * float3(1, 0.6, 0.5);
    uint near = fog_settings >> 24;
    [unroll] for (uint n = 0; n < 8; ++n) {
        float3 way, light;
        if (n < 3) {
            way = towards[n];
            light = arrives[n];
        } else {
            if (!(near >> n & 1)) continue;
            way = lights[n].position.xyz - input.place;
            float squared = max(dot(way, way), 1e-6);
            way /= sqrt(squared);
            float3 fades = lights[n].distance.xyz * float3(1, sqrt(squared), squared);
            light = lights[n].colour.rgb * min(1 / max(fades.x + fades.y + fades.z, 1e-3), 2);
        }
        float shines = pow(saturate(dot(normal, normalize(way + up))), sharp) * saturate(dot(surface.smooth, way) * 4);
        added += light * metal * shines * strong;
        // What comes from behind the wings goes through them, more if it is right behind.
        float behind = saturate(-dot(flat, way)), straight = pow(saturate(-dot(way, up)), 6);
        through += light * (behind * 0.55 + straight * 1.3);
    }
    colour *= 1 + tint * 0.16;
    // The light of the sky, on the edges of the body.
    float3 rim = violet * float3(0.5, 0.42, 1) * 0.55 + gold * 0.25;
    added += edge * bright * saturate(surface.smooth.y * 0.5 + 0.6) * rim;
    added += through * membrane * drawing * drawing * float3(1.5, 0.75, 0.45);
    return colour + added * (1 - saturate(colour));
}
#endif

// The colour of a pixel, before it is mixed with what is behind. Ends here if it is invisible.
float4 shade(PixelInput input) {
    Mixer mixer;
    for (uint n = 0; n < 8; ++n) {
        mixer.uvs[n] = input.uv[n].xy;
        if (DIVIDED(n)) mixer.uvs[n] /= input.uv[n].z == 0 ? 1 : input.uv[n].z;
        mixer.dx[n] = ddx(mixer.uvs[n]);
        mixer.dy[n] = ddy(mixer.uvs[n]);
    }
    mixer.vertex_colours[0] = round(saturate(input.colour0) * 255);
    mixer.vertex_colours[1] = round(saturate(input.colour1) * 255);
#ifdef RICH
    Surface surface = find_surface(input, mixer);
    bool lit = false;  // whether the game itself adds the lights that are near
    float4 raw[2] = {input.raw0, input.raw1};
    [unroll] for (uint c = 0; c < 2; ++c) {
        if (c >= COLOUR_COUNT || !(CHANNELS[c] & 2) || !(CHANNELS[c] >> 2 & 0x1E0F)) continue;
        lit = true;
        mixer.vertex_colours[c].rgb = round(saturate(light_channel(CHANNELS[c], raw[c], ambient[c], material[c],
                                                                   input.place, surface.rough).rgb) * 255);
    }
#endif
    for (uint r = 0; r < 4; ++r) {
        mixer.regs[r] = registers[r];
        mixer.sure_colours[r] = mixer.sure_alphas[r] = false;
    }
    STAGES

    // The last stage's own output is what is drawn, whichever register it wrote.
    Stage last = LAST_STAGE;
    uint colour_at = last.colour >> 22 & 3, alpha_at = last.alpha >> 22 & 3;
    float4 result = float4(low_bits(mixer.regs[colour_at].rgb, mixer.sure_colours[colour_at]),
                           low_bits(mixer.regs[alpha_at].a, mixer.sure_alphas[alpha_at]));

    bool first = passes(result.a, ALPHA_TESTS & 7, alpha_test & 255);
    bool second = passes(result.a, ALPHA_TESTS >> 3 & 7, alpha_test >> 8 & 255);
    uint join = ALPHA_TESTS >> 6 & 3;
    bool visible = join == 0 ? first && second : join == 1 ? first || second
                 : join == 2 ? first != second : first == second;
    if (!visible) discard;
    float alpha = (fixed_alpha >= 0 ? fixed_alpha : result.a) / 255.0;
#ifdef ONLY_ALPHA  // nothing else is going to be written
    return float4(0, 0, 0, alpha);
#endif

    float3 colour = result.rgb / 255.0;
#ifdef RICH
    colour = enrich(colour, input, surface, lit);
#ifdef SKIN
    colour = dress(colour, input, surface, mixer);
#endif
#endif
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
#ifdef SOFT
    // In the last place for the textures there is how far everything solid is: see effects.hlsl. Past its end
    // it has zeros. When antialiasing makes the picture larger it has fewer pixels, so this goes little by
    // little from one to the next, or the edges of what is behind would have steps.
    float4 about = scales[7];  // from depth to distance, over how much it fades, and pixels for each of its own
    float2 spot = input.position.xy / about.w - 0.5;
    int3 corner = int3(floor(spot), 0);
    float4 behind = {textures[7].Load(corner).r, textures[7].Load(corner + int3(1, 0, 0)).r,
                     textures[7].Load(corner + int3(0, 1, 0)).r, textures[7].Load(corner + int3(1, 1, 0)).r};
    float4 fades = behind == 0 ? 1 : saturate((behind - about.y / (input.position.z + about.x)) * about.z);
    float2 part = spot - corner.xy;
    float fade = lerp(lerp(fades.x, fades.y, part.x), lerp(fades.z, fades.w, part.x), part.y);
    if (SOFT & 1) alpha *= fade;
    if (SOFT & 2) colour *= fade;
#endif
    return float4(colour, alpha);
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
