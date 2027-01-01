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
    float4 sun;       // where it is, from the camera: to the right, up and ahead
    float4 sunlight;  // its colour, and the seconds of the game
    float2 focus;     // from how far to how far things are sharp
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

// Joins what the pixels around have found, if they are on the same surface.
float smooth_shadow(int2 pixel) {
    float here = distances.Load(int3(pixel, 0)), sum = 0, all = 0;
    for (int y = -2; y < 2; ++y) {
        for (int x = -2; x < 2; ++x) {
            int3 other = int3(pixel + int2(x, y), 0);
            float weight = saturate(1 - abs(distances.Load(other) - here) * 4 / kRadius) + 0.0001;
            sum += shadows.Load(other) * weight;
            all += weight;
        }
    }
    return sum / all;
}

// What shines has no shadow.
float smooth_main(PixelInput input) : SV_Target0 {
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    float most = max(colour.r, max(colour.g, colour.b));
    return lerp(smooth_shadow(int2(input.position.xy)), 1, smoothstep(0.7, 0.95, most));
}

// What is there is multiplied by this. The picture may have more pixels than the shadows, and with the
// nearest one the edges would have steps.
Texture2D<float> finished : register(t0, space2);
SamplerState between : register(s0, space2);

float4 shade_main(PixelInput input) : SV_Target0 {
    return float4(finished.SampleLevel(between, input.uv, 0).xxx, 1);
}

// ---- The shade of the sun ----
// What gives shade has been drawn as the sun sees it, in four maps: see SunMaps. The farther it is from where its
// shade falls, the softer the edges, as in "Percentage-Closer Soft Shadows", by Fernando (2005). The
// smallest things are missing in the maps, so it also looks for them in the picture, on the way to the sun.

cbuffer SunMaps : register(b1, space3) {
    float4 to_map[12];  // three rows for each
    float4 widths;      // how much of the world each takes
    float4 sunward;      // where it is, from the camera, and how deep the maps are
};
Texture2D<float> sun_map : register(t5, space2);

static const float kSunSize = 0.05;    // how much wider the edge is for each unit between both things
static const float kWidestEdge = 110;  // in the game's units
static const int kMapSide = 2048, kTaps = 12;

// Places inside a circle, the same distance from each other, turned by `turn`.
float2 in_circle(int i, int count, float turn) {
    float angle = 6.2831853 * (i * 0.381966 + turn);
    return float2(cos(angle), sin(angle)) * sqrt((i + 0.5) / count);
}

float map_at(int map, float2 spot) {
    int2 corner = int2(map & 1, map >> 1) * kMapSide;
    return sun_map.Load(int3(corner + clamp(int2(spot * kMapSide), 0, kMapSide - 1), 0));
}

// How much sun gets to a place, from 0 to 1.
float sun_at(float3 here, float3 normal, float turn) {
    float facing = saturate(dot(normal, sunward.xyz));
    for (int map = 0; map < 4; ++map) {
        float pixel = widths[map] / kMapSide;
        float4 from = float4(here + normal * pixel * (1.5 + 2 * (1 - facing)), 1);  // or it would shade itself
        float3 on_map = float3(dot(to_map[map * 3], from), dot(to_map[map * 3 + 1], from),
                               dot(to_map[map * 3 + 2], from));
        float margin = 2 * kWidestEdge / widths[map];
        if (max(abs(on_map.x), abs(on_map.y)) > 1 - min(margin, 0.2)) continue;
        float2 spot = on_map.xy * float2(0.5, -0.5) + 0.5;
        float bias = pixel * 1.5 / sunward.w;

        // First, how far over it what covers the sun is.
        float widest = max(kWidestEdge, pixel * 2) / widths[map], over = 0, found = 0;
        for (int i = 0; i < kTaps; ++i) {
            float2 away = in_circle(i, kTaps, turn) * widest;
            float gap = on_map.z - map_at(map, spot + away);
            if (gap < bias + length(away) * widths[map] / sunward.w * 0.8) continue;
            over += gap;
            ++found;
        }
        if (found == 0) return 1;
        float edge = clamp(over / found * sunward.w * kSunSize, pixel * 1.5, kWidestEdge) / widths[map];
        float sun = 0;
        for (int n = 0; n < kTaps; ++n) {
            float2 away = in_circle(n, kTaps, turn + 0.5) * edge;
            float gap = on_map.z - map_at(map, spot + away);
            sun += gap < bias + length(away) * widths[map] / sunward.w * 0.8;
        }
        // What is under something very high, as a roof or a cliff, was already painted dark.
        float weaker = 0.5 * smoothstep(800, 3500, over / found * sunward.w);
        return lerp(sun / kTaps, 1, max(weaker, map == 3 ? smoothstep(0.7, 1, here.z / 15000) : 0));
    }
    return 1;
}

// Whether something small that is in the picture covers the sun.
float small_shade(float3 here, float3 normal, float turn) {
    static const int kSteps = 10;
    float longest = 12 + here.z * 0.03;
    float3 from = here + normal * (0.5 + here.z * 0.002);
    float2 size;
    distances.GetDimensions(size.x, size.y);
    for (int i = 0; i < kSteps; ++i) {
        float3 to = from + sunward.xyz * longest * (i + turn + 0.2) / kSteps;
        int2 pixel = int2((to.xy / to.z - rays.zw) / rays.xy);
        if (any(pixel < 0) || any(pixel >= int2(size))) break;
        float gap = to.z - distances.Load(int3(pixel, 0));
        if (gap > 1 + here.z * 0.002 && gap < longest) return 0.4 + 0.6 * saturate((i + turn) / kSteps * 2 - 1);
    }
    return 1;
}

float sunlight_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float3 here = place(pixel);
    if (here.z > 15000) return 1;
    static const float kTurns[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    float turn = kTurns[(pixel.x & 3) + (pixel.y & 3) * 4] / 16;
    float3 across, down, normal = surface(pixel, here, across, down);
    float sun = min(sun_at(here, normal, turn), small_shade(here, normal, turn));
    // What looks away from the sun was already painted dark.
    sun = lerp(1, sun, smoothstep(-0.1, 0.25, dot(normal, sunward.xyz)));
    return lerp(sun, 1, fogginess(here.z));
}

// Joins what 4x4 pixels have found, if they are on the same surface.
float smooth_sunlight_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float here = distances.Load(int3(pixel, 0)), sum = 0, all = 0;
    for (int y = -2; y < 2; ++y) {
        for (int x = -2; x < 2; ++x) {
            int3 other = int3(pixel + int2(x, y), 0);
            float weight = saturate(1 - abs(distances.Load(other) - here) / (4 + here * 0.02)) + 0.0001;
            sum += shadows.Load(other) * weight;
            all += weight;
        }
    }
    return sum / all;
}

