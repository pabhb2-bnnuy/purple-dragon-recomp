#include "renderer/renderer.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <tuple>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers
#endif
#include "shaders/model_pixel.h"
#include "shaders/model_vertex.h"

namespace purple {
namespace {

constexpr SDL_GPUTextureFormat kColourFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr SDL_GPUTextureFormat kDepthFormat = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
constexpr SDL_FColor kBackground{0.09f, 0.06f, 0.15f, 1};

template <typename T>
T* check(T* object, const char* what) {
    if (!object) throw std::runtime_error(std::string(what) + ": " + SDL_GetError());
    return object;
}
void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string(what) + ": " + SDL_GetError());
}

// Match the cbuffers in model.hlsl.
struct FrameUniforms {
    Mat4 view_projection;
    Mat4 view;
};
struct SurfaceUniforms {
    std::array<float, 4> colour;
    Vec3 light_direction;
    float alpha_cutoff;
    float environment_map;
    float padding[3];
};

struct PipelineKey {
    Blend blend;
    Cull cull;
    bool depth_write;
    bool depth_test;
    auto operator<=>(const PipelineKey&) const = default;
};

struct Batch {
    Uint32 first_index = 0;
    Uint32 index_count = 0;
    Sint32 first_vertex = 0;
    SDL_GPUTexture* texture = nullptr;
    Material material;
};

}  // namespace

struct Renderer::Impl {
    SDL_Window* window = nullptr;
    SDL_GPUDevice* device = nullptr;
    bool window_claimed = false;
    SDL_GPUSampleCount samples = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUShader* vertex_shader = nullptr;
    SDL_GPUShader* pixel_shader = nullptr;
    std::array<SDL_GPUSampler*, 4> samplers{};  // by clamp_u + 2 * clamp_v
    std::map<PipelineKey, SDL_GPUGraphicsPipeline*> pipelines;

    Uint32 width = 0, height = 0;
    SDL_GPUTexture* multisampled = nullptr;  // null when samples is 1
    SDL_GPUTexture* picture = nullptr;
    SDL_GPUTexture* depth = nullptr;

    SDL_GPUBuffer* vertices = nullptr;
    SDL_GPUBuffer* indices = nullptr;
    std::vector<SDL_GPUTexture*> textures;
    std::vector<Batch> batches;

    ~Impl() {
        if (!device) return;
        SDL_WaitForGPUIdle(device);
        release_model();
        release_targets();
        for (const auto& [key, pipeline] : pipelines) {
            SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
        }
        for (SDL_GPUSampler* sampler : samplers) SDL_ReleaseGPUSampler(device, sampler);
        SDL_ReleaseGPUShader(device, vertex_shader);
        SDL_ReleaseGPUShader(device, pixel_shader);
        if (window_claimed) SDL_ReleaseWindowFromGPUDevice(device, window);
        SDL_DestroyGPUDevice(device);
    }

    void release_model() {
        SDL_ReleaseGPUBuffer(device, vertices);
        SDL_ReleaseGPUBuffer(device, indices);
        for (SDL_GPUTexture* texture : textures) SDL_ReleaseGPUTexture(device, texture);
        vertices = indices = nullptr;
        textures.clear();
        batches.clear();
    }

    void release_targets() {
        for (SDL_GPUTexture** target : {&multisampled, &picture, &depth}) {
            SDL_ReleaseGPUTexture(device, *target);
            *target = nullptr;
        }
    }

    SDL_GPUShader* create_shader(std::span<const std::uint8_t> code, SDL_GPUShaderStage stage) {
        const bool pixel = stage == SDL_GPU_SHADERSTAGE_FRAGMENT;
        SDL_GPUShaderCreateInfo info{};
        info.code = code.data();
        info.code_size = code.size();
        info.entrypoint = pixel ? "pixel_main" : "vertex_main";
        info.format = SDL_GPU_SHADERFORMAT_DXIL;
        info.stage = stage;
        info.num_samplers = pixel ? 1 : 0;
        info.num_uniform_buffers = 1;
        return check(SDL_CreateGPUShader(device, &info), "Could not load a shader");
    }

