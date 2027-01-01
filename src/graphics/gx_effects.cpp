#include "graphics/gx_effects.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include "graphics/gpu_tools.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers

#include "shaders/cast_cast_pixel.h"
#include "shaders/cast_cast_vertex.h"
#include "shaders/copy_vertex_main.h"
#include "shaders/effects_air_main.h"
#include "shaders/effects_blend_main.h"
#include "shaders/effects_blur_main.h"
#include "shaders/effects_bounce_main.h"
#include "shaders/effects_colour_main.h"
#include "shaders/effects_deep_bounce_main.h"
#include "shaders/effects_deep_gather_main.h"
#include "shaders/effects_deep_lit_main.h"
#include "shaders/effects_deep_shadow_main.h"
#include "shaders/effects_deep_smooth_main.h"
#include "shaders/effects_deep_spread_main.h"
#include "shaders/effects_distance_main.h"
#include "shaders/effects_facing_main.h"
#include "shaders/effects_far_rays_main.h"
#include "shaders/effects_focus_main.h"
#include "shaders/effects_gather_main.h"
#include "shaders/effects_glow_across_main.h"
#include "shaders/effects_glow_down_main.h"
#include "shaders/effects_glow_main.h"
#include "shaders/effects_ground_main.h"
#include "shaders/effects_heat_main.h"
#include "shaders/effects_lens_main.h"
#include "shaders/effects_lit_main.h"
#include "shaders/effects_many_distance_main.h"
#include "shaders/effects_mirror_main.h"
#include "shaders/effects_mist_main.h"
#include "shaders/effects_near_rays_main.h"
#include "shaders/effects_rays_main.h"
#include "shaders/effects_reflect_main.h"
#include "shaders/effects_round_facing_main.h"
#include "shaders/effects_shade_main.h"
#include "shaders/effects_shadow_main.h"
#include "shaders/effects_shrink_main.h"
#include "shaders/effects_sky_main.h"
#include "shaders/effects_smooth_heat_main.h"
#include "shaders/effects_smooth_main.h"
#include "shaders/effects_smooth_mist_main.h"
#include "shaders/effects_smooth_sunlight_main.h"
#include "shaders/effects_soften_across_main.h"
#include "shaders/effects_soften_down_main.h"
#include "shaders/effects_spread_main.h"
#include "shaders/effects_sunlight_main.h"
#include "shaders/effects_tint_main.h"
#include "shaders/effects_tracks_main.h"
#include "shaders/effects_waves_main.h"
#include "shaders/effects_tremble_main.h"
#include "shaders/mirror_mirror_pixel.h"
#include "shaders/mirror_mirror_vertex.h"

namespace purple {
namespace {

constexpr SDL_GPUTextureFormat kGroundFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
constexpr SDL_GPUTextureFormat kDistanceFormat = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
constexpr SDL_GPUTextureFormat kShadowFormat = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
constexpr SDL_GPUTextureFormat kGlowFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;  // with no steps
constexpr SDL_GPUTextureUsageFlags kUsage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
constexpr float kGlowSide = 128;  // of the game's glow, in its pixels
constexpr SDL_GPUColorComponentFlags kColours =
    SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;

SDL_GPUGraphicsPipeline* create_mirror_pipeline(SDL_GPUDevice* device) {
    SDL_GPUShader* const vertex = load_shader(device, k_mirror_mirror_vertex, "mirror_vertex", false, 0, 3);
    SDL_GPUShader* const pixel = load_shader(device, k_mirror_mirror_pixel, "mirror_pixel", true, kTextureCount, 1);
    const SDL_GPUVertexBufferDescription buffer{0, sizeof(GxVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    constexpr std::array<SDL_GPUVertexAttribute, 4> kAttributes{{
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, position)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, normal)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GxVertex, colour)},
        {12, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, offsetof(GxVertex, matrices)},
    }};
    SDL_GPUColorTargetDescription target{};
    target.format = kGlowFormat;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = pixel;
    info.vertex_input_state = {&buffer, 1, kAttributes.data(), static_cast<Uint32>(kAttributes.size())};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.enable_depth_clip = true;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    SDL_GPUGraphicsPipeline* const pipeline =
        check(SDL_CreateGPUGraphicsPipeline(device, &info), "Could not set up drawing");
    SDL_ReleaseGPUShader(device, vertex);
    SDL_ReleaseGPUShader(device, pixel);
    return pipeline;
}

