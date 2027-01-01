#include "graphics/gx_effects.h"

#include <algorithm>
#include <array>
#include <span>

#include "graphics/gpu_tools.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers

#include "shaders/copy_vertex_main.h"
#include "shaders/effects_distance_main.h"
#include "shaders/effects_many_distance_main.h"
#include "shaders/effects_shade_main.h"
#include "shaders/effects_shadow_main.h"
#include "shaders/effects_smooth_main.h"

namespace purple {
namespace {

constexpr SDL_GPUTextureFormat kDistanceFormat = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
constexpr SDL_GPUTextureFormat kShadowFormat = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
constexpr SDL_GPUColorComponentFlags kColours =
    SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;

}  // namespace

GxEffects::~GxEffects() {
    for (SDL_GPUTexture* texture : {distances_, rough_, shadows_, nothing_}) {
        SDL_ReleaseGPUTexture(device_, texture);
    }
    for (SDL_GPUGraphicsPipeline* pipeline : {distance_, many_distance_, shadow_, smooth_}) {
        SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    }
    for (const auto& [samples, pipeline] : shades_) SDL_ReleaseGPUGraphicsPipeline(device_, pipeline);
    for (SDL_GPUShader* shader : {vertex_, shade_}) SDL_ReleaseGPUShader(device_, shader);
    SDL_ReleaseGPUSampler(device_, sampler_);
}

void GxEffects::get_ready(Uint32 width, Uint32 height) {
    if (!vertex_) {
        vertex_ = load_shader(device_, k_copy_vertex_main, "vertex_main", false, 0, 1);
        shade_ = load_shader(device_, k_effects_shade_main, "shade_main", true, kTextureCount, 1);
        const auto create = [&](std::span<const std::uint8_t> code, const char* entry,
                                SDL_GPUTextureFormat format) {
            SDL_GPUShader* const shader = load_shader(device_, code, entry, true, kTextureCount, 1);
            SDL_GPUGraphicsPipeline* const pipeline =
                create_simple_pipeline(device_, vertex_, shader, format, SDL_GPU_COLORCOMPONENT_R, false, false);
            SDL_ReleaseGPUShader(device_, shader);
            return pipeline;
        };
        distance_ = create(k_effects_distance_main, "distance_main", kDistanceFormat);
        many_distance_ = create(k_effects_many_distance_main, "many_distance_main", kDistanceFormat);
        shadow_ = create(k_effects_shadow_main, "shadow_main", kShadowFormat);
        smooth_ = create(k_effects_smooth_main, "smooth_main", kShadowFormat);
        SDL_GPUSamplerCreateInfo plain{};
        plain.min_filter = plain.mag_filter = SDL_GPU_FILTER_LINEAR;
        plain.address_mode_u = plain.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler_ = check(SDL_CreateGPUSampler(device_, &plain), "Could not set up textures");
        nothing_ = create_texture(device_, kShadowFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
    }
    if (width == width_ && height == height_) return;
    for (SDL_GPUTexture* texture : {distances_, rough_, shadows_}) SDL_ReleaseGPUTexture(device_, texture);
    constexpr SDL_GPUTextureUsageFlags kUsage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    distances_ = create_texture(device_, kDistanceFormat, kUsage, width, height);
    rough_ = create_texture(device_, kShadowFormat, kUsage, width, height);
    shadows_ = create_texture(device_, kShadowFormat, kUsage, width, height);
    width_ = width;
    height_ = height;
}

SDL_GPUGraphicsPipeline* GxEffects::shade_pipeline(std::uint32_t samples) {
    SDL_GPUGraphicsPipeline*& pipeline = shades_[samples];
    if (!pipeline) {  // not on the sky, which is as far as it can be
        pipeline = create_simple_pipeline(device_, vertex_, shade_, kColourFormat, kColours, true, false, samples,
                                          SDL_GPU_COMPAREOP_GREATER, true);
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
                        std::initializer_list<SDL_GPUTexture*> textures, const About& about) const {
    SDL_GPUColorTargetInfo info{};
    info.texture = target;
    info.load_op = SDL_GPU_LOADOP_DONT_CARE;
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
                      const About& about) {
    measure(commands, canvas, about);
    draw_to(commands, rough_, shadow_, {distances_}, about);
    draw_to(commands, shadows_, smooth_, {distances_, rough_, flat}, about);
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