// The picture is multiplied by this. The sky still lights the shade, so it is a little blue. What was painted
// dark, which may be the same shade, gets less of it, and what shines gets none.
float4 tint_main(PixelInput input) : SV_Target0 {
    static const float3 kShade = float3(0.52, 0.56, 0.68);
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    float brightest = max(colour.r, max(colour.g, colour.b));
    float sun = shadows.SampleLevel(smooth_sampler, input.uv, 0);
    float amount = (1 - sun) * smoothstep(0.02, 0.35, brightest) * (1 - smoothstep(0.8, 1, brightest));
    return float4(lerp(1, kShade, amount), 1);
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

// ---- The rays of the sun ----
// The air shines between us and what is far, unless something covers the sun. From each pixel, it looks
// at the picture on the way to the sun: where there is sky, the light gets through. It does it with half
// as many pixels across and down, and in two steps, as if it looked at 24 times 8 places.

Texture2D rays_so_far : register(t3, space2);
SamplerState rays_sampler : register(s3, space2);

static const float kRays = 2.6;       // how much light there is
static const float kOnSky = 0.4;      // how much of it over the sky, which has light painted already
static const float kMostLight = 0.7;  // so what is behind them can always be seen
static const float kOwnColour = 0.6;  // how much of their colour is the sun's, and not the sky's
static const float kUneven = 0.8;     // from 0, all the same, to 1
static const float kRayLength = 1.1;  // of the height of the picture
static const int kFarSteps = 24, kNearSteps = 8;

float3 looks_to(float2 uv) {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    return normalize(float3(uv * whole * rays.xy + rays.zw, 1));
}

// The sky, with its own colours, and nothing where there is something else.
float4 sky_main(PixelInput input) : SV_Target0 {
    int2 corner = int2(input.position.xy) * 2;
    float farthest = offset / (1 + slope), sky = 0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) sky += distances.Load(int3(corner + int2(x, y), 0)) > farthest * 0.5 ? 0.25 : 0;
    }
    float near_sun = saturate(dot(looks_to(input.uv), sun.xyz));
    return float4(picture.SampleLevel(smooth_sampler, input.uv, 0).rgb * sky * (0.35 + pow(near_sun, 8)), 1);
}

// How far the sun is in the picture, or out of it, in heights of the picture.
float2 to_sun(float2 uv) {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    return ((sun.xy / max(sun.z, 0.01) - rays.zw) / rays.xy / whole - uv) * float2(whole.x / whole.y, 1);
}

// As much of that as it looks at, without going out of the picture.
float2 way_to_sun(float2 uv) {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float2 way = to_sun(uv);
    way *= min(1, kRayLength / max(length(way), 0.0001)) / float2(whole.x / whole.y, 1);
    float2 room = lerp(uv, 1 - uv, step(0, way)) / max(abs(way), 0.0001);
    return way * min(1, min(room.x, room.y));
}

float4 far_rays_main(PixelInput input) : SV_Target0 {
    float2 way = way_to_sun(input.uv);
    float3 sum = 0;
    float all = 0;
    for (int i = 0; i < kFarSteps; ++i) {
        float part = (i + 0.5) / kFarSteps, weight = 0.3 + part;
        sum += rays_so_far.SampleLevel(rays_sampler, input.uv + way * part, 0).rgb * weight;
        all += weight;
    }
    return float4(sum / all, 1);
}

float4 near_rays_main(PixelInput input) : SV_Target0 {
    float2 way = way_to_sun(input.uv) / kFarSteps;
    float3 sum = 0;
    for (int i = 0; i < kNearSteps; ++i) {
        sum += rays_so_far.SampleLevel(rays_sampler, input.uv + way * ((i + 0.5) / kNearSteps - 0.5), 0).rgb;
    }
    return float4(sum / kNearSteps, 1);
}

// Goes up and down `count` times in a turn, and ends as it began.
float wave(float turn, float count, float moved) {
    float at = frac(turn) * count + moved;
    float2 ends = floor(at) + float2(0, 1);
    ends = frac(sin(ends - floor((ends + 0.5) / count) * count + count) * 43758.5453);
    return lerp(ends.x, ends.y, smoothstep(0, 1, frac(at)));
}

// The air is not the same everywhere, so some rays have more light than others. They move very slowly.
float uneven(float2 uv) {
    float2 way = to_sun(uv);
    float turn = atan2(way.x, -way.y) / 6.2831853, time = sunlight.w;
    float much = wave(turn, 57, time * 0.13) * 0.5 + wave(turn, 145, -time * 0.21) * 0.3 +
                 wave(turn, 320, time * 0.3) * 0.2;
    return lerp(1, smoothstep(0.25, 0.8, much) * 1.6 + 0.2, kUneven * saturate(length(way) * 5));
}