// Only the distance from the sun, with no colours.
SDL_GPUGraphicsPipeline* create_cast_pipeline(SDL_GPUDevice* device) {
    SDL_GPUShader* const vertex = load_shader(device, k_cast_cast_vertex, "cast_vertex", false, 0, 2);
    SDL_GPUShader* const pixel = load_shader(device, k_cast_cast_pixel, "cast_pixel", true, kTextureCount, 1);
    const SDL_GPUVertexBufferDescription buffer{0, sizeof(GxVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    constexpr std::array<SDL_GPUVertexAttribute, 3> kAttributes{{
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, position)},
        {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(GxVertex, uv)},
        {12, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, offsetof(GxVertex, matrices)},
    }};
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = pixel;
    info.vertex_input_state = {&buffer, 1, kAttributes.data(), static_cast<Uint32>(kAttributes.size())};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.enable_depth_bias = true;  // and what is nearer than the map is still in it
    info.rasterizer_state.depth_bias_slope_factor = 1.5f;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = kDepthFormat;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = true;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    SDL_GPUGraphicsPipeline* const pipeline =
        check(SDL_CreateGPUGraphicsPipeline(device, &info), "Could not set up drawing");
    SDL_ReleaseGPUShader(device, vertex);
    SDL_ReleaseGPUShader(device, pixel);
    return pipeline;
}

}  // namespace