    SDL_GPUTexture* create_target(SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage,
                                  SDL_GPUSampleCount count) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = usage;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = count;
        return check(SDL_CreateGPUTexture(device, &info), "Could not create a picture");
    }

    void resize(Uint32 new_width, Uint32 new_height) {
        if (width == new_width && height == new_height) return;
        release_targets();
        width = new_width;
        height = new_height;
        if (samples != SDL_GPU_SAMPLECOUNT_1) {
            multisampled =
                create_target(kColourFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, samples);
        }
        picture = create_target(kColourFormat,
                                SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                SDL_GPU_SAMPLECOUNT_1);
        depth = create_target(kDepthFormat, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, samples);
    }

    SDL_GPUGraphicsPipeline* pipeline_for(const Material& material) {
        const PipelineKey key{material.blend, material.cull, material.depth_write,
                              material.depth_test};
        SDL_GPUGraphicsPipeline*& pipeline = pipelines[key];
        if (pipeline) return pipeline;

        SDL_GPUVertexBufferDescription buffer{};
        buffer.pitch = sizeof(ModelVertex);
        buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        const std::array<SDL_GPUVertexAttribute, 4> attributes{{
            {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(ModelVertex, position)},
            {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(ModelVertex, normal)},
            {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(ModelVertex, uv)},
            {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(ModelVertex, colour)},
        }};

        SDL_GPUColorTargetDescription target{};
        target.format = kColourFormat;
        SDL_GPUColorTargetBlendState& blend = target.blend_state;
        blend.enable_blend = true;
        blend.color_blend_op = blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        switch (material.blend) {
        case Blend::Add:
            blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            break;
        case Blend::Subtract:
            blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blend.color_blend_op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
            break;
        case Blend::Alpha:
            blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            break;
        }

        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex_shader;
        info.fragment_shader = pixel_shader;
        info.vertex_input_state.vertex_buffer_descriptions = &buffer;
        info.vertex_input_state.num_vertex_buffers = 1;
        info.vertex_input_state.vertex_attributes = attributes.data();
        info.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(attributes.size());
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_CLOCKWISE;
        info.rasterizer_state.cull_mode = material.cull == Cull::None   ? SDL_GPU_CULLMODE_NONE
                                          : material.cull == Cull::Back ? SDL_GPU_CULLMODE_BACK
                                                                        : SDL_GPU_CULLMODE_FRONT;
        info.rasterizer_state.enable_depth_clip = true;
        info.multisample_state.sample_count = samples;
        info.depth_stencil_state.enable_depth_test = true;
        info.depth_stencil_state.enable_depth_write = material.depth_write;
        info.depth_stencil_state.compare_op =
            material.depth_test ? SDL_GPU_COMPAREOP_LESS_OR_EQUAL : SDL_GPU_COMPAREOP_ALWAYS;
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        info.target_info.depth_stencil_format = kDepthFormat;
        info.target_info.has_depth_stencil_target = true;
        pipeline = check(SDL_CreateGPUGraphicsPipeline(device, &info),
                         "Could not set up the graphics card for a material");
        return pipeline;
    }

    // Runs `record` with a copy pass, and hands it the GPU a copy of `data` to read from.
    template <typename Record>
    void upload(std::span<const std::uint8_t> data, Record record) {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = static_cast<Uint32>(data.size());
        SDL_GPUTransferBuffer* staging =
            check(SDL_CreateGPUTransferBuffer(device, &info), "Out of graphics memory");
        std::memcpy(check(SDL_MapGPUTransferBuffer(device, staging, false), "Out of memory"),
                    data.data(), data.size());
        SDL_UnmapGPUTransferBuffer(device, staging);
        SDL_GPUCommandBuffer* commands =
            check(SDL_AcquireGPUCommandBuffer(device), "The graphics card is not responding");
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        record(commands, pass, staging);
        SDL_ReleaseGPUTransferBuffer(device, staging);
        check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
    }

    SDL_GPUBuffer* create_buffer(SDL_GPUBufferUsageFlags usage,
                                 std::span<const std::uint8_t> data) {
        SDL_GPUBufferCreateInfo info{};
        info.usage = usage;
        info.size = static_cast<Uint32>(data.size());
        SDL_GPUBuffer* buffer = check(SDL_CreateGPUBuffer(device, &info), "Out of graphics memory");
        upload(data, [&](SDL_GPUCommandBuffer*, SDL_GPUCopyPass* pass, SDL_GPUTransferBuffer* from) {
            const SDL_GPUTransferBufferLocation source{from, 0};
            const SDL_GPUBufferRegion target{buffer, 0, info.size};
            SDL_UploadToGPUBuffer(pass, &source, &target, false);
            SDL_EndGPUCopyPass(pass);
        });
        return buffer;
    }

    SDL_GPUTexture* create_texture(const Image& image) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = kColourFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = image.width;
        info.height = image.height;
        info.layer_count_or_depth = 1;
        for (Uint32 side = std::max(image.width, image.height); side > 0; side /= 2) {
            ++info.num_levels;
        }
        SDL_GPUTexture* texture =
            check(SDL_CreateGPUTexture(device, &info), "Out of graphics memory");
        textures.push_back(texture);
        upload(image.rgba, [&](SDL_GPUCommandBuffer* commands, SDL_GPUCopyPass* pass,
                               SDL_GPUTransferBuffer* from) {
            SDL_GPUTextureTransferInfo source{};
            source.transfer_buffer = from;
            SDL_GPUTextureRegion target{};
            target.texture = texture;
            target.w = image.width;
            target.h = image.height;
            target.d = 1;
            SDL_UploadToGPUTexture(pass, &source, &target, false);
            SDL_EndGPUCopyPass(pass);
            if (info.num_levels > 1) SDL_GenerateMipmapsForGPUTexture(commands, texture);
        });
        return texture;
    }

    void draw_scene(SDL_GPUCommandBuffer* commands, const Camera& camera) {
        SDL_GPUColorTargetInfo colour{};
        colour.clear_color = kBackground;
        colour.load_op = SDL_GPU_LOADOP_CLEAR;
        if (multisampled) {
            colour.texture = multisampled;
            colour.resolve_texture = picture;
            colour.store_op = SDL_GPU_STOREOP_RESOLVE;
        } else {
            colour.texture = picture;
            colour.store_op = SDL_GPU_STOREOP_STORE;
        }
        SDL_GPUDepthStencilTargetInfo depth_target{};
        depth_target.texture = depth;
        depth_target.clear_depth = 1;
        depth_target.load_op = SDL_GPU_LOADOP_CLEAR;
        depth_target.store_op = SDL_GPU_STOREOP_DONT_CARE;
        depth_target.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        depth_target.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;

        const FrameUniforms frame{camera.projection * camera.view, camera.view};
        SDL_PushGPUVertexUniformData(commands, 0, &frame, sizeof frame);

        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &colour, 1, &depth_target);
        if (!batches.empty()) {
            const SDL_GPUBufferBinding vertex_binding{vertices, 0};
            const SDL_GPUBufferBinding index_binding{indices, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vertex_binding, 1);
            SDL_BindGPUIndexBuffer(pass, &index_binding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        }
        for (const Batch& batch : batches) {
            const Material& material = batch.material;
            SDL_BindGPUGraphicsPipeline(pass, pipeline_for(material));
            const SDL_GPUTextureSamplerBinding texture{
                batch.texture, samplers[(material.clamp_u ? 1u : 0u) + (material.clamp_v ? 2u : 0u)]};
            SDL_BindGPUFragmentSamplers(pass, 0, &texture, 1);
            const SurfaceUniforms surface{material.colour,
                                          normalise({0.4f, 0.8f, -0.5f}),
                                          material.alpha_cutoff,
                                          material.environment_map ? 1.0f : 0.0f,
                                          {}};
            SDL_PushGPUFragmentUniformData(commands, 0, &surface, sizeof surface);
            SDL_DrawGPUIndexedPrimitives(pass, batch.index_count, 1, batch.first_index,
                                         batch.first_vertex, 0);
        }
        SDL_EndGPURenderPass(pass);
    }
};