float4 rays_main(PixelInput input) : SV_Target0 {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    // More towards the sun, and less over what is near, as there is less air before it.
    float near_sun = saturate(dot(looks_to(input.uv), sun.xyz));
    float amount = (0.15 + 0.85 * near_sun * near_sun * near_sun) * smoothstep(0, 0.35, sun.z);
    float away = distances.Load(int3(input.uv * whole, 0));
    amount *= away > offset / (1 + slope) * 0.5 ? kOnSky : lerp(0.3, 1, saturate(away / 4000));
    float noise = frac(52.9829189 * frac(dot(input.position.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    float3 light = rays_so_far.SampleLevel(rays_sampler, input.uv, 0).rgb;
    float most = max(light.r, max(light.g, light.b));
    light = lerp(light, most, kOwnColour) * sqrt(most);  // so the rays stand out more from what is between them
    light *= sunlight.rgb * amount * kRays * uneven(input.uv);
    light = kMostLight * (1 - exp(-light / kMostLight));
    return float4(saturate(light + noise / 255), 1);
}

// ---- The air ----
// There is a little mist, more near the ground, that moves slowly. The sun lights it up where nothing covers it,
// and so the shade of things is seen in the air: it follows the way from the camera to each pixel and asks the
// maps of the sun. What the other lights give on that way has an exact answer, with no steps. It is done with
// half as many pixels across and down.

cbuffer AirLights : register(b2, space3) {
    float4 world[4];  // the camera's right, up and ahead, and where it is
    struct { float4 place, colour; } lamps[16];
    uint lamp_count;
    float has_sun;
    float4 own_light;
};

static const float kAirEnd = 7000;     // there is no more air than this
static const int kAirSteps = 20;
static const float kSunInAir = 2.6;
static const float kOwnLight = 0.9;    // of the mist, with the colour of the far fog of the level
static const float kLampsInAir = 0.2;
static const float kMostInAir = 0.5;   // and what is behind can always be seen

float cell(float3 at) { return frac(sin(dot(at, float3(127.1, 311.7, 74.7))) * 43758.5453); }

// Soft noise, from 0 to 1.
float cloud(float3 at) {
    float3 low = floor(at), part = smoothstep(0, 1, at - low);
    float2 o = float2(0, 1);
    float4 near_four = lerp(float4(cell(low), cell(low + o.xyx), cell(low + o.xxy), cell(low + o.xyy)),
                            float4(cell(low + o.yxx), cell(low + o.yyx), cell(low + o.yxy), cell(low + o.yyy)), part.x);
    float2 two = lerp(near_four.xz, near_four.yw, part.y);
    return lerp(two.x, two.y, part.z);
}

// How much mist there is in a place, around 1.
float mist_at(float3 here) {
    float3 spot = world[0].xyz * here.x + world[1].xyz * here.y + world[2].xyz * here.z;
    float low = 0.25 + exp(-max(spot.y + 250, 0) / 350);  // thick near the ground, and a little above
    spot = (spot + world[3].xyz) / 420 + float3(1, 0.15, 0.6) * sunlight.w * 0.05;
    return low * (0.1 + 1.8 * smoothstep(0.3, 0.72, cloud(spot) * 0.7 + cloud(spot * 2.7) * 0.3));
}

float4 mist_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float3 to = place(pixel * 2);
    float length_of_one = length(float3(to.xy / to.z, 1)), end = min(to.z, kAirEnd) * length_of_one;
    float3 way = to / to.z / length_of_one;
    static const float kTurns[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    float turn = (kTurns[(pixel.x & 3) + (pixel.y & 3) * 4] + 0.5) / 16;

    float3 light = 0;
    {
        float sum = 0, all_mist = 0, before = 0;
        for (int i = 0; i < kAirSteps; ++i) {
            float part = (i + 1.0) / kAirSteps, next = end * part * part;  // shorter steps near the camera
            float3 here = way * lerp(before, next, turn);
            float mist = (next - before) * mist_at(here), sun = has_sun;
            for (int map = 0; map < 4 && sun > 0; ++map) {
                float3 on_map = float3(dot(to_map[map * 3], float4(here, 1)), dot(to_map[map * 3 + 1], float4(here, 1)),
                                       dot(to_map[map * 3 + 2], float4(here, 1)));
                if (max(abs(on_map.x), abs(on_map.y)) > 0.98) continue;
                sun = on_map.z < map_at(map, on_map.xy * float2(0.5, -0.5) + 0.5) + 2 / sunward.w;
                break;
            }
            all_mist += mist;
            sum += mist * sun;
            before = next;
        }
        // More light comes from near the sun.
        float facing = dot(way, sun.xyz), narrow = 0.55;
        float shine = 0.25 + 0.75 * (1 - narrow * narrow) / pow(1 + narrow * narrow - 2 * narrow * facing, 1.5) / 3;
        float3 vivid = saturate(lerp(dot(own_light.rgb, 1 / 3.0), own_light.rgb, 1.8));
        light = sunlight.rgb * (1 - exp(-sum / kAirEnd * kSunInAir * shine)) +
                vivid * (1 - exp(-all_mist / kAirEnd * kOwnLight)) * 0.5;
    }
    for (uint n = 0; n < lamp_count; ++n) {
        float3 lamp = lamps[n].place.xyz;
        float reach = lamps[n].place.w, along = clamp(dot(lamp, way), 0, end);
        float aside = length(lamp - way * along);
        if (aside >= reach) continue;
        // All the light from one end to the other, if it fades with the square of the distance.
        float middle = dot(lamp, way), core = max(aside, reach * 0.14);
        float all = (atan((end - middle) / core) + atan(middle / core)) / core * reach * 0.1;
        float fade = 1 - aside / reach;
        light += lamps[n].colour.rgb * all * fade * fade * kLampsInAir * (0.4 + 0.6 * mist_at(way * along));
    }
    return float4(light, 1);
}

// Joins what 4x4 pixels have found, if they are as far.
float4 smooth_mist_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float here = min(distances.Load(int3(pixel * 2, 0)), kAirEnd), all = 0;
    float3 sum = 0;
    for (int y = -2; y < 2; ++y) {
        for (int x = -2; x < 2; ++x) {
            int2 other = pixel + int2(x, y);
            float away = min(distances.Load(int3(other * 2, 0)), kAirEnd);
            float weight = saturate(1 - abs(away - here) / (40 + here * 0.15)) + 0.0001;
            sum += rays_so_far.Load(int3(other, 0)).rgb * weight;
            all += weight;
        }
    }
    return float4(sum / all, 1);
}

// Of the four nearest ones, it takes more from those that are as far as the pixel.
float4 air_main(PixelInput input) : SV_Target0 {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float here = min(distances.Load(int3(input.uv * whole, 0)), kAirEnd), all = 0;
    float2 spot = input.uv * whole / 2 - 0.5;
    int2 corner = int2(floor(spot));
    float2 part = spot - corner;
    float3 sum = 0;
    for (int i = 0; i < 4; ++i) {
        int2 other = corner + int2(i & 1, i >> 1);
        float away = min(distances.Load(int3(other * 2, 0)), kAirEnd);
        float2 near = lerp(1 - part, part, float2(i & 1, i >> 1));
        float weight = (near.x * near.y + 0.001) * (saturate(1 - abs(away - here) / (40 + here * 0.15)) + 0.001);
        sum += rays_so_far.Load(int3(max(other, 0), 0)).rgb * weight;
        all += weight;
    }
    float noise = frac(52.9829189 * frac(dot(input.position.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    float3 light = sum / all;
    float most = max(light.r, max(light.g, light.b));
    return float4(saturate(light / (1 + most / kMostInAir) + noise / 255), 1);
}

// ---- The ground that remembers ----
// A map of the ground around the camera, seen from above: how deep the snow is trodden, how high the ground is
// there, and how high and how fast the waves of the water are.

cbuffer Ground : register(b1, space3) {
    float2 map_corner;  // in the world
    float map_size, map_seconds;
    int2 map_moved;  // pixels since the last time
    float map_fills, map_water;
};

cbuffer Touches : register(b2, space3) {
    float4 touch_world[4];  // the camera's right, up and ahead, and where it is
    float4 touch_light;
    struct { float4 place, what; } touches[32];
    uint touch_count;
};

static const float kNoGround = -60000;
static const float kWaveSpeed = 130;  // units in a second
static const float kSnowDepth = 13;   // units

float4 old_ground(int2 at, int across) {
    return any(at < 0) || any(at >= across) ? float4(0, kNoGround, 0, 0) : picture.Load(int3(at, 0));
}

float4 ground_main(PixelInput input) : SV_Target0 {
    int across;
    picture.GetDimensions(across, across);
    int2 pixel = int2(input.position.xy), old = pixel + map_moved;
    float4 here = old_ground(old, across);
    float size = map_size / across;
    float around = old_ground(old + int2(1, 0), across).b + old_ground(old - int2(1, 0), across).b +
                   old_ground(old + int2(0, 1), across).b + old_ground(old - int2(0, 1), across).b;
    here.a += (around - 4 * here.b) * (kWaveSpeed * kWaveSpeed / size / size) * map_seconds;
    here.a *= exp(-map_seconds * 1.1);
    here.b = clamp((here.b + here.a * map_seconds) * exp(-map_seconds * 0.5), -12, 12);
    here.r = sign(here.r) * max(abs(here.r) - map_fills, 0);

    float2 spot = map_corner + input.position.xy * size;
    float crumbs = frac(sin(dot(floor(spot / 3), float2(12.9898, 78.233))) * 43758.5453) - 0.5;
    float lumps = cloud(float3(spot / 17, 0)) - 0.5 + (cloud(float3(spot / 7, 9)) - 0.5) * 0.6;
    for (uint i = 0; i < touch_count; ++i) {
        float away = length(spot - touches[i].place.xz) / touches[i].place.w;
        float dent = touches[i].what.x, wave = touches[i].what.y;
        if (away < 1.7 && dent > 0) {
            if (abs(here.g - touches[i].place.y) > 60) here.r = 0;  // that was another floor
            away += lumps * 0.5;
            float trodden = dent * (1 - smoothstep(0.55, 1.05, away + crumbs * 0.12)) * (1 + lumps * 0.5);
            float pushed = -0.28 * dent * smoothstep(0.95, 1.2, away) * (1 - smoothstep(1.2, 1.65, away));
            if (trodden > max(here.r, 0)) here.r = trodden;
            else if (here.r <= 0) here.r = min(here.r, pushed * (1 + lumps) + crumbs * 0.08 * dent);
            here.g = touches[i].place.y;
        }
        here.a -= wave * exp(-away * away * 2) * 1800 * map_seconds;
    }
    return here;
}

float3 in_world(float3 seen) {
    return touch_world[0].xyz * seen.x + touch_world[1].xyz * seen.y + touch_world[2].xyz * seen.z;
}

// What has been looked up in the map, smoother than it is.
float4 ground_at(float2 uv, float2 across) {
    float2 spot = uv * across - 0.5, low = floor(spot), part = spot - low;
    return picture.SampleLevel(smooth_sampler, (low + part * part * (3 - 2 * part) + 0.5) / across, 0);
}

// How much lighter or darker a slope is than flat ground.
float slope_light(float2 rises) {
    float3 light = normalize(touch_light.xyz);
    return max(dot(normalize(float3(-rises.x, 1, -rises.y)), light), 0) / light.y;
}

// Makes the picture up to twice as bright, where a half leaves it as it was.
float4 tracks_main(PixelInput input) : SV_Target0 {
    float2 whole, across;
    distances.GetDimensions(whole.x, whole.y);
    picture.GetDimensions(across.x, across.y);
    float3 seen = place(int2(input.uv * whole)), way = in_world(seen), here = way + touch_world[3].xyz;
    float2 uv = (here.xz - map_corner) / map_size;
    if (any(uv < 0.002) || any(uv > 0.998) || seen.z > offset / (1 + slope) * 0.5) discard;
    float4 ground = picture.SampleLevel(smooth_sampler, uv, 0);
    // Not the legs and the tail of who walks there: they are higher, or do not look up.
    float3 a, b, normal = in_world(surface(int2(input.uv * whole), seen, a, b));
    float snow = smoothstep(26, 12, here.y - ground.g) * smoothstep(0.35, 0.6, normal.y);
    if (ground.g - here.y > 45 || snow <= 0) discard;
    // The snow is under what we see: go down along the way we look until we find it.
    float2 along = way.xz / max(-way.y, length(way) * 0.25) * kSnowDepth / map_size;
    float deep = 0;
    for (int i = 0; i < 6; ++i) deep = lerp(deep, max(ground_at(uv + along * deep, across).r, 0), 0.6);
    uv += along * deep;
    float one = 1.2 / across.x, far = 2 * 1.2 * map_size / across.x;
    float2 rises = float2(ground_at(uv - float2(one, 0), across).r - ground_at(uv + float2(one, 0), across).r,
                          ground_at(uv - float2(0, one), across).r - ground_at(uv + float2(0, one), across).r);
    if (deep < 0.004 && all(abs(rises) < 0.004)) discard;
    float light = clamp(slope_light(rises * kSnowDepth / far), 0.35, 1.5);
    float3 tint = lerp(1, float3(0.72, 0.79, 0.93), saturate(deep) * 0.8) * light;
    tint = lerp(1, tint, snow * (1 - fogginess(seen.z)));
    return float4(saturate(tint * 0.5), 1);
}

// The water is as high everywhere, so this finds where we look at it, even if the picture only has its bottom.
float4 waves_main(PixelInput input) : SV_Target0 {
    float2 whole, across;
    distances.GetDimensions(whole.x, whole.y);
    picture.GetDimensions(across.x, across.y);
    float3 seen = place(int2(input.uv * whole)), way = in_world(seen);
    float part = (map_water - touch_world[3].y) / way.y;
    // What is drawn may be somewhat higher than the water in which things get wet.
    if (part < 0 || way.y + touch_world[3].y > map_water + 20) discard;
    part = min(part, 1);
    float2 uv = (touch_world[3].xz + way.xz * part - map_corner) / map_size;
    if (any(uv < 0.002) || any(uv > 0.998)) discard;
    float one = 1.5 / across.x, far = 2 * 1.5 * map_size / across.x;
    float2 rises = float2(ground_at(uv + float2(one, 0), across).b - ground_at(uv - float2(one, 0), across).b,
                          ground_at(uv + float2(0, one), across).b - ground_at(uv - float2(0, one), across).b) / far;
    if (all(abs(rises) < 0.0008)) discard;
    rises *= 22 / (1 + 32 * length(rises));  // so that the last rings are seen, and the first are not too much
    float3 light = normalize(touch_light.xyz), look = normalize(way), faces = normalize(float3(-rises.x, 1, -rises.y));
    float shine = pow(saturate(dot(reflect(look, faces), light)), 40) * saturate(length(rises) * 4);
    float bright = clamp(1 + (slope_light(rises) - 1) * 0.9, 0.55, 1.6) + shine * 0.7;
    return float4(saturate(lerp(bright, 1, fogginess(seen.z * part)) * 0.5).xxx, 1);
}

// ---- Light that bounces ----
// What shines in the picture lights up what is near it with its colour. Each pixel looks at some places
// around, at any distance, and adds the light that comes to its surface from them. It is done with half as
// many pixels across and down. For the far ones it reads a smaller copy of the picture, so nothing flickers.

static const float kBounce = 150;        // how much light there is
static const float kMostBounce = 0.4;     // it gets closer and closer to this
static const float kBounceRadius = 900;    // in the game's units
static const float kLargestBounce = 0.45;  // of the height of the picture
static const int kBounces = 16;

// From 0 to 1: only what is bright and has a strong colour shines.
float shining(float3 colour) {
    float most = max(colour.r, max(colour.g, colour.b)), least = min(colour.r, min(colour.g, colour.b));
    return smoothstep(0.2, 0.55, most - least) * smoothstep(0.3, 0.8, most);
}

// The light of each thing. Not the sky.
float4 lit_main(PixelInput input) : SV_Target0 {
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    float away = distances.Load(int3(int2(input.position.xy) * 2, 0));
    float3 light = colour * shining(colour);
    return float4(away > offset / (1 + slope) * 0.5 ? 0 : light, 1);
}

float4 shrink_main(PixelInput input) : SV_Target0 {
    float2 whole;
    rays_so_far.GetDimensions(whole.x, whole.y);
    float3 sum = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            sum += rays_so_far.SampleLevel(rays_sampler, input.uv + (float2(x, y) - 1.5) * 2 / whole, 0).rgb;
        }
    }
    return float4(sum / 16, 1);
}

float4 gather_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy) * 2;
    float3 here = place(pixel);
    if (here.z > offset / (1 + slope) * 0.5) return 0;
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float size = min(kBounceRadius * reach / here.z, kLargestBounce * whole.y), radius = size * here.z / reach;
    float3 across, down, normal = surface(pixel, here, across, down);

    static const float kTurns[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    int2 small = int2(input.position.xy);
    float turn = (kTurns[(small.x & 3) + (small.y & 3) * 4] + 0.5) / 16;
    float3 sum = 0;
    for (int i = 0; i < kBounces; ++i) {
        float part = (i + turn) / kBounces, angle = 6.2831853 * (i * 0.381966 + turn);
        float2 uv = input.uv + float2(cos(angle), sin(angle)) * part * size / whole;
        if (any(uv != saturate(uv))) continue;
        float3 to = place(int2(uv * whole)) - here;
        float away = max(length(to), 1);
        // The places are all at the same distance from the next, so each farther one stands for more light,
        // and that is as much as what is lost on the way.
        float faces = saturate(dot(to, normal) / away * 0.7 + 0.3);  // some comes from the sides, as air shines too
        float fades = saturate(1 - away / radius / 1.2);
        float near = part * size * here.z / reach / away;  // less if it is much nearer or farther from us
        float3 light = lerp(rays_so_far.SampleLevel(rays_sampler, uv, 0).rgb,
                            picture.SampleLevel(smooth_sampler, uv, 0).rgb, saturate(part * size / 60));
        sum += light * faces * fades * near;
    }
    return float4(sum / kBounces * (1 - fogginess(here.z)), 1);
}

// Joins what 4x4 pixels have found, if they are on the same surface.
float4 spread_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float here = distances.Load(int3(pixel * 2, 0)), all = 0;
    float3 sum = 0;
    for (int y = -2; y < 2; ++y) {
        for (int x = -2; x < 2; ++x) {
            int2 other = pixel + int2(x, y);
            float weight = saturate(1 - abs(distances.Load(int3(other * 2, 0)) - here) * 20 / here) + 0.0001;
            sum += rays_so_far.Load(int3(other, 0)).rgb * weight;
            all += weight;
        }
    }
    return float4(sum / all, 1);
}

// What is there takes the light as it takes any other: a red stone stays red.
float4 bounce_main(PixelInput input) : SV_Target0 {
    float2 whole, half_whole;
    distances.GetDimensions(whole.x, whole.y);
    rays_so_far.GetDimensions(half_whole.x, half_whole.y);
    float here = distances.Load(int3(input.uv * whole, 0)), all = 0;
    float2 at = input.uv * half_whole - 0.5, part = frac(at);
    float3 light = 0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            int2 other = int2(floor(at)) + int2(x, y);
            float weight = (x ? part.x : 1 - part.x) * (y ? part.y : 1 - part.y) *
                           saturate(1 - abs(distances.Load(int3(other * 2, 0)) - here) * 20 / here) + 0.0001;
            light += rays_so_far.Load(int3(other, 0)).rgb * weight;
            all += weight;
        }
    }
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    float grey = dot(colour, float3(0.3, 0.59, 0.11));
    light = light / all * kBounce * lerp(0.3, colour / (grey + 0.25), 0.6) * (1 - shining(colour)) * (1 - grey);
    if (max(light.r, max(light.g, light.b)) < 0.002) discard;
    float noise = frac(52.9829189 * frac(dot(input.position.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    return float4(saturate(kMostBounce * (1 - exp(-light / kMostBounce)) + noise / 255), 1);
}

// ---- Light that goes everywhere ----
// Better contact shadows and bounced light, which know how much of what is around covers each place. It looks along
// some lines on the picture, and divides the half circle over the surface into 32 parts. Each thing that it finds
// covers some, from its front to its back: it is not taken for a wall without end. What is covered gets no light from
// the sky, and takes the one of what covers it. It is "Screen Space Indirect Lighting with Visibility Bitmask", by
// Therrien, Levesque and Gilet (2023).

static const float kDeepRadius = 230;       // in the game's units, for the shadows
static const float kDeepBounceRadius = 1100;  // and for the light
static const int kSlices = 2;
static const float kHalfTurn = 3.14159265;

Texture2D facings : register(t1, space2);  // where the surfaces look, for each 2x2 pixels

float turn_of(int2 pixel) {
    static const float kTurns[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return (kTurns[(pixel.x & 3) + (pixel.y & 3) * 4] + 0.5) / 16;
}

// A line on the picture, and the half circle over the surface that is there.
struct Slice {
    float2 way;  // of the line, in pixels
    float3 eye;  // towards the camera
    float tilt;  // from the eye to where the surface looks
    float weight;
};

Slice make_slice(float angle, float3 here, float3 normal) {
    Slice slice;
    slice.way = float2(cos(angle), sin(angle));
    slice.eye = -normalize(here);
    float3 along = float3(slice.way.x, -slice.way.y, 0), axis = normalize(cross(along, slice.eye));
    float3 flat = normal - axis * dot(normal, axis);
    slice.weight = length(flat);
    float3 beside = along - slice.eye * dot(along, slice.eye);
    slice.tilt = (dot(beside, flat) < 0 ? -1 : 1) * acos(clamp(dot(flat, slice.eye) / max(slice.weight, 0.001), -1, 1));
    return slice;
}

// Which parts something covers. Those near the surface are wider, because light from there counts less.
uint covered(Slice slice, float side, float3 to, float thick) {
    float front = acos(clamp(dot(normalize(to), slice.eye), -1, 1));
    float back = acos(clamp(dot(normalize(to - slice.eye * thick), slice.eye), -1, 1));
    float2 ends = clamp(side * float2(front, back) - slice.tilt, -kHalfTurn / 2, kHalfTurn / 2);
    ends = sin(ends) * 0.5 + 0.5;
    int first = int(min(ends.x, ends.y) * 32 + 0.5), count = int(max(ends.x, ends.y) * 32 + 0.5) - first;
    if (count <= 0) return 0;
    return (count >= 32 ? 0xFFFFFFFF : (1u << count) - 1) << first;
}

float deep_shadow_main(PixelInput input) : SV_Target0 {
    static const int kSteps = 6;
    int2 pixel = int2(input.position.xy);
    float3 here = place(pixel);
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float size = min(kDeepRadius * reach / here.z, 0.25 * whole.y);
    if (size < 2 || here.z > offset / (1 + slope) * 0.5) return 1;
    float3 normal = normalize(facings.SampleLevel(shadow_sampler, input.uv, 0).xyz);
    float turn = turn_of(pixel), open = 0, all = 0;
    for (int i = 0; i < kSlices; ++i) {
        Slice slice = make_slice((i + turn) * kHalfTurn / kSlices, here, normal);
        uint parts = 0;
        for (int n = 0; n < kSteps * 2; ++n) {
            float side = n & 1 ? -1 : 1, part = (n / 2 + frac(turn * 7 + i * 0.5)) / kSteps;
            float2 other = pixel + 0.5 + slice.way * side * max(part * part * size, 1.5);
            if (any(other < 0) || any(other >= whole)) continue;
            float3 to = place(int2(other)) - here;
            float away = length(to);
            if (away > kDeepRadius * 1.5) continue;
            // The ground has small steps and corners between its triangles.
            to -= normal * (1.5 + away * 0.12);
            parts |= covered(slice, side, to, 25 + away * 0.3);
        }
        open += (1 - countbits(parts) / 32.0) * slice.weight;
        all += slice.weight;
    }
    float light = open / max(all, 0.001);
    light = saturate(light * 1.08);
    return lerp(lerp(light, light * light, 0.5), 1, fogginess(here.z));
}

// The orange rocks of the volcano do not shine, although they have a lot of red. But light goes many times from one
// side to the other of a hole that is bright, so it is less dark. The numbers are from "Practical Realtime Strategies
// for Accurate Indirect Occlusion", by Jimenez, Wu, Pesce and Jarabo (2016).
float deep_smooth_main(PixelInput input) : SV_Target0 {
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    float grey = dot(colour, float3(0.3, 0.59, 0.11)), bright = max(grey, max(colour.r, max(colour.g, colour.b)) * 0.8);
    float open = smooth_shadow(int2(input.position.xy));
    float a = 2.0404 * bright - 0.3324, b = -4.7951 * bright + 0.6417, c = 2.7552 * bright + 0.6903;
    return lerp(max(open, ((open * a + b) * open + c) * open), 1, smoothstep(0.7, 0.95, grey));
}

// The light of each thing, added as light is, and not as screens show it. What shines has its own way, above.
float4 deep_lit_main(PixelInput input) : SV_Target0 {
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    float away = distances.Load(int3(int2(input.position.xy) * 2, 0));
    float3 light = colour * colour;
    return float4(away > offset / (1 + slope) * 0.5 ? 0 : light, 1);
}

float4 facing_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy) * 2;
    float3 across, down;
    return float4(surface(pixel, place(pixel), across, down), 1);
}

// The game's rocks have few and large triangles. If each had its own shadow they would be seen, so this gives a place
// the direction of all that is around it, as if it was round. What makes a real corner stays apart.
float4 round_facing_main(PixelInput input) : SV_Target0 {
    static const int kAround = 16;
    int2 small = int2(input.position.xy);
    float here = distances.Load(int3(small * 2, 0));
    float3 normal = facings.Load(int3(small, 0)).xyz, sum = normal;
    float size = clamp(70 * reach / here / 2, 2, 60), turn = turn_of(small);
    for (int i = 0; i < kAround; ++i) {
        int2 other = small + int2(round(in_circle(i, kAround, turn) * size));
        float3 found = facings.Load(int3(other, 0)).xyz;
        float away = abs(distances.Load(int3(other * 2, 0)) - here);
        sum += found * saturate(1 - away / 140) * smoothstep(0.3, 0.8, dot(found, normal));
    }
    return float4(normalize(sum), 1);
}

Texture2D shine_lights : register(t6, space2);  // what spread_main found

float4 deep_gather_main(PixelInput input) : SV_Target0 {
    static const int kSteps = 8;
    int2 small = int2(input.position.xy), pixel = small * 2;
    float3 here = place(pixel);
    if (here.z > offset / (1 + slope) * 0.5) return 0;
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float size = min(kDeepBounceRadius * reach / here.z, 0.5 * whole.y);
    float3 normal = facings.Load(int3(small, 0)).xyz, sum = 0;
    float turn = turn_of(small), all = 0;
    for (int i = 0; i < kSlices; ++i) {
        Slice slice = make_slice((i + turn) * kHalfTurn / kSlices, here, normal);
        uint parts = 0;
        for (int n = 0; n < kSteps * 2; ++n) {
            float side = n & 1 ? -1 : 1, part = (n / 2 + frac(turn * 7 + i * 0.5)) / kSteps;
            part = max(part * part, 3 / size);
            float2 uv = (pixel + 0.5 + slice.way * side * part * size) / whole;
            if (any(uv != saturate(uv))) break;
            int2 other = int2(uv * whole);
            float3 to = place(other) - here;
            float away = length(to);
            uint mine = covered(slice, side, to - normal * (1.5 + away * 0.04), 40 + away * 0.3) & ~parts;
            parts |= mine;
            if (mine == 0) continue;
            float faces = saturate(dot(facings.Load(int3(other / 2, 0)).xyz, -to / away) * 0.8 + 0.2);
            float3 light = lerp(rays_so_far.SampleLevel(rays_sampler, uv, 0).rgb,
                                picture.SampleLevel(smooth_sampler, uv, 0).rgb, saturate(part * size / 80));
            sum += light * faces * countbits(mine) / 32.0 * slice.weight;
        }
        all += slice.weight;
    }
    return float4(sum / max(all, 0.001) * (1 - fogginess(here.z)), 1);
}

// Joins more pixels than spread_main, after it, if they are on surfaces that look the same way.
float4 deep_spread_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float here = distances.Load(int3(pixel * 2, 0)), all = 0;
    float3 normal = facings.Load(int3(pixel, 0)).xyz, sum = 0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            int2 other = pixel + int2(x, y) * 4;
            float weight = saturate(1 - abs(distances.Load(int3(other * 2, 0)) - here) * 8 / here) *
                           pow(saturate(dot(facings.Load(int3(other, 0)).xyz, normal)), 4) *
                           exp(-(x * x + y * y) * 0.25) + 0.00001;
            sum += rays_so_far.Load(int3(other, 0)).rgb * weight;
            all += weight;
        }
    }
    return float4(sum / all, 1);
}