GxEffects::~GxEffects() {
    for (SDL_GPUTexture* texture : {distances_, rough_, shadows_, nothing_, half_glow_, smooth_glow_, bright_,
                                    half_rays_, lights_, facings_, shine_light_, far_lights_, rough_light_, smooth_light_, still_,
                                    mirrors_, rough_mirror_, smooth_mirror_,
                                    lens_picture_, blurred_, sun_map_}) {
        SDL_ReleaseGPUTexture(device_, texture);
    }
    for (SDL_GPUGraphicsPipeline* pipeline : {distance_, many_distance_, shadow_, smooth_, soften_across_,
                                              soften_down_, glow_across_, glow_down_, sky_, far_rays_, near_rays_,
                                              lit_, shrink_, gather_, spread_, deep_shadow_, deep_smooth_, deep_lit_,
                                              deep_gather_, deep_spread_, facing_, round_facing_, mirror_, reflect_, blend_,
                                              lens_, blur_, heat_, smooth_heat_, cast_, sunlight_, smooth_sunlight_, mist_, smooth_mist_, ground_}) {
        SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    }
    for (const auto& [samples, pipeline] : shades_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : glows_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : rays_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : bounces_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : reflections_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : focuses_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : trembles_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : colours_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : tints_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : airs_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : all_tracks_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : all_waves_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (const auto& [samples, pipeline] : deep_bounces_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    SDL_ReleaseGPUShader(device_, deep_bounce_);
    for (SDL_GPUTexture* texture : {ground_now_, ground_next_}) SDL_ReleaseGPUTexture(device_, texture);
    for (SDL_GPUShader* shader : {tracks_, wave_, air_, tint_, vertex_, shade_, glow_, ray_, bounce_, reflection_, focus_, tremble_, colour_}) {
        SDL_ReleaseGPUShader(device_, shader);
    }
    SDL_ReleaseGPUSampler(device_, sampler_);
}

void GxEffects::get_ready(Uint32 width, Uint32 height) {
    if (!vertex_) {
        vertex_ = load_shader(device_, k_copy_vertex_main, "vertex_main", false, 0, 1);
        shade_ = load_shader(device_, k_effects_shade_main, "shade_main", true, kTextureCount, 1);
        glow_ = load_shader(device_, k_effects_glow_main, "glow_main", true, kTextureCount, 1);
        ray_ = load_shader(device_, k_effects_rays_main, "rays_main", true, kTextureCount, 1);
        bounce_ = load_shader(device_, k_effects_bounce_main, "bounce_main", true, kTextureCount, 1);
        const auto create = [&](std::span<const std::uint8_t> code, const char* entry,
                                SDL_GPUTextureFormat format, Uint32 uniforms = 1) {
            SDL_GPUShader* const shader = load_shader(device_, code, entry, true, kTextureCount, uniforms);
            SDL_GPUGraphicsPipeline* const pipeline =
                create_simple_pipeline(device_, vertex_, shader, format, kColours | SDL_GPU_COLORCOMPONENT_A, false, false);
            SDL_ReleaseGPUShader(device_, shader);
            return pipeline;
        };
        distance_ = create(k_effects_distance_main, "distance_main", kDistanceFormat);
        many_distance_ = create(k_effects_many_distance_main, "many_distance_main", kDistanceFormat);
        shadow_ = create(k_effects_shadow_main, "shadow_main", kShadowFormat);
        smooth_ = create(k_effects_smooth_main, "smooth_main", kShadowFormat);
        tint_ = load_shader(device_, k_effects_tint_main, "tint_main", true, kTextureCount, 1);
        air_ = load_shader(device_, k_effects_air_main, "air_main", true, kTextureCount, 1);
        tracks_ = load_shader(device_, k_effects_tracks_main, "tracks_main", true, kTextureCount, 3);
        wave_ = load_shader(device_, k_effects_waves_main, "waves_main", true, kTextureCount, 3);
        ground_ = create(k_effects_ground_main, "ground_main", kGroundFormat, 3);
        mist_ = create(k_effects_mist_main, "mist_main", kGlowFormat, 3);
        smooth_mist_ = create(k_effects_smooth_mist_main, "smooth_mist_main", kGlowFormat);
        cast_ = create_cast_pipeline(device_);
        sunlight_ = create(k_effects_sunlight_main, "sunlight_main", kShadowFormat, 2);
        smooth_sunlight_ = create(k_effects_smooth_sunlight_main, "smooth_sunlight_main", kShadowFormat);
        soften_across_ = create(k_effects_soften_across_main, "soften_across_main", kShadowFormat);
        soften_down_ = create(k_effects_soften_down_main, "soften_down_main", kShadowFormat);
        glow_across_ = create(k_effects_glow_across_main, "glow_across_main", kGlowFormat);
        glow_down_ = create(k_effects_glow_down_main, "glow_down_main", kGlowFormat);
        sky_ = create(k_effects_sky_main, "sky_main", kGlowFormat);
        far_rays_ = create(k_effects_far_rays_main, "far_rays_main", kGlowFormat);
        near_rays_ = create(k_effects_near_rays_main, "near_rays_main", kGlowFormat);
        reflection_ = load_shader(device_, k_effects_mirror_main, "mirror_main", true, kTextureCount, 1);
        mirror_ = create_mirror_pipeline(device_);
        focus_ = load_shader(device_, k_effects_focus_main, "focus_main", true, kTextureCount, 1);
        tremble_ = load_shader(device_, k_effects_tremble_main, "tremble_main", true, kTextureCount, 1);
        colour_ = load_shader(device_, k_effects_colour_main, "colour_main", true, kTextureCount, 1);
        heat_ = create(k_effects_heat_main, "heat_main", kGlowFormat);
        smooth_heat_ = create(k_effects_smooth_heat_main, "smooth_heat_main", kGlowFormat);
        lens_ = create(k_effects_lens_main, "lens_main", kGlowFormat);
        blur_ = create(k_effects_blur_main, "blur_main", kGlowFormat);
        reflect_ = create(k_effects_reflect_main, "reflect_main", kGlowFormat);
        blend_ = create(k_effects_blend_main, "blend_main", kGlowFormat);
        lit_ = create(k_effects_lit_main, "lit_main", kGlowFormat);
        shrink_ = create(k_effects_shrink_main, "shrink_main", kGlowFormat);
        gather_ = create(k_effects_gather_main, "gather_main", kGlowFormat);
        spread_ = create(k_effects_spread_main, "spread_main", kGlowFormat);
        deep_shadow_ = create(k_effects_deep_shadow_main, "deep_shadow_main", kShadowFormat);
        deep_smooth_ = create(k_effects_deep_smooth_main, "deep_smooth_main", kShadowFormat);
        deep_lit_ = create(k_effects_deep_lit_main, "deep_lit_main", kGlowFormat);
        facing_ = create(k_effects_facing_main, "facing_main", kGlowFormat);
        round_facing_ = create(k_effects_round_facing_main, "round_facing_main", kGlowFormat);
        deep_gather_ = create(k_effects_deep_gather_main, "deep_gather_main", kGlowFormat);
        deep_spread_ = create(k_effects_deep_spread_main, "deep_spread_main", kGlowFormat);
        deep_bounce_ = load_shader(device_, k_effects_deep_bounce_main, "deep_bounce_main", true, kTextureCount, 1);
        SDL_GPUSamplerCreateInfo plain{};
        plain.min_filter = plain.mag_filter = SDL_GPU_FILTER_LINEAR;
        plain.address_mode_u = plain.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler_ = check(SDL_CreateGPUSampler(device_, &plain), "Could not set up textures");
        nothing_ = create_texture(device_, kShadowFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
    }
    if (width == width_ && height == height_) return;
    for (SDL_GPUTexture* texture : {distances_, rough_, shadows_, bright_, half_rays_, lights_, facings_, shine_light_, far_lights_,
                                    rough_light_, smooth_light_, mirrors_, rough_mirror_, smooth_mirror_,
                                    lens_picture_, blurred_}) {
        SDL_ReleaseGPUTexture(device_, texture);
    }
    distances_ = create_texture(device_, kDistanceFormat, kUsage, width, height);
    rough_ = create_texture(device_, kShadowFormat, kUsage, width, height);
    shadows_ = create_texture(device_, kShadowFormat, kUsage, width, height);
    mirrors_ = create_texture(device_, kGlowFormat, kUsage, width, height);
    rough_mirror_ = create_texture(device_, kGlowFormat, kUsage, width, height);
    smooth_mirror_ = create_texture(device_, kGlowFormat, kUsage, width, height);
    const Uint32 half_width = (width + 1) / 2, half_height = (height + 1) / 2;
    bright_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    half_rays_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    lights_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    shine_light_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    facings_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    far_lights_ = create_texture(device_, kGlowFormat, kUsage, (half_width + 7) / 8, (half_height + 7) / 8);
    rough_light_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    lens_picture_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    blurred_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    smooth_light_ = create_texture(device_, kGlowFormat, kUsage, half_width, half_height);
    width_ = width;
    height_ = height;
}

SDL_GPUGraphicsPipeline* GxEffects::shade_pipeline(std::uint32_t samples) {
    SDL_GPUGraphicsPipeline*& pipeline = shades_[samples];
    if (!pipeline) {  // not on the sky, which is as far as it can be
        pipeline = create_simple_pipeline(device_, vertex_, shade_, kColourFormat, kColours, true, false, samples,
                                          SDL_GPU_COMPAREOP_GREATER, Mix::Multiply);
    }
    return pipeline;
}

void GxEffects::draw(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass, SDL_GPUGraphicsPipeline* pipeline,
                     std::initializer_list<SDL_GPUTexture*> textures, const About& about) const {
    SDL_BindGPUGraphicsPipeline(pass, pipeline);
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> bindings;
    bindings.fill({nothing_, sampler_});
    std::ranges::transform(textures, bindings.begin(), [&](SDL_GPUTexture* texture) {
        return SDL_GPUTextureSamplerBinding{texture, sampler_};
    });
    SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
    const struct { Float4 source; float depth; } vertex{{0, 0, 1, 1}, 1};
    SDL_PushGPUVertexUniformData(commands, 0, &vertex, sizeof vertex);
    SDL_PushGPUFragmentUniformData(commands, 0, &about, sizeof about);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
}

void GxEffects::draw_to(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target, SDL_GPUGraphicsPipeline* pipeline,
                        std::initializer_list<SDL_GPUTexture*> textures, const About& about,
                        SDL_GPULoadOp before) const {
    SDL_GPUColorTargetInfo info{};
    info.texture = target;
    info.load_op = before;
    info.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(commands, &info, 1, nullptr);
    draw(commands, pass, pipeline, textures, about);
    SDL_EndGPURenderPass(pass);
}

void GxEffects::rehearse(SDL_GPUCommandBuffer* commands, std::uint32_t samples) {
    if (shades_.contains(samples)) return;
    Canvas tiny;
    tiny.samples = samples;
    tiny.picture.width = tiny.picture.height = 4;
    constexpr SDL_GPUTextureUsageFlags kDepth =
        SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tiny.picture.colour =
        create_texture(device_, kColourFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, 4, 4, 1, samples);
    tiny.picture.depth = create_texture(device_, kDepthFormat, kDepth, 4, 4, 1, samples);
    About about;
    about.slope = about.offset = -1;
    get_ready(4, 4);
    shade(commands, tiny, nothing_, about);
    shade(commands, tiny, nothing_, about, true);
    soften(commands, tiny, nothing_, about);
    shine(commands, tiny, nothing_, about);
    SDL_EndGPURenderPass(start_sun_maps(commands));
    sunlight(commands, tiny, nothing_, about, {});
    air(commands, tiny, about, {}, {});
    GroundTouches touches;
    touches.count = 1;
    touches.touches[0].what = {1, 1, 0, 0};
    ground(commands, tiny, about, touches);
    waves(commands, tiny, about, touches);
    SDL_EndGPURenderPass(start_mirrors(commands));
    reflect(commands, tiny, nothing_, about);
    warm(commands, tiny, nothing_, about);
    focus(commands, tiny, nothing_, about);
    colour(commands, tiny, nothing_, about);
    bounce(commands, tiny, nothing_, about);
    bounce(commands, tiny, nothing_, about, true);
    add_glow(commands, tiny, Layer::Picture, nothing_);
    SDL_ReleaseGPUTexture(device_, tiny.picture.colour);
    SDL_ReleaseGPUTexture(device_, tiny.picture.depth);
}

void GxEffects::measure(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about) {
    const auto times = static_cast<Uint32>(about.times);
    get_ready((canvas.picture.width + times - 1) / times, (canvas.picture.height + times - 1) / times);
    draw_to(commands, distances_, canvas.samples > 1 ? many_distance_ : distance_, {canvas.picture.depth}, about);
}

void GxEffects::forget(SDL_GPUCommandBuffer* commands) {
    get_ready(std::max(width_, 1u), std::max(height_, 1u));
    SDL_GPUColorTargetInfo info{};
    info.texture = distances_;
    info.load_op = SDL_GPU_LOADOP_CLEAR;
    info.store_op = SDL_GPU_STOREOP_STORE;
    SDL_EndGPURenderPass(SDL_BeginGPURenderPass(commands, &info, 1, nullptr));
}

void GxEffects::shade(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                      const About& about, bool deep) {
    measure(commands, canvas, about);
    if (deep) {
        draw_to(commands, lights_, facing_, {distances_}, about);
        draw_to(commands, facings_, round_facing_, {distances_, lights_}, about);
    }
    draw_to(commands, rough_, deep ? deep_shadow_ : shadow_, {distances_, facings_}, about);
    draw_to(commands, shadows_, deep ? deep_smooth_ : smooth_, {distances_, rough_, flat}, about);
    multiply(commands, canvas, about);
}

void GxEffects::soften(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                       const About& about) {
    measure(commands, canvas, about);
    draw_to(commands, rough_, soften_across_, {distances_, nothing_, flat}, about);
    draw_to(commands, shadows_, soften_down_, {distances_, rough_}, about);
    multiply(commands, canvas, about);
}

void GxEffects::shine(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                      const About& about) {
    measure(commands, canvas, about);
    draw_to(commands, bright_, sky_, {distances_, nothing_, flat}, about);
    draw_to(commands, half_rays_, far_rays_, {distances_, nothing_, nothing_, bright_}, about);
    draw_to(commands, bright_, near_rays_, {distances_, nothing_, nothing_, half_rays_}, about);
    SDL_GPUGraphicsPipeline*& pipeline = rays_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, ray_, kColourFormat, kColours, false, false, canvas.samples,
                                          SDL_GPU_COMPAREOP_ALWAYS, Mix::Lighten);
    }
    draw_to(commands, canvas.picture.colour, pipeline, {distances_, nothing_, nothing_, bright_}, about,
            SDL_GPU_LOADOP_LOAD);
}

// Nobody can read a picture while drawing on it. Without antialiasing `flat` is the picture itself, and has to
// be copied.
SDL_GPUTexture* GxEffects::still(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat) {
    const Surface& picture = canvas.picture;
    if (flat != picture.colour) return flat;
    if (picture.width != still_width_ || picture.height != still_height_) {
        SDL_ReleaseGPUTexture(device_, still_);
        still_ = create_texture(device_, kColourFormat, kUsage, picture.width, picture.height);
        still_width_ = picture.width;
        still_height_ = picture.height;
    }
    const SDL_GPUTextureLocation from{picture.colour, 0, 0, 0, 0, 0}, to{still_, 0, 0, 0, 0, 0};
    SDL_GPUCopyPass* const pass = SDL_BeginGPUCopyPass(commands);
    SDL_CopyGPUTextureToTexture(pass, &from, &to, picture.width, picture.height, 1, true);
    SDL_EndGPUCopyPass(pass);
    return still_;
}

SDL_GPURenderPass* GxEffects::start_sun_maps(SDL_GPUCommandBuffer* commands) {
    get_ready(std::max(width_, 1u), std::max(height_, 1u));
    if (!sun_map_) {
        sun_map_ = create_texture(device_, kDepthFormat,
                                  SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                  SunMaps::kSide * 2, SunMaps::kSide * 2);
    }
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = sun_map_;
    depth.clear_depth = 1;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = SDL_GPU_STOREOP_STORE;
    depth.cycle = true;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(commands, nullptr, 0, &depth);
    SDL_BindGPUGraphicsPipeline(pass, cast_);
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> bindings;
    bindings.fill({nothing_, sampler_});
    SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
    return pass;
}

void GxEffects::sunlight(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                         const About& about, const SunMaps& maps) {
    measure(commands, canvas, about);
    SDL_PushGPUFragmentUniformData(commands, 1, &maps, sizeof maps);
    draw_to(commands, rough_, sunlight_, {distances_, nothing_, nothing_, nothing_, nothing_, sun_map_}, about);
    draw_to(commands, shadows_, smooth_sunlight_, {distances_, rough_}, about);
    SDL_GPUGraphicsPipeline*& pipeline = tints_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, tint_, kColourFormat, kColours, false, false,
                                          canvas.samples, SDL_GPU_COMPAREOP_ALWAYS, Mix::Multiply);
    }
    SDL_GPUTexture* const seen = still(commands, canvas, flat);
    draw_to(commands, canvas.picture.colour, pipeline, {nothing_, shadows_, seen}, about, SDL_GPU_LOADOP_LOAD);
}

