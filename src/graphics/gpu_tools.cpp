#include "graphics/gpu_tools.h"

#include <cstring>

namespace purple {

SDL_GPUShader* load_shader(SDL_GPUDevice* device, std::span<const std::uint8_t> code, const char* entry, bool pixel,
                           Uint32 texture_count, Uint32 uniform_count, SDL_GPUShaderFormat format,
                           Uint32 buffer_count) {
    SDL_GPUShaderCreateInfo info{};
    info.code = code.data();
    info.code_size = code.size();
    info.entrypoint = entry;
    info.format = format;
    info.stage = pixel ? SDL_GPU_SHADERSTAGE_FRAGMENT : SDL_GPU_SHADERSTAGE_VERTEX;
    info.num_samplers = texture_count;
    info.num_uniform_buffers = uniform_count;
    info.num_storage_buffers = buffer_count;
    return check(SDL_CreateGPUShader(device, &info), "Could not load a shader");
}

SDL_GPUSampleCount sample_count(std::uint32_t samples) {
    return samples >= 8   ? SDL_GPU_SAMPLECOUNT_8
           : samples >= 4 ? SDL_GPU_SAMPLECOUNT_4
           : samples >= 2 ? SDL_GPU_SAMPLECOUNT_2
                          : SDL_GPU_SAMPLECOUNT_1;
}

SDL_GPUTexture* create_texture(SDL_GPUDevice* device, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage,
                               Uint32 w, Uint32 h, Uint32 levels, std::uint32_t samples) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = usage;
    info.width = w;
    info.height = h;
    info.layer_count_or_depth = 1;
    info.num_levels = levels;
    info.sample_count = sample_count(samples);
    return check(SDL_CreateGPUTexture(device, &info), "Out of graphics memory");
}

void upload_texture(SDL_GPUDevice* device, SDL_GPUTexture* texture, const Image& image, bool mipmaps) {
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = static_cast<Uint32>(image.rgba.size());
    SDL_GPUTransferBuffer* buffer =
        check(SDL_CreateGPUTransferBuffer(device, &info), "Out of graphics memory");
    std::memcpy(check(SDL_MapGPUTransferBuffer(device, buffer, false), "Out of memory"),
                image.rgba.data(), image.rgba.size());
    SDL_UnmapGPUTransferBuffer(device, buffer);
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(device), "The graphics card is not responding");
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureTransferInfo from{};
    from.transfer_buffer = buffer;
    SDL_GPUTextureRegion to{};
    to.texture = texture;
    to.w = image.width;
    to.h = image.height;
    to.d = 1;
    SDL_UploadToGPUTexture(pass, &from, &to, false);
    SDL_EndGPUCopyPass(pass);
    if (mipmaps) SDL_GenerateMipmapsForGPUTexture(commands, texture);
    SDL_ReleaseGPUTransferBuffer(device, buffer);
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
}

SDL_GPUGraphicsPipeline* create_simple_pipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex,
                                                SDL_GPUShader* pixel, SDL_GPUTextureFormat format,
                                                SDL_GPUColorComponentFlags channels, bool on_canvas,
                                                bool write_depth, std::uint32_t samples,
                                                SDL_GPUCompareOp compare, Mix mix) {
    SDL_GPUColorTargetDescription target{};
    target.format = format;
    target.blend_state.enable_color_write_mask = true;
    target.blend_state.color_write_mask = channels;
    if (mix == Mix::Add || mix == Mix::Lighten || mix == Mix::Cover) {
        target.blend_state.enable_blend = true;
        target.blend_state.color_blend_op = target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        target.blend_state.src_color_blendfactor = target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        if (mix == Mix::Lighten) {  // less where there is a lot, so that it never ends up all white
            target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR;
        }
        target.blend_state.dst_color_blendfactor = target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        if (mix == Mix::Cover) target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    } else if (mix == Mix::Double) {
        target.blend_state.enable_blend = true;
        target.blend_state.color_blend_op = target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        target.blend_state.src_color_blendfactor = target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_DST_COLOR;
        target.blend_state.dst_color_blendfactor = target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_COLOR;
    } else if (mix == Mix::Multiply) {
        target.blend_state.enable_blend = true;
        target.blend_state.color_blend_op = target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        target.blend_state.src_color_blendfactor = target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_COLOR;
        target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    }
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = pixel;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.enable_depth_clip = true;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.multisample_state.sample_count = sample_count(samples);
    if (on_canvas) {
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = kDepthFormat;
        info.depth_stencil_state.enable_depth_test = true;
        info.depth_stencil_state.enable_depth_write = write_depth;
        info.depth_stencil_state.compare_op = compare;
    }
    return check(SDL_CreateGPUGraphicsPipeline(device, &info), "Could not set up drawing");
}

}  // namespace purple