float4 deep_bounce_main(PixelInput input) : SV_Target0 {
    float2 whole, half_whole;
    distances.GetDimensions(whole.x, whole.y);
    rays_so_far.GetDimensions(half_whole.x, half_whole.y);
    float here = distances.Load(int3(input.uv * whole, 0)), all = 0;
    float2 at = input.uv * half_whole - 0.5, part = frac(at);
    float3 light = 0, glow = 0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            int2 other = int2(floor(at)) + int2(x, y);
            float weight = (x ? part.x : 1 - part.x) * (y ? part.y : 1 - part.y) *
                           saturate(1 - abs(distances.Load(int3(other * 2, 0)) - here) * 20 / here) + 0.0001;
            light += rays_so_far.Load(int3(other, 0)).rgb * weight;
            glow += shine_lights.Load(int3(other, 0)).rgb * weight;
            all += weight;
        }
    }
    light /= all;
    glow /= all;
    // The game's own light already has the part that is the same for all colours, so that one counts less.
    light -= min(light.r, min(light.g, light.b)) * 0.55;
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    float most = max(colour.r, max(colour.g, colour.b));
    float3 skin = lerp(0.45, colour / (most + 0.2), 0.65);  // what colour it would be in white light
    float3 added = sqrt(colour * colour + light * skin * 2.2) - colour;
    added = added / (1 + added * 2.5) * (1 - shining(colour));
    // And the glow around what shines, which is not a thing that is there. It does not get where nothing else does.
    float grey = dot(colour, float3(0.3, 0.59, 0.11)), open = shadows.SampleLevel(shadow_sampler, input.uv, 0);
    glow *= kBounce * lerp(0.3, colour / (grey + 0.25), 0.6) * (1 - shining(colour)) * (1 - grey) * pow(open, 3);
    added += kMostBounce * (1 - exp(-glow * 0.6 / kMostBounce));
    float noise = frac(52.9829189 * frac(dot(input.position.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    return float4(saturate(added + noise / 255), 1);
}

// ---- Reflections ----
// Only of what is on the screen. From each pixel of something polished we follow the light back, until it goes
// behind what is there. If it never does and goes up to the sky, then the sky is what is reflected.

Texture2D<float4> mirrors : register(t1, space2);  // which way each pixel faces and how much it reflects

static const int kLooks = 40, kCloser = 5;
static const float kFarthest = 6000;  // in the game's units
static const float kMirrorLight = 1.2;

float2 on_screen(float3 spot, float2 whole) { return (spot.xy / spot.z - rays.zw) / rays.xy / whole; }

float near_edge(float2 uv) {
    float2 left = saturate(min(uv, 1 - uv) * float2(10, 8));
    return left.x * left.y;
}

float4 reflect_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float4 mirror = mirrors.Load(int3(pixel, 0));
    if (mirror.a == 0) return 0;
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float3 here = place(pixel), across, down, normal = mirror.xyz;
    if (dot(normal, normal) < 0.1) normal = surface(pixel, here, across, down);
    normal = normalize(normal);
    float3 look = normalize(here);
    if (dot(look, normal) > 0) normal = -normal;
    float3 way = reflect(look, normal);
    float facing = saturate(-dot(look, normal));
    float amount = mirror.a * lerp(0.6, 1, pow(1 - facing, 2)) * (1 - fogginess(here.z));
    amount *= smoothstep(-0.25, 0.15, way.z);  // what would be behind us cannot be seen

    // On the screen it goes in a straight line, and one over the distance changes evenly along it.
    float3 start = here + normal * here.z * 0.002;
    float far = way.z < 0 ? min(kFarthest, (here.z * 0.9) / -way.z) : kFarthest;
    float3 end = start + way * far;
    float2 from = on_screen(start, whole), to = on_screen(end, whole), moves = to - from;
    float2 room = (step(0, moves) - from) / select(abs(moves) < 1e-6, 1e-6, moves);
    float part = saturate(min(room.x, room.y));  // up to the edge of the screen

    static const float kTurns[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    float turn = (kTurns[(pixel.x & 3) + (pixel.y & 3) * 4] + 0.5) / 16, before = 0;
    float limit = offset / (1 + slope) * 0.5;
    for (int i = 0; i < kLooks; ++i) {
        float t = (i + turn) / kLooks;
        t = t * t * part;
        float2 uv = from + moves * t;
        float ray = 1 / lerp(1 / start.z, 1 / end.z, t), there = distances.Load(int3(uv * whole, 0));
        float behind = ray - there, last = 1 / lerp(1 / start.z, 1 / end.z, before);
        if (there < limit && behind > 0 && behind < 25 + abs(ray - last) * 1.5) {
            float outside = before, inside = t;
            for (int n = 0; n < kCloser; ++n) {
                float middle = (outside + inside) / 2;
                uv = from + moves * middle;
                ray = 1 / lerp(1 / start.z, 1 / end.z, middle);
                if (ray > distances.Load(int3(uv * whole, 0))) inside = middle; else outside = middle;
            }
            uv = from + moves * inside;
            amount *= near_edge(uv);
            return float4(picture.SampleLevel(smooth_sampler, uv, 0).rgb * amount, amount);
        }
        before = t;
    }
    if (way.z <= 0.01) return 0;
    float2 sky = (way.xy / way.z - rays.zw) / rays.xy / whole;
    if (any(sky != saturate(sky)) || distances.Load(int3(sky * whole, 0)) < limit) return 0;
    amount *= near_edge(sky);
    return float4(picture.SampleLevel(smooth_sampler, sky, 0).rgb * amount, amount);
}

// Each of 4x4 pixels has looked in slightly different places. This joins them, if they reflect as much.
float4 blend_main(PixelInput input) : SV_Target0 {
    int2 pixel = int2(input.position.xy);
    float own = mirrors.Load(int3(pixel, 0)).a;
    if (own == 0) return 0;
    float here = distances.Load(int3(pixel, 0)), all = 0;
    float4 sum = 0;
    for (int y = -2; y < 2; ++y) {
        for (int x = -2; x < 2; ++x) {
            int3 other = int3(pixel + int2(x, y), 0);
            float weight = saturate(1 - abs(mirrors.Load(other).a - own) * 8) * saturate(1 - abs(distances.Load(other) - here) * 20 / here) + 0.0001;
            sum += rays_so_far.Load(other) * weight;
            all += weight;
        }
    }
    return sum / all;
}

float4 mirror_main(PixelInput input) : SV_Target0 {
    float4 seen = rays_so_far.SampleLevel(rays_sampler, input.uv, 0);
    if (seen.a < 0.002) discard;
    return float4(seen.rgb * kMirrorLight, seen.a * 0.5);  // the surface is still seen under it
}

// ---- Out of focus ----
// As with the lens of a film camera: what is not as far as the camera looks is seen as circles, larger the more it
// is out of focus. It is done with half as many pixels across and down.

static const float kLens = 6;            // how wide the lens is
static const float kSharp = 0.0005;      // less than this cannot be noticed
static const float kMostBlur = 0.013;    // the largest circles, in heights of the picture
static const float kMostInFront = 0.008;
static const int kBlurPlaces = 48;

// How large the circle is, in heights of the picture: more than 0 behind what is in focus, and less before it.
float circle(float away) {
    float behind = kLens * (1 / max(focus.y, 1) - 1 / max(away, 1)), before = kLens * (1 / max(away, 1) - 1 / max(focus.x, 1));
    if (before > kSharp) return -min(before - kSharp, kMostInFront);
    return clamp(behind - kSharp, 0, kMostBlur);
}

// The colours are multiplied by themselves, so that small lights turn into bright circles.
float4 lens_main(PixelInput input) : SV_Target0 {
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    return float4(colour * colour, circle(distances.Load(int3(int2(input.position.xy) * 2, 0))));
}

// Each place around counts if its circle gets here. The ones behind cannot cover what is in focus.
float4 blur_main(PixelInput input) : SV_Target0 {
    float2 whole;
    rays_so_far.GetDimensions(whole.x, whole.y);
    float4 own = rays_so_far.SampleLevel(rays_sampler, input.uv, 0);
    float3 sum = own.rgb;
    float total = 1, front = 0, soft = 0.7 / whole.y;
    for (int i = 0; i < kBlurPlaces; ++i) {
        float away = sqrt((i + 0.5) / kBlurPlaces) * kMostBlur;
        float2 way = float2(cos(i * 2.39996), sin(i * 2.39996)) * away;
        float4 there = rays_so_far.SampleLevel(rays_sampler, input.uv + way * float2(whole.y / whole.x, 1), 0);
        float size = there.a > own.a ? min(abs(there.a), abs(own.a) * 2) : abs(there.a);
        float reaches = smoothstep(away - soft, away + soft, size);
        sum += lerp(sum / total, there.rgb, reaches);
        total += 1;
        if (there.a < 0 && there.a < own.a) front += reaches;
    }
    return float4(sqrt(sum / total), saturate(front / kBlurPlaces * 3));
}

float4 focus_main(PixelInput input) : SV_Target0 {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float4 blurred = rays_so_far.SampleLevel(rays_sampler, input.uv, 0);
    float size = abs(circle(distances.Load(int3(input.uv * whole, 0)))) * whole.y;
    float amount = max(smoothstep(0.3, 2, size), blurred.a);
    if (amount < 0.002) discard;
    return float4(blurred.rgb * amount, amount);
}

// ---- Hot air ----
// Over lava the air rises and bends the light. For each pixel we look at the ones under it, down the picture, and it
// is in hot air if there is lava not far below and what we see is behind it.

static const float kHotAir = 260;       // how high it goes, in the game's units
static const float kMostBelow = 0.5;    // how far down the picture we look, in heights of it
static const int kHeatPlaces = 24;
static const float kTremble = 0.004;    // how much it moves things, in heights of the picture

float4 heat_main(PixelInput input) : SV_Target0 {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    int2 pixel = int2(input.uv * whole);
    float own = distances.Load(int3(pixel, 0));
    float start = frac(52.9829189 * frac(dot(floor(input.position.xy), float2(0.06711056, 0.00583715))));
    float heat = 0;
    for (int i = 0; i < kHeatPlaces; ++i) {
        float part = (i + start) / kHeatPlaces;
        float below = part * part * kMostBelow * whole.y;  // in pixels
        int2 there = pixel + int2(0, below);
        if (there.y >= whole.y) break;
        float away = distances.Load(int3(there, 0));
        if (own < away * 0.95) continue;  // it is in front of that lava
        float height = below * away / reach;
        heat = max(heat, mirrors.Load(int3(there, 0)).a * saturate(1 - height / kHotAir));
    }
    return float4(heat, 0, 0, 1);
}

float4 smooth_heat_main(PixelInput input) : SV_Target0 {
    float2 whole;
    rays_so_far.GetDimensions(whole.x, whole.y);
    int2 pixel = int2(input.position.xy);
    float own = distances.Load(int3(pixel * 2, 0)), sum = 0, total = 0;
    for (int y = -3; y <= 3; ++y) {
        for (int x = -3; x <= 3; ++x) {
            int2 there = clamp(pixel + int2(x, y), 0, int2(whole) - 1);
            float away = distances.Load(int3(there * 2, 0));
            float weight = exp(-(x * x + y * y) / 8.0) * (abs(away - own) < own * 0.2 ? 1 : 0.02);
            sum += rays_so_far.Load(int3(there, 0)).r * weight;
            total += weight;
        }
    }
    return float4(sum / total, 0, 0, 1);
}

float random(float2 corner) { return frac(sin(dot(corner, float2(12.9898, 78.233))) * 43758.5453); }

// Smooth noise, from -1 to 1.
float noise(float2 spot) {
    float2 corner = floor(spot), part = frac(spot);
    part = part * part * (3 - 2 * part);
    float upper = lerp(random(corner), random(corner + float2(1, 0)), part.x);
    float lower = lerp(random(corner + float2(0, 1)), random(corner + float2(1, 1)), part.x);
    return lerp(upper, lower, part.y) * 2 - 1;
}

float4 tremble_main(PixelInput input) : SV_Target0 {
    float2 whole;
    distances.GetDimensions(whole.x, whole.y);
    float heat = rays_so_far.SampleLevel(rays_sampler, input.uv, 0).r;
    if (heat < 0.01) discard;
    float seconds = fmod(sunlight.w, 1000);
    float2 spot = input.uv * float2(whole.x / whole.y, 1);
    float2 slow = spot * float2(34, 20) + float2(0, seconds * 2.2), fast = spot * float2(75, 46) + float2(7, seconds * 5.5);
    float2 moved = float2(noise(slow) + noise(fast) * 0.5, noise(slow + 31) * 0.5 + noise(fast + 17) * 0.3);
    moved *= kTremble * heat * float2(whole.y / whole.x, 1);
    // Not if that would show a part of something in front.
    moved *= saturate(rays_so_far.SampleLevel(rays_sampler, input.uv + moved, 0).r / heat);
    return float4(picture.SampleLevel(smooth_sampler, input.uv + moved, 0).rgb, 1);
}

// ---- Colours ----
// What is not dark becomes somewhat brighter, and what is dark, darker. Colours move away from grey, more those that were
// nearer to it. Nothing goes past the brightest or the darkest: black, white and pure colours stay as they are.

static const float kContrast = 0.9;
static const float kMiddle = 0.28;  // neither brighter nor darker
static const float kVivid = 0.34;

float4 colour_main(PixelInput input) : SV_Target0 {
    float3 colour = picture.SampleLevel(smooth_sampler, input.uv, 0).rgb;
    colour += kContrast * colour * (1 - colour) * (colour - kMiddle);
    float grey = dot(colour, float3(0.299, 0.587, 0.114));
    float most = max(colour.r, max(colour.g, colour.b)), least = min(colour.r, min(colour.g, colour.b));
    float vivid = 1 + kVivid * (1 - (most - least)) * smoothstep(0.02, 0.45, grey);  // greys in the dark stay grey
    vivid = min(vivid, min((1 - grey) / max(most - grey, 0.0001), grey / max(grey - least, 0.0001)));
    return float4(grey + (colour - grey) * max(vivid, 1), 1);
}