void GxEffects::air(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about, const SunMaps& maps,
                    const AirLights& lights) {
    measure(commands, canvas, about);
    SDL_PushGPUFragmentUniformData(commands, 1, &maps, sizeof maps);
    SDL_PushGPUFragmentUniformData(commands, 2, &lights, sizeof lights);
    draw_to(commands, bright_, mist_, {distances_, nothing_, nothing_, nothing_, nothing_, sun_map_}, about);
    draw_to(commands, half_rays_, smooth_mist_, {distances_, nothing_, nothing_, bright_}, about);
    SDL_GPUGraphicsPipeline*& pipeline = airs_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, air_, kColourFormat, kColours, false, false, canvas.samples,
                                          SDL_GPU_COMPAREOP_ALWAYS, Mix::Lighten);
    }
    draw_to(commands, canvas.picture.colour, pipeline, {distances_, nothing_, nothing_, half_rays_}, about,
            SDL_GPU_LOADOP_LOAD);
}

SDL_GPUGraphicsPipeline* GxEffects::on_picture(std::map<std::uint32_t, SDL_GPUGraphicsPipeline*>& known,
                                               SDL_GPUShader* shader, std::uint32_t samples, Mix mix) {
    SDL_GPUGraphicsPipeline*& pipeline = known[samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, shader, kColourFormat, kColours, false, false, samples,
                                          SDL_GPU_COMPAREOP_ALWAYS, mix);
    }
    return pipeline;
}

