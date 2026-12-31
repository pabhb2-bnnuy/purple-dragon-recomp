#include "graphics/gx_sender.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "graphics/gpu_tools.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers

#include "shaders/copy_pixel_main.h"
#include "shaders/copy_show_main.h"
#include "shaders/copy_vertex_main.h"

namespace purple {
namespace {

// Beyond this, the canvas would be too much for most graphics cards. It is 7680 pixels across.
constexpr float kLargestScale = 12;

// The part of a window that a picture with that shape takes: as big as fits, and black around it.
SDL_GPUViewport place_in_window(Uint32 width, Uint32 height, float shape) {
    const auto w = static_cast<float>(width), h = static_cast<float>(height);
    const float fit = std::min(w / shape, h);
    return {(w - fit * shape) / 2, (h - fit) / 2, fit * shape, fit, 0, 1};
}

}  // namespace

GxSender::GxSender(SDL_GPUDevice* device, SDL_Window* window) : device_(device), window_(window) {
    SDL_GPUShader* const vertex = load_shader(device, k_copy_vertex_main, "vertex_main", false, 0, 1);
    SDL_GPUShader* const pixel = load_shader(device, k_copy_pixel_main, "pixel_main", true, kTextureCount, 1);
    constexpr SDL_GPUColorComponentFlags kAll = 15;
    copy_pipeline_ = create_simple_pipeline(device, vertex, pixel, kColourFormat, kAll, false, false);
    SDL_GPUShader* const show = load_shader(device, k_copy_show_main, "show_main", true, kTextureCount, 1);
    show_pipeline_ = create_simple_pipeline(
        device, vertex, show, SDL_GetGPUSwapchainTextureFormat(device, window), kAll, false, false);
    SDL_ReleaseGPUShader(device, vertex);
    SDL_ReleaseGPUShader(device, pixel);
    SDL_ReleaseGPUShader(device, show);
    SDL_GPUSamplerCreateInfo plain{};
    plain.min_filter = plain.mag_filter = SDL_GPU_FILTER_LINEAR;
    plain.address_mode_u = plain.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler_ = check(SDL_CreateGPUSampler(device, &plain), "Could not set up textures");
    white_ = create_texture(device, kColourFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
    upload_texture(device, white_, {1, 1, {255, 255, 255, 255}}, false);
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    window_width_ = static_cast<Uint32>(w);
    window_height_ = static_cast<Uint32>(h);
}

GxSender::~GxSender() {
    try {
        worker_.finish();
    } catch (const std::exception&) {
        // Someone else has already been told, or it does not matter any more.
    }
    for (SDL_GPUTexture* texture : frame_.discarded) SDL_ReleaseGPUTexture(device_, texture);
    SDL_ReleaseGPUTexture(device_, white_);
    SDL_ReleaseGPUSampler(device_, sampler_);
    SDL_ReleaseGPUGraphicsPipeline(device_, copy_pipeline_);
    SDL_ReleaseGPUGraphicsPipeline(device_, show_pipeline_);
    SDL_ReleaseGPUBuffer(device_, vertex_buffer_);
    SDL_ReleaseGPUBuffer(device_, index_buffer_);
    SDL_ReleaseGPUTransferBuffer(device_, shape_staging_.buffer);
    SDL_ReleaseGPUTransferBuffer(device_, texture_staging_.buffer);
}

void GxSender::set_view(const GxView& view) {
    view_ = view;
    view_.shape = std::clamp(view.shape, 0.1f, 10.0f);
}

Scale GxSender::wanted_scale() const {
    const bool own_size = view_.width != 0 && view_.height != 0;
    const SDL_GPUViewport place = place_in_window(own_size ? view_.width : window_width_,
                                                  own_size ? view_.height : window_height_, view_.shape);
    const auto samples = static_cast<float>(view_.samples);
    return {std::clamp(place.w * samples / kCanvasWidth, 0.25f, kLargestScale),
            std::clamp(place.h * samples / kPictureHeight, 0.25f, kLargestScale)};
}

void GxSender::send(GxFrame& frame) {
    worker_.finish();
    std::swap(frame, frame_);
    worker_.add([this] { draw_and_show(); });
}

void GxSender::draw_and_show() {
    const std::uint64_t start = SDL_GetTicksNS();
    upload_textures();
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    draw_items(commands);
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
    // Anything sent together with the window's picture waits until the monitor lets go of it. This
    // way the graphics card can already draw meanwhile.
    commands = check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    const std::uint64_t drawn = SDL_GetTicksNS();
    SDL_GPUTexture* screen = nullptr;
    Uint32 w = 0, h = 0;
    check(SDL_WaitAndAcquireGPUSwapchainTexture(commands, window_, &screen, &w, &h),
          "Could not draw in the window");
    const std::uint64_t acquired = SDL_GetTicksNS();
    if (screen) {
        const SDL_GPUViewport place = place_in_window(w, h, view_.shape);
        copy_picture(commands, show_pipeline_, frame_.shown, {0, 0, 1, 1}, screen, 1, &place);
        window_width_ = w;
        window_height_ = h;
    }
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
    for (SDL_GPUTexture* texture : frame_.discarded) SDL_ReleaseGPUTexture(device_, texture);
    frame_.discarded.clear();
    wait_time_ = wait_time_ + static_cast<double>(acquired - drawn) / 1e9;
    send_time_ = send_time_ + static_cast<double>(SDL_GetTicksNS() - acquired + drawn - start) / 1e9;
}

SDL_Rect GxSender::in_pixels(const std::array<float, 4>& area) const {
    const Canvas& canvas = frame_.canvas;
    const float left = std::clamp(area[0] * canvas.scale.x, 0.0f, static_cast<float>(canvas.width));
    const float top = std::clamp(area[1] * canvas.scale.y, 0.0f, static_cast<float>(canvas.height));
    const float right = std::clamp((area[0] + area[2]) * canvas.scale.x, left, static_cast<float>(canvas.width));
    const float bottom = std::clamp((area[1] + area[3]) * canvas.scale.y, top, static_cast<float>(canvas.height));
    const int x = static_cast<int>(std::lround(left)), y = static_cast<int>(std::lround(top));
    return {x, y, static_cast<int>(std::lround(right)) - x, static_cast<int>(std::lround(bottom)) - y};
}

void GxSender::copy_picture(SDL_GPUCommandBuffer* commands, SDL_GPUGraphicsPipeline* pipeline,
                  SDL_GPUTexture* from, const Float4& part, SDL_GPUTexture* to,
                  std::uint32_t channels, const SDL_GPUViewport* place, bool clear) {
    SDL_GPUColorTargetInfo target{};
    target.texture = to;
    target.load_op = clear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    target.clear_color = {0, 0, 0, 1};
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
    if (from) {
        SDL_BindGPUGraphicsPipeline(pass, pipeline);
        if (place) SDL_SetGPUViewport(pass, place);
        std::array<SDL_GPUTextureSamplerBinding, kTextureCount> bindings;
        bindings.fill({white_, sampler_});
        bindings[0].texture = from;
        SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
        const struct { Float4 source; float depth; } vertex{part, 0};
        const struct { Float4 colour; std::uint32_t channels; } pixel{{}, channels};
        SDL_PushGPUVertexUniformData(commands, 0, &vertex, sizeof vertex);
        SDL_PushGPUFragmentUniformData(commands, 0, &pixel, sizeof pixel);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    }
    SDL_EndGPURenderPass(pass);
}

// Close it with SDL_UnmapGPUTransferBuffer.
std::uint8_t* GxSender::open(Staging& staging, std::size_t size) {
    if (size > staging.room) {
        SDL_ReleaseGPUTransferBuffer(device_, staging.buffer);
        staging.room = size * 2;
        const SDL_GPUTransferBufferCreateInfo info{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                                   static_cast<Uint32>(staging.room), 0};
        staging.buffer = check(SDL_CreateGPUTransferBuffer(device_, &info), "Out of graphics memory");
    }
    // Another part of memory each time, if the graphics card may still be reading the last one.
    return static_cast<std::uint8_t*>(check(SDL_MapGPUTransferBuffer(device_, staging.buffer, true), "Out of memory"));
}

// This cannot go with the commands that draw: to make the smaller copies, SDL uses textures one by
// one, and all the others have to be in groups of the same size (see kTextureCount).
void GxSender::upload_textures() {
    if (frame_.uploads.empty()) return;
    // Direct3D wants rows to start every 256 bytes, and images every 512.
    const auto row_pixels = [](const Image& image) { return (image.width + 63) / 64 * 64; };
    std::vector<std::size_t> places;
    std::size_t size = 0;
    for (const TextureUpload& upload : frame_.uploads) {
        places.push_back(size);
        size += (std::size_t{row_pixels(upload.image)} * 4 * upload.image.height + 511) / 512 * 512;
    }
    std::uint8_t* const to = open(texture_staging_, size);
    for (std::size_t i = 0; i < places.size(); ++i) {
        const Image& image = frame_.uploads[i].image;
        const std::size_t row = std::size_t{image.width} * 4, step = std::size_t{row_pixels(image)} * 4;
        for (std::size_t y = 0; y < image.height; ++y) {
            std::memcpy(to + places[i] + y * step, image.rgba.data() + y * row, row);
        }
    }
    SDL_UnmapGPUTransferBuffer(device_, texture_staging_.buffer);
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    for (std::size_t i = 0; i < places.size(); ++i) {
        const Image& image = frame_.uploads[i].image;
        const SDL_GPUTextureTransferInfo from{texture_staging_.buffer, static_cast<Uint32>(places[i]),
                                              row_pixels(image), image.height};
        SDL_GPUTextureRegion region{};
        region.texture = frame_.uploads[i].texture;
        region.w = image.width;
        region.h = image.height;
        region.d = 1;
        SDL_UploadToGPUTexture(pass, &from, &region, false);
    }
    SDL_EndGPUCopyPass(pass);
    for (const TextureUpload& upload : frame_.uploads) {
        if (upload.mipmaps) SDL_GenerateMipmapsForGPUTexture(commands, upload.texture);
    }
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
    frame_.uploads.clear();
}

void GxSender::upload_shapes(SDL_GPUCommandBuffer* commands) {
    if (frame_.shapes.indices.size() == 0) return;
    const std::size_t plain_bytes = frame_.shapes.vertices.bytes();
    const std::size_t vertex_bytes = plain_bytes + frame_.shapes.wide_vertices.bytes();
    const std::size_t index_bytes = frame_.shapes.indices.bytes();
    const auto grow = [&](SDL_GPUBuffer*& buffer, std::size_t& room, std::size_t need,
                          SDL_GPUBufferUsageFlags usage) {
        if (need <= room) return;
        SDL_ReleaseGPUBuffer(device_, buffer);
        room = need * 2;
        const SDL_GPUBufferCreateInfo info{usage, static_cast<Uint32>(room), 0};
        buffer = check(SDL_CreateGPUBuffer(device_, &info), "Out of graphics memory");
    };
    grow(vertex_buffer_, vertex_room_, vertex_bytes, SDL_GPU_BUFFERUSAGE_VERTEX);
    grow(index_buffer_, index_room_, index_bytes, SDL_GPU_BUFFERUSAGE_INDEX);
    std::uint8_t* const to = open(shape_staging_, vertex_bytes + index_bytes);
    std::memcpy(to, frame_.shapes.vertices.data(), plain_bytes);
    std::memcpy(to + plain_bytes, frame_.shapes.wide_vertices.data(), frame_.shapes.wide_vertices.bytes());
    std::memcpy(to + vertex_bytes, frame_.shapes.indices.data(), index_bytes);
    SDL_UnmapGPUTransferBuffer(device_, shape_staging_.buffer);
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    const SDL_GPUTransferBufferLocation vertex_from{shape_staging_.buffer, 0};
    const SDL_GPUTransferBufferLocation index_from{shape_staging_.buffer, static_cast<Uint32>(vertex_bytes)};
    const SDL_GPUBufferRegion vertex_to{vertex_buffer_, 0, static_cast<Uint32>(vertex_bytes)};
    const SDL_GPUBufferRegion index_to{index_buffer_, 0, static_cast<Uint32>(index_bytes)};
    SDL_UploadToGPUBuffer(pass, &vertex_from, &vertex_to, true);
    SDL_UploadToGPUBuffer(pass, &index_from, &index_to, true);
    SDL_EndGPUCopyPass(pass);
}

void GxSender::draw_items(SDL_GPUCommandBuffer* commands) {
    upload_shapes(commands);
    const Canvas& canvas = frame_.canvas;
    SDL_GPURenderPass* pass = nullptr;
    constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    std::size_t bound_matrices = kNone, bound_transform = kNone, bound_pixels = kNone;
    // What the pass is using. SDL does not notice when it is given the same again.
    SDL_GPUGraphicsPipeline* bound_pipeline = nullptr;
    SDL_Rect bound_area{};
    SDL_GPUViewport bound_viewport{};
    const Item* bound_textures = nullptr;
    enum { Nothing, Plain, Wide } bound_shapes = Nothing;
    const auto begin = [&] {
        if (pass) return;
        SDL_GPUColorTargetInfo colour{};
        colour.texture = canvas.colour;
        colour.load_op = frame_.canvas_is_new ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        colour.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPUDepthStencilTargetInfo depth{};
        depth.texture = canvas.depth;
        depth.clear_depth = 1;
        depth.load_op = frame_.canvas_is_new ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        depth.store_op = SDL_GPU_STOREOP_STORE;
        frame_.canvas_is_new = false;
        pass = SDL_BeginGPURenderPass(commands, &colour, 1, &depth);
        bound_pipeline = nullptr;
        bound_area = {};
        bound_viewport = {};
        bound_textures = nullptr;
        bound_shapes = Nothing;
    };
    const auto end = [&] {
        if (pass) SDL_EndGPURenderPass(pass);
        pass = nullptr;
    };
    if (frame_.canvas_is_new) begin();
    for (const Item& item : frame_.items) {
        if (item.kind == Item::Join) {
            end();
            for (const Item::Part& part : item.parts) {
                copy_picture(commands, copy_pipeline_, part.texture, {0, 0, 1, 1}, item.target, 0, &part.place,
                             &part == item.parts.data());
            }
            bound_matrices = bound_transform = bound_pixels = kNone;
            continue;
        }
        if (item.kind == Item::Copy) {
            end();
            const Float4 part{item.area[0] / kCanvasWidth, item.area[1] / kCanvasHeight,
                              item.area[2] / kCanvasWidth, item.area[3] / kCanvasHeight};
            copy_picture(commands, copy_pipeline_, canvas.colour, part, item.target, item.channels, nullptr);
            bound_matrices = bound_transform = bound_pixels = kNone;
            continue;
        }
        if (item.logic) {
            end();
            copy_picture(commands, copy_pipeline_, canvas.colour, {0, 0, 1, 1}, canvas.copy, 0, nullptr);
            bound_matrices = bound_transform = bound_pixels = kNone;
        }
        begin();
        const SDL_Rect area = in_pixels(item.area);
        if (area.w <= 0 || area.h <= 0) continue;
        if (!SDL_RectsEqual(&area, &bound_area)) SDL_SetGPUScissor(pass, &area);
        bound_area = area;
        if (item.kind == Item::Fill) {
            const SDL_GPUViewport all{0, 0, static_cast<float>(canvas.width), static_cast<float>(canvas.height), 0, 1};
            SDL_SetGPUViewport(pass, &all);
            SDL_BindGPUGraphicsPipeline(pass, item.pipeline);
            bound_pipeline = item.pipeline;
            bound_viewport = {};
            bound_shapes = Nothing;  // SDL sets them up for the pipeline that draws next
            const struct { Float4 source; float depth; } vertex{{}, item.depth};
            const struct { Float4 colour; std::uint32_t channels; } pixel{item.colour, 0};
            SDL_PushGPUVertexUniformData(commands, 0, &vertex, sizeof vertex);
            SDL_PushGPUFragmentUniformData(commands, 0, &pixel, sizeof pixel);
            SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
            bound_matrices = bound_transform = bound_pixels = kNone;
            continue;
        }
        SDL_GPUViewport viewport = item.viewport;
        viewport.x *= canvas.scale.x;
        viewport.y *= canvas.scale.y;
        viewport.w *= canvas.scale.x;
        viewport.h *= canvas.scale.y;
        if (std::memcmp(&viewport, &bound_viewport, sizeof viewport) != 0) SDL_SetGPUViewport(pass, &viewport);
        bound_viewport = viewport;
        if (bound_pipeline != item.pipeline) {
            SDL_BindGPUGraphicsPipeline(pass, item.pipeline);
            bound_pipeline = item.pipeline;
        }
        if (bound_shapes != (item.wide ? Wide : Plain)) {
            const SDL_GPUBufferBinding index{index_buffer_, 0};
            const SDL_GPUBufferBinding vertex{
                vertex_buffer_, item.wide ? static_cast<Uint32>(frame_.shapes.vertices.bytes()) : 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
            if (bound_shapes == Nothing) SDL_BindGPUIndexBuffer(pass, &index, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            bound_shapes = item.wide ? Wide : Plain;
        }
        const auto same_texture = [](const SDL_GPUTextureSamplerBinding& a, const SDL_GPUTextureSamplerBinding& b) {
            return a.texture == b.texture && a.sampler == b.sampler;
        };
        if (item.logic || !bound_textures ||
            !std::ranges::equal(item.textures, bound_textures->textures, same_texture)) {
            auto bindings = item.textures;
            if (item.logic) bindings[7] = {canvas.copy, sampler_};
            SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
            bound_textures = item.logic ? nullptr : &item;
        }
        if (bound_matrices != item.matrices) {
            SDL_PushGPUVertexUniformData(commands, 0, &frame_.matrices[item.matrices], sizeof(Matrices));
        }
        if (bound_transform != item.transform) {
            SDL_PushGPUVertexUniformData(commands, 1, &frame_.transforms[item.transform], sizeof(Transform));
        }
        if (bound_pixels != item.pixels) {
            SDL_PushGPUFragmentUniformData(commands, 0, &frame_.pixels[item.pixels], sizeof(Pixels));
        }
        bound_matrices = item.matrices;
        bound_transform = item.transform;
        bound_pixels = item.pixels;
        SDL_DrawGPUIndexedPrimitives(pass, item.index_count, 1, item.first_index, 0, 0);
    }
    end();
    frame_.items.clear();
    frame_.shapes.vertices.shorten(0);
    frame_.shapes.wide_vertices.shorten(0);
    frame_.shapes.indices.shorten(0);
    frame_.matrices.clear();
    frame_.transforms.clear();
    frame_.pixels.clear();
}

}  // namespace purple
