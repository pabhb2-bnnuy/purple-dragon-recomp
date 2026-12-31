// Copies a part of one picture over another, or fills a part of it.

cbuffer Place : register(b0, space1) {
    float4 source;  // corner and size, from 0 to 1
    float depth;
};

cbuffer What : register(b0, space3) {
    float4 fill_colour;
    uint channels;  // 0 all, 1 all but opaque, 2 alpha in every channel
};

Texture2D picture : register(t0, space2);
SamplerState picture_sampler : register(s0, space2);

struct PixelInput {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

PixelInput vertex_main(uint id : SV_VertexID) {
    PixelInput output;
    float2 corner = float2(id << 1 & 2, id & 2);  // one triangle that covers everything
    output.uv = source.xy + corner * source.zw;
    output.position = float4(corner * float2(2, -2) + float2(-1, 1), depth, 1);
    return output;
}

float4 pixel_main(PixelInput input) : SV_Target0 {
    float4 colour = picture.Sample(picture_sampler, input.uv);
    if (channels == 1) return float4(colour.rgb, 1);
    if (channels == 2) return colour.aaaa;
    return colour;
}

// Shows the finished picture. If it is larger than the place where it goes, each pixel is the average
// of all those that it covers.
float4 show_main(PixelInput input) : SV_Target0 {
    float2 size;
    picture.GetDimensions(size.x, size.y);
    float2 pixel = float2(ddx(input.uv.x), ddy(input.uv.y));
    int2 count = clamp(int2(ceil(abs(pixel) * size - 0.01)), 1, 8);
    float3 sum = 0;
    for (int y = 0; y < count.y; ++y) {
        for (int x = 0; x < count.x; ++x) {
            float2 place = input.uv + ((float2(x, y) + 0.5) / count - 0.5) * pixel;
            sum += picture.SampleLevel(picture_sampler, place, 0).rgb;
        }
    }
    return float4(sum / (count.x * count.y), 1);
}

float4 fill_main(PixelInput input) : SV_Target0 { return fill_colour; }