void GxEffects::ground(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about,
                       const GroundTouches& touches) {
    GroundMap::Step step;
    const int times = ground_map_.advance(touches, step);
    if (times == 0) return;
    measure(commands, canvas, about);
    if (!ground_now_) {
        for (SDL_GPUTexture** texture : {&ground_now_, &ground_next_}) {
            *texture = create_texture(device_, kGroundFormat, kUsage, GroundMap::kAcross, GroundMap::kAcross);
        }
        step.moved = {100000, 100000};  // there is nothing in them yet
    }
    SDL_PushGPUFragmentUniformData(commands, 2, &touches, sizeof touches);
    for (int i = 0; i < times; ++i) {
        SDL_PushGPUFragmentUniformData(commands, 1, &step, sizeof step);
        draw_to(commands, ground_next_, ground_, {nothing_, nothing_, ground_now_}, about);
        std::swap(ground_now_, ground_next_);
        step.moved = {};
        step.fills = 0;
    }
    ground_step_ = step;
    SDL_PushGPUFragmentUniformData(commands, 1, &ground_step_, sizeof ground_step_);
    if (!ground_map_.has_tracks()) return;
    draw_to(commands, canvas.picture.colour, on_picture(all_tracks_, tracks_, canvas.samples, Mix::Double),
            {distances_, nothing_, ground_now_}, about, SDL_GPU_LOADOP_LOAD);
}

