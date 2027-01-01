// What we add to how the game looks. It is worked out from how far each pixel of the scene is, with
// one number for each pixel of the window, even if antialiasing makes the picture larger.

cbuffer About : register(b0, space3) {
    float4 rays;     // from the place of a pixel to where it looks, one unit away: times x and y, plus z and w
    float slope;     // from depth to distance
    float offset;
    float reach;     // pixels that a unit takes, one unit away
    int times;       // pixels of the picture for each of these, across and down
    float fog_a;     // as in gx.hlsl
    float fog_b;
    float fog_c;
    uint fog;
};

struct PixelInput {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// ---- How far each pixel is ----

Texture2D<float> depths : register(t0, space2);
Texture2DMS<float> many_depths : register(t0, space2);  // with several samples for each pixel

// The farthest of the pixels that it stands for. This way nothing fades along the edges of what is in front.
#define FARTHEST(DEPTH) \
    int2 corner = int2(input.position.xy) * times; \
    float depth = 0; \
    for (int y = 0; y < times; ++y) { \
        for (int x = 0; x < times; ++x) depth = max(depth, DEPTH); \
    } \
    return offset / (depth + slope);

float distance_main(PixelInput input) : SV_Target0 { FARTHEST(depths.Load(int3(corner + int2(x, y), 0))) }
float many_distance_main(PixelInput input) : SV_Target0 { FARTHEST(many_depths.Load(corner + int2(x, y), 0)) }

// ---- Contact shadows ----
// How much of the light from around is covered by what is near. It looks at some places around each
// pixel, as in "Scalable Ambient Obscurance", by McGuire, Mara and Luebke (2012), and counts how high
// over the surface they are.

Texture2D<float> distances : register(t0, space2);
Texture2D<float> shadows : register(t1, space2);
Texture2D picture : register(t2, space2);
SamplerState smooth_sampler : register(s2, space2);

static const float kRadius = 80;         // in the game's units
static const float kLargestRadius = 0.167;  // of the height of the picture, for what is very near
static const float kStrength = 6;
// The ground is made of large triangles, with small steps between some of them. What is not higher over
// the surface than these does not count: for each unit away, and in units.
static const float kFlat = 0.2, kStep = 6;
static const int kPlaces = 12;

float3 place(int2 pixel) {
    float away = distances.Load(int3(pixel, 0));
    return float3((pixel + 0.5) * rays.xy + rays.zw, 1) * away;
}

float fogginess(float away) {
    if (fog == 0) return 0;
    float amount = saturate(fog_a / (fog_b - (offset / away - slope)) - fog_c);
    if (fog == 4) return 1 - exp2(-8 * amount);
    if (fog == 5) return 1 - exp2(-8 * amount * amount);
    if (fog == 6) return exp2(-8 * (1 - amount));
    if (fog == 7) return exp2(-8 * (1 - amount) * (1 - amount));
    return amount;
}

float shadow_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float3 here = place(pixel);
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float size = min(kRadius * reach / here.z, kLargestRadius * whole.y);
    if (size < 2) return 1;
    // The direction of the surface, from the neighbours that are more likely to be on it.
    float3 left = here - place(pixel - int2(1, 0)), right = place(pixel + int2(1, 0)) - here;
    float3 above = here - place(pixel - int2(0, 1)), under = place(pixel + int2(0, 1)) - here;
    float3 normal = cross(abs(left.z) < abs(right.z) ? left : right, abs(above.z) < abs(under.z) ? above : under);
    normal = normalize(dot(normal, here) > 0 ? -normal : normal);

    // Each of 4x4 pixels looks in other directions, and the next step puts them together.
    static const float kTurns[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    float turn = kTurns[(pixel.x & 3) + (pixel.y & 3) * 4] / 16;
    float radius = size * here.z / reach, sum = 0;
    for (int i = 0; i < kPlaces; ++i) {
        float part = (i + turn) / kPlaces, angle = 6.2831853 * (i * 0.381966 + turn);
        int2 other = pixel + int2(round(float2(cos(angle), sin(angle)) * max(part * size, 1.5)));
        float3 to = place(other) - here;
        float away = length(to);
        sum += saturate(1 - away / radius) * max((dot(to, normal) - kStep) / max(away, 0.01) - kFlat, 0);
    }
    float light = saturate(1 - kStrength * sum / kPlaces);
    return lerp(light, 1, fogginess(here.z));
}

// Joins what the pixels around have found, if they are on the same surface. What shines has no shadow.
float smooth_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float here = distances.Load(int3(pixel, 0)), sum = 0, all = 0;
    for (int y = -2; y < 2; ++y) {
        for (int x = -2; x < 2; ++x) {
            int3 other = int3(pixel + int2(x, y), 0);
            float weight = saturate(1 - abs(distances.Load(other) - here) * 4 / kRadius) + 0.0001;
            sum += shadows.Load(other) * weight;
            all += weight;
        }
    }
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    return lerp(sum / all, 1, smoothstep(0.7, 0.95, max(colour.r, max(colour.g, colour.b))));
}

// What is there is multiplied by this. The picture may have more pixels than the shadows, and with the
// nearest one the edges would have steps.
Texture2D<float> finished : register(t0, space2);
SamplerState between : register(s0, space2);

float4 shade_main(PixelInput input) : SV_Target0 {
    return float4(finished.SampleLevel(between, input.uv, 0).xxx, 1);
}