Renderer::Renderer(SDL_Window* window) : impl_(std::make_unique<Impl>()) {
    Impl& r = *impl_;
    r.window = window;
    r.device = check(SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_DXIL, false, nullptr),
                     "Could not start Direct3D 12");
    check(SDL_ClaimWindowForGPUDevice(r.device, window), "Could not draw in the window");
    r.window_claimed = true;
    if (SDL_GPUTextureSupportsSampleCount(r.device, kColourFormat, SDL_GPU_SAMPLECOUNT_4) &&
        SDL_GPUTextureSupportsSampleCount(r.device, kDepthFormat, SDL_GPU_SAMPLECOUNT_4)) {
        r.samples = SDL_GPU_SAMPLECOUNT_4;
    }
    r.vertex_shader = r.create_shader(k_model_vertex, SDL_GPU_SHADERSTAGE_VERTEX);
    r.pixel_shader = r.create_shader(k_model_pixel, SDL_GPU_SHADERSTAGE_FRAGMENT);
    for (std::size_t i = 0; i < r.samplers.size(); ++i) {
        const auto address = [](bool clamp) {
            return clamp ? SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE
                         : SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        };
        SDL_GPUSamplerCreateInfo info{};
        info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
        info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        info.address_mode_u = address(i & 1);
        info.address_mode_v = address(i & 2);
        info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        info.max_lod = 1000;
        info.enable_anisotropy = true;
        info.max_anisotropy = 16;
        r.samplers[i] = check(SDL_CreateGPUSampler(r.device, &info), "Could not set up textures");
    }
}

Renderer::~Renderer() = default;