void GxEffects::waves(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about,
                      const GroundTouches& touches) {
    if (!ground_map_.has_waves()) return;
    measure(commands, canvas, about);
    SDL_PushGPUFragmentUniformData(commands, 1, &ground_step_, sizeof ground_step_);
    SDL_PushGPUFragmentUniformData(commands, 2, &touches, sizeof touches);
    draw_to(commands, canvas.picture.colour, on_picture(all_waves_, wave_, canvas.samples, Mix::Double),
            {distances_, nothing_, ground_now_}, about, SDL_GPU_LOADOP_LOAD);
}

SDL_GPURenderPass* GxEffects::start_mirrors(SDL_GPUCommandBuffer* commands) {
    SDL_GPUColorTargetInfo info{};
    info.texture = mirrors_;
    info.load_op = SDL_GPU_LOADOP_CLEAR;
    info.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(commands, &info, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, mirror_);
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> bindings;
    bindings.fill({distances_, sampler_});
    SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
    return pass;
}

void GxEffects::reflect(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                        const About& about) {
    draw_to(commands, rough_mirror_, reflect_, {distances_, mirrors_, flat}, about);
    draw_to(commands, smooth_mirror_, blend_, {distances_, mirrors_, nothing_, rough_mirror_}, about);
    SDL_GPUGraphicsPipeline*& pipeline = reflections_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, reflection_, kColourFormat, kColours, false, false,
                                          canvas.samples, SDL_GPU_COMPAREOP_ALWAYS, Mix::Cover);
    }
    draw_to(commands, canvas.picture.colour, pipeline, {nothing_, nothing_, nothing_, smooth_mirror_}, about,
            SDL_GPU_LOADOP_LOAD);
}

