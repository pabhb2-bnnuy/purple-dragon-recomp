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
SamplerState shadow_sampler : register(s1, space2);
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

// The direction of the surface, and what a pixel more across and down is on it. Of the neighbours, it looks
// at those that are more likely to be on the same one.
float3 surface(int2 pixel, float3 here, out float3 across, out float3 down) {
    float3 left = here - place(pixel - int2(1, 0)), right = place(pixel + int2(1, 0)) - here;
    float3 above = here - place(pixel - int2(0, 1)), under = place(pixel + int2(0, 1)) - here;
    across = abs(left.z) < abs(right.z) ? left : right;
    down = abs(above.z) < abs(under.z) ? above : under;
    float3 normal = cross(across, down);
    return normalize(dot(normal, here) > 0 ? -normal : normal);
}

float shadow_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float3 here = place(pixel);
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float size = min(kRadius * reach / here.z, kLargestRadius * whole.y);
    if (size < 2) return 1;
    float3 across, down, normal = surface(pixel, here, across, down);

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

// ---- Soft edges for the shadows of things ----
// The game marks in the alpha of the picture how much darker each pixel has to be. We spread it over the
// surface where it falls, first across and then down.

static const float kSoftness = 2.5;  // in the game's units; a shadow goes from nothing to all in some 3 of these
static const float kLargestSoftness = 0.02;  // of the height of the picture
static const float kSameSurface = 15;  // what is higher over the surface than this is another one
static const int kSteps = 6;  // to each side

float soften(PixelInput input, bool is_across) {
    int2 pixel = int2(input.position.xy);
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float3 here = place(pixel), across, down, normal = surface(pixel, here, across, down);
    float spread = min(kSoftness / max(length(is_across ? across : down), 0.0001), kLargestSoftness * whole.y);
    float sum = 0, all = 0;
    for (int i = -kSteps; i <= kSteps; ++i) {
        float part = i * 2.5 / kSteps;
        float2 away = (is_across ? float2(1, 0) : float2(0, 1)) * part * spread;
        float height = abs(dot(place(pixel + int2(round(away))) - here, normal));
        float weight = i == 0 ? 1 : exp(-part * part / 2) * saturate(2 - 2 * height / kSameSurface);
        float2 uv = input.uv + away / whole;
        sum += weight * (is_across ? picture.SampleLevel(smooth_sampler, uv, 0).a
                                   : shadows.SampleLevel(shadow_sampler, uv, 0));
        all += weight;
    }
    return sum / all;
}

float soften_across_main(PixelInput input) : SV_Target0 { return soften(input, true); }
float soften_down_main(PixelInput input) : SV_Target0 { return 1 - soften(input, false); }

// ---- The glow ----
// The game blurs what shines with a few copies some pixels apart, in a tiny picture that it then makes as
// large as the screen: it has stripes and steps. Another blur, as wide as those pixels, takes them away.

Texture2D glow : register(t0, space2);
static const float kGlowSide = 128;  // of that picture, in pixels

float4 blur(PixelInput input, float2 direction) {
    float4 sum = 0;
    float all = 0;
    for (int i = -6; i <= 6; ++i) {
        float weight = exp(-i * i / 8.0);
        sum += weight * glow.SampleLevel(between, input.uv + direction * i / 2 / kGlowSide, 0);
        all += weight;
    }
    return sum / all;
}

float4 glow_across_main(PixelInput input) : SV_Target0 { return blur(input, float2(1, 0)); }
float4 glow_down_main(PixelInput input) : SV_Target0 { return blur(input, float2(0, 1)); }

// The game adds it twice. The picture has steps too, and a little noise hides them.
float4 glow_main(PixelInput input) : SV_Target0 {
    float noise = frac(52.9829189 * frac(dot(input.position.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    return float4(max(glow.SampleLevel(between, input.uv, 0).rgb * 2 + noise / 255, 0), 1);
}