bool Renderer::set_vsync(bool enabled) {
    SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_VSYNC;
    if (!enabled) {
        // Immediate shows each frame at once; mailbox is the next best thing without a limit.
        mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
        if (!SDL_WindowSupportsGPUPresentMode(impl_->device, impl_->window, mode)) {
            mode = SDL_GPU_PRESENTMODE_MAILBOX;
        }
        if (!SDL_WindowSupportsGPUPresentMode(impl_->device, impl_->window, mode)) return false;
    }
    return SDL_SetGPUSwapchainParameters(impl_->device, impl_->window,
                                         SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode);
}

void Renderer::set_model(const Model& model, const Assets& assets) {
    Impl& r = *impl_;
    r.release_model();

    std::vector<Material> materials;
    std::vector<SDL_GPUTexture*> material_textures;
    std::map<std::string, SDL_GPUTexture*> loaded;
    for (const std::string& name : model.materials) {
        materials.push_back(assets.material(name));
        const std::string& texture_name = materials.back().texture;
        const auto [it, is_new] = loaded.try_emplace(texture_name, nullptr);
        if (is_new) {
            // Like the game, use plain white for a texture that does not exist.
            const auto image = assets.texture(texture_name);
            it->second = r.create_texture(image ? *image : Image{1, 1, {255, 255, 255, 255}});
        }
        material_textures.push_back(it->second);
    }

    std::vector<ModelVertex> vertices;
    std::vector<std::uint32_t> indices;
    for (const ModelMesh& mesh : model.meshes) {
        if (mesh.indices.empty()) continue;
        Batch batch;
        batch.first_index = static_cast<Uint32>(indices.size());
        batch.index_count = static_cast<Uint32>(mesh.indices.size());
        batch.first_vertex = static_cast<Sint32>(vertices.size());
        batch.material = materials[mesh.material];
        batch.texture = material_textures[mesh.material];
        r.batches.push_back(std::move(batch));
        vertices.insert(vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
        indices.insert(indices.end(), mesh.indices.begin(), mesh.indices.end());
    }
    if (r.batches.empty()) return;

    // Glows and shadows go on top of the solid surfaces.
    std::stable_partition(r.batches.begin(), r.batches.end(), [](const Batch& batch) {
        return batch.material.blend == Blend::Alpha;
    });
    const auto as_bytes = [](const auto& items) {
        return std::span(reinterpret_cast<const std::uint8_t*>(items.data()),
                         items.size() * sizeof items[0]);
    };
    r.vertices = r.create_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, as_bytes(vertices));
    r.indices = r.create_buffer(SDL_GPU_BUFFERUSAGE_INDEX, as_bytes(indices));
}

void Renderer::draw(const Camera& camera) {
    Impl& r = *impl_;
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(r.device), "The graphics card is not responding");
    SDL_GPUTexture* screen = nullptr;
    Uint32 width = 0, height = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, r.window, &screen, &width, &height)) {
        SDL_CancelGPUCommandBuffer(commands);
        check(false, "Could not draw in the window");
    }
    if (screen) {
        r.resize(width, height);
        r.draw_scene(commands, camera);
        SDL_GPUBlitInfo blit{};
        blit.source.texture = r.picture;
        blit.source.w = r.width;
        blit.source.h = r.height;
        blit.destination.texture = screen;
        blit.destination.w = width;
        blit.destination.h = height;
        blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
        blit.filter = SDL_GPU_FILTER_LINEAR;
        SDL_BlitGPUTexture(commands, &blit);
    }
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
}

Image Renderer::read_picture() {
    Impl& r = *impl_;
    if (!r.picture) throw std::runtime_error("Nothing has been drawn yet");
    Image image{r.width, r.height, {}};
    image.rgba.resize(std::size_t{r.width} * r.height * 4);

    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = static_cast<Uint32>(image.rgba.size());
    SDL_GPUTransferBuffer* staging =
        check(SDL_CreateGPUTransferBuffer(r.device, &info), "Out of graphics memory");
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(r.device), "The graphics card is not responding");
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureRegion source{};
    source.texture = r.picture;
    source.w = r.width;
    source.h = r.height;
    source.d = 1;
    SDL_GPUTextureTransferInfo target{};
    target.transfer_buffer = staging;
    SDL_DownloadFromGPUTexture(pass, &source, &target);
    SDL_EndGPUCopyPass(pass);
    SDL_GPUFence* fence = check(SDL_SubmitGPUCommandBufferAndAcquireFence(commands),
                                "The graphics card is not responding");
    SDL_WaitForGPUFences(r.device, true, &fence, 1);
    SDL_ReleaseGPUFence(r.device, fence);
    std::memcpy(image.rgba.data(),
                check(SDL_MapGPUTransferBuffer(r.device, staging, false), "Out of memory"),
                image.rgba.size());
    SDL_UnmapGPUTransferBuffer(r.device, staging);
    SDL_ReleaseGPUTransferBuffer(r.device, staging);
    return image;
}

}  // namespace purple