void GxEffects::focus(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                      const About& about) {
    measure(commands, canvas, about);
    draw_to(commands, lens_picture_, lens_, {distances_, nothing_, flat}, about);
    draw_to(commands, blurred_, blur_, {nothing_, nothing_, nothing_, lens_picture_}, about);
    SDL_GPUGraphicsPipeline*& pipeline = focuses_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, focus_, kColourFormat, kColours, false, false,
                                          canvas.samples, SDL_GPU_COMPAREOP_ALWAYS, Mix::Cover);
    }
    draw_to(commands, canvas.picture.colour, pipeline, {distances_, nothing_, nothing_, blurred_}, about,
            SDL_GPU_LOADOP_LOAD);
}

void GxEffects::warm(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                     const About& about) {
    draw_to(commands, lens_picture_, heat_, {distances_, mirrors_}, about);
    draw_to(commands, blurred_, smooth_heat_, {distances_, nothing_, nothing_, lens_picture_}, about);
    SDL_GPUGraphicsPipeline*& pipeline = trembles_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, tremble_, kColourFormat, kColours, false, false,
                                          canvas.samples, SDL_GPU_COMPAREOP_ALWAYS, Mix::Cover);
    }
    SDL_GPUTexture* const seen = still(commands, canvas, flat);
    draw_to(commands, canvas.picture.colour, pipeline, {distances_, nothing_, seen, blurred_}, about,
            SDL_GPU_LOADOP_LOAD);
}

void GxEffects::colour(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                       const About& about) {
    get_ready(std::max(width_, 1u), std::max(height_, 1u));
    SDL_GPUGraphicsPipeline*& pipeline = colours_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, colour_, kColourFormat, kColours, false, false,
                                          canvas.samples);
    }
    SDL_GPUTexture* const seen = still(commands, canvas, flat);
    draw_to(commands, canvas.picture.colour, pipeline, {nothing_, nothing_, seen}, about, SDL_GPU_LOADOP_LOAD);
}

void GxEffects::bounce(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat,
                       const About& about, bool deep) {
    measure(commands, canvas, about);
    draw_to(commands, lights_, lit_, {distances_, nothing_, flat}, about);
    draw_to(commands, far_lights_, shrink_, {nothing_, nothing_, nothing_, lights_}, about);
    draw_to(commands, rough_light_, gather_, {distances_, nothing_, far_lights_, lights_}, about);
    draw_to(commands, deep ? shine_light_ : smooth_light_, spread_, {distances_, nothing_, nothing_, rough_light_},
            about);
    if (deep) {  // shade() has left where the surfaces look
        draw_to(commands, lights_, deep_lit_, {distances_, nothing_, flat}, about);
        draw_to(commands, far_lights_, shrink_, {nothing_, nothing_, nothing_, lights_}, about);
        draw_to(commands, rough_light_, deep_gather_, {distances_, facings_, far_lights_, lights_}, about);
        draw_to(commands, smooth_light_, spread_, {distances_, nothing_, nothing_, rough_light_}, about);
        draw_to(commands, rough_light_, deep_spread_, {distances_, facings_, nothing_, smooth_light_}, about);
        SDL_GPUTexture* const seen = still(commands, canvas, flat);
        draw_to(commands, canvas.picture.colour, on_picture(deep_bounces_, deep_bounce_, canvas.samples, Mix::Lighten),
                {distances_, shadows_, seen, rough_light_, nothing_, nothing_, shine_light_}, about,
                SDL_GPU_LOADOP_LOAD);
        return;
    }
    SDL_GPUGraphicsPipeline*& pipeline = bounces_[canvas.samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, bounce_, kColourFormat, kColours, false, false,
                                          canvas.samples, SDL_GPU_COMPAREOP_ALWAYS, Mix::Lighten);
    }
    SDL_GPUTexture* const seen = still(commands, canvas, flat);
    draw_to(commands, canvas.picture.colour, pipeline, {distances_, nothing_, seen, smooth_light_}, about,
            SDL_GPU_LOADOP_LOAD);
}

void GxEffects::add_glow(SDL_GPUCommandBuffer* commands, const Canvas& canvas, Layer layer, SDL_GPUTexture* glow) {
    const Scale scale = canvas.below.scale;
    const auto width = std::max(static_cast<Uint32>(std::lround(kGlowSide * scale.x)), 1u);
    const auto height = std::max(static_cast<Uint32>(std::lround(kGlowSide * scale.y)), 1u);
    if (width != glow_width_ || height != glow_height_) {
        for (SDL_GPUTexture** texture : {&half_glow_, &smooth_glow_}) {
            SDL_ReleaseGPUTexture(device_, *texture);
            *texture = create_texture(device_, kGlowFormat, kUsage, width, height);
        }
        glow_width_ = width;
        glow_height_ = height;
    }
    draw_to(commands, half_glow_, glow_across_, {glow}, {});
    draw_to(commands, smooth_glow_, glow_down_, {half_glow_}, {});
    const std::uint32_t samples = layer == Layer::Picture ? canvas.samples : 1;
    SDL_GPUGraphicsPipeline*& pipeline = glows_[samples];
    if (!pipeline) {
        pipeline = create_simple_pipeline(device_, vertex_, glow_, kColourFormat, kColours, false, false, samples,
                                          SDL_GPU_COMPAREOP_ALWAYS, Mix::Add);
    }
    draw_to(commands, canvas.surface(layer).colour, pipeline, {smooth_glow_}, {}, SDL_GPU_LOADOP_LOAD);
}

// The picture, by the shadows.
void GxEffects::multiply(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about) {
    SDL_GPUColorTargetInfo colour{};
    colour.texture = canvas.picture.colour;
    colour.load_op = SDL_GPU_LOADOP_LOAD;
    colour.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = canvas.picture.depth;
    depth.load_op = SDL_GPU_LOADOP_LOAD;
    depth.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(commands, &colour, 1, &depth);
    draw(commands, pass, shade_pipeline(canvas.samples), {shadows_}, about);
    SDL_EndGPURenderPass(pass);
}

}  // namespace purple
