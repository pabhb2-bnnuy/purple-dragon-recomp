#include "graphics/gx_sender.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>
#include <utility>

#include "core/slow_notes.h"
#include "graphics/gpu_tools.h"
#include "textures/bc7.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers

#include "shaders/copy_pixel_main.h"
#include "shaders/copy_show_main.h"
#include "shaders/copy_vertex_main.h"
#include "shaders/motion_moving_pixel.h"
#include "shaders/motion_moving_vertex.h"
#include "shaders/motion_still_main.h"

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

// Draws again what moves, where it is what can be seen. It is not exactly the same calculation as the
// first time, so it is taken to be a little nearer.
SDL_GPUGraphicsPipeline* create_moving_pipeline(SDL_GPUDevice* device) {
    SDL_GPUShader* const vertex = load_shader(device, k_motion_moving_vertex, "moving_vertex", false, 0, 4);
    SDL_GPUShader* const pixel = load_shader(device, k_motion_moving_pixel, "moving_pixel", true, kTextureCount, 1);
    const SDL_GPUVertexBufferDescription buffer{0, sizeof(GxVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    constexpr std::array<SDL_GPUVertexAttribute, 2> kAttributes{{
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, position)},
        {12, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, offsetof(GxVertex, matrices)},
    }};
    SDL_GPUColorTargetDescription target{};
    target.format = kMotionFormat;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = pixel;
    info.vertex_input_state = {&buffer, 1, kAttributes.data(), static_cast<Uint32>(kAttributes.size())};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.enable_depth_clip = true;
    info.rasterizer_state.enable_depth_bias = true;
    info.rasterizer_state.depth_bias_constant_factor = -40;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = kDepthFormat;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    SDL_GPUGraphicsPipeline* const pipeline =
        check(SDL_CreateGPUGraphicsPipeline(device, &info), "Could not set up drawing");
    SDL_ReleaseGPUShader(device, vertex);
    SDL_ReleaseGPUShader(device, pixel);
    return pipeline;
}

}  // namespace

GxSender::GxSender(SDL_GPUDevice* device, SDL_Window* window) : device_(device), window_(window), effects_(device) {
    SDL_GPUShader* const vertex = load_shader(device, k_copy_vertex_main, "vertex_main", false, 0, 1);
    SDL_GPUShader* const pixel = load_shader(device, k_copy_pixel_main, "pixel_main", true, kTextureCount, 1);
    constexpr SDL_GPUColorComponentFlags kAll = 15;
    copy_pipeline_ = create_simple_pipeline(device, vertex, pixel, kColourFormat, kAll, false, false);
    SDL_GPUShader* const show = load_shader(device, k_copy_show_main, "show_main", true, kTextureCount, 1);
    show_pipeline_ = create_simple_pipeline(
        device, vertex, show, SDL_GetGPUSwapchainTextureFormat(device, window), kAll, false, false);
    fsr_ = Fsr::load(device);
    if (fsr_) {
        SDL_GPUShader* const still =
            load_shader(device, k_motion_still_main, "still_main", true, kTextureCount, 1);
        still_pipeline_ = create_simple_pipeline(device, vertex, still, kMotionFormat, kAll, false, false);
        SDL_ReleaseGPUShader(device, still);
        moving_pipeline_ = create_moving_pipeline(device);
    }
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
    worker_.add([this] { get_ready(); });
}

GxSender::~GxSender() {
    try {
        worker_.finish();
    } catch (const std::exception&) {
        // Someone else has already been told, or it does not matter any more.
    }
    fsr_.reset();
    for (SDL_GPUTexture* texture : frame_.discarded) SDL_ReleaseGPUTexture(device_, texture);
    SDL_ReleaseGPUTexture(device_, flatless_);
    SDL_ReleaseGPUGraphicsPipeline(device_, still_pipeline_);
    SDL_ReleaseGPUGraphicsPipeline(device_, moving_pipeline_);
    SDL_ReleaseGPUTexture(device_, white_);
    SDL_ReleaseGPUSampler(device_, sampler_);
    SDL_ReleaseGPUGraphicsPipeline(device_, copy_pipeline_);
    SDL_ReleaseGPUGraphicsPipeline(device_, show_pipeline_);
    for (const Buffer& used : {vertices_, indices_, kept_vertices_, kept_indices_, round_corners_}) {
        SDL_ReleaseGPUBuffer(device_, used.buffer);
    }
    SDL_ReleaseGPUTransferBuffer(device_, shape_staging_.buffer);
    SDL_ReleaseGPUTransferBuffer(device_, texture_staging_.buffer);
}

void GxSender::set_view(const GxView& view) {
    view_ = view;
    view_.shape = std::clamp(view.shape, 0.1f, 10.0f);
}

Scale GxSender::wanted_scale(bool enlarged) const {
    const bool own_size = view_.width != 0 && view_.height != 0;
    const SDL_GPUViewport place = place_in_window(own_size ? view_.width : window_width_,
                                                  own_size ? view_.height : window_height_, view_.shape);
    const auto times = static_cast<float>(enlarged ? view_.enlarged : 1);
    return {std::clamp(place.w * times / kCanvasWidth, 0.25f, kLargestScale),
            std::clamp(place.h * times / kPictureHeight, 0.25f, kLargestScale)};
}

Scale GxSender::finished_scale(float rows) const {
    const bool own_size = view_.width != 0 && view_.height != 0;
    const SDL_GPUViewport place = place_in_window(own_size ? view_.width : window_width_,
                                                  own_size ? view_.height : window_height_, view_.shape);
    return {std::clamp(place.w / kCanvasWidth, 0.25f, kLargestScale),
            std::clamp(place.h / rows, 0.25f, kLargestScale)};
}

void GxSender::send(GxFrame& frame) {
    worker_.finish();
    std::swap(frame, frame_);
    worker_.add([this] { draw_and_show(); });
}

// SDL asks for memory as it needs it, and does not give it back. Each time takes about half a
// millisecond, and the first pictures of a level need hundreds: they would stop for a moment. So
// this uses as much as the heaviest places do.
void GxSender::get_ready() {
    constexpr std::size_t kNumbers = 6 << 20, kVertices = 6 << 20, kIndices = 2 << 20;
    constexpr int kPictures = 3;  // that the graphics card may be drawing, or waiting to
    static constexpr std::array<std::uint8_t, 16384> kNothing{};  // half of what SDL asks for each time
    SDL_GPUCommandBuffer* const commands =
        check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    for (std::size_t i = 0; i < kNumbers / kNothing.size() / 2; ++i) {
        SDL_PushGPUVertexUniformData(commands, 0, kNothing.data(), static_cast<Uint32>(kNothing.size()));
    }
    vertices_ = {create_buffer(kVertices, SDL_GPU_BUFFERUSAGE_VERTEX), kVertices};
    indices_ = {create_buffer(kIndices, SDL_GPU_BUFFERUSAGE_INDEX), kIndices};
    for (int i = 0; i < kPictures; ++i) {
        // While there is something to do with them, SDL uses others.
        open(shape_staging_, (kVertices + kIndices) / 2);
        SDL_UnmapGPUTransferBuffer(device_, shape_staging_.buffer);
        SDL_GPUCopyPass* const pass = SDL_BeginGPUCopyPass(commands);
        const SDL_GPUTransferBufferLocation source{shape_staging_.buffer, 0};
        for (const Buffer& buffer : {vertices_, indices_}) {
            const SDL_GPUBufferRegion place{buffer.buffer, 0, 256};
            SDL_UploadToGPUBuffer(pass, &source, &place, true);
        }
        SDL_EndGPUCopyPass(pass);
    }
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");

    // And as many tables of textures, each with room for changing them so many times. This draws
    // enough to fill them, and then does not send it.
    constexpr int kTables = kPictures * 10, kChanges = 2048 / kTextureCount;
    SDL_GPUTexture* const place =
        create_texture(device_, kColourFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, 1, 1);
    SDL_GPUCommandBuffer* const unsent =
        check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    SDL_GPUColorTargetInfo target{};
    target.texture = place;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(unsent, &target, 1, nullptr);
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> bindings;
    bindings.fill({white_, sampler_});
    SDL_PushGPUVertexUniformData(unsent, 0, kNothing.data(), 256);
    SDL_PushGPUFragmentUniformData(unsent, 0, kNothing.data(), 256);
    for (int i = 0; i < kTables * kChanges; ++i) {
        SDL_BindGPUGraphicsPipeline(pass, copy_pipeline_);  // after this, SDL writes the textures again
        if (i == 0) SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    }
    SDL_EndGPURenderPass(pass);
    SDL_CancelGPUCommandBuffer(unsent);
    SDL_ReleaseGPUTexture(device_, place);
}

void GxSender::draw_and_show() {
    const std::uint64_t start = SDL_GetTicksNS();
    upload_textures();
    if (const Surface& finished = frame_.canvas.finished; fsr_ && finished.colour) {
        fsr_->get_ready({finished.width, finished.height}, {window_width_, window_height_});
    }
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    prepared_ = false;
    if (fsr() > 0 && frame_.canvas.finished.colour && frame_.canvas_is_new) try_fsr(commands);
    {
        const SlowNote note("asking for what to draw");
        draw_items(commands);
    }
    {
        const SlowNote note("sending what to draw");
        check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
    }
    // Anything sent together with the window's picture waits until the monitor lets go of it. This
    // way the graphics card can already draw meanwhile.
    commands = check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    const std::uint64_t drawn = SDL_GetTicksNS();
    SDL_GPUTexture* screen = nullptr;
    Uint32 w = 0, h = 0;
    {
        const SlowNote note("waiting for the card");
        check(SDL_WaitAndAcquireGPUSwapchainTexture(commands, window_, &screen, &w, &h),
              "Could not draw in the window");
    }
    const std::uint64_t acquired = SDL_GetTicksNS();
    if (screen) {
        const SDL_GPUViewport place = place_in_window(w, h, view_.shape);
        copy_picture(commands, show_pipeline_, frame_.shown, {0, 0, 1, 1}, screen, 1, &place);
        window_width_ = w;
        window_height_ = h;
    }
    if (fsr_ && !prepared_) fsr_->prepare_nothing();
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
    // SDL does not know that FSR uses them.
    if (fsr_ && !frame_.discarded.empty()) SDL_WaitForGPUIdle(device_);
    for (SDL_GPUTexture* texture : frame_.discarded) SDL_ReleaseGPUTexture(device_, texture);
    frame_.discarded.clear();
    wait_time_ = wait_time_ + static_cast<double>(acquired - drawn) / 1e9;
    send_time_ = send_time_ + static_cast<double>(SDL_GetTicksNS() - acquired + drawn - start) / 1e9;
}

SDL_Rect GxSender::in_pixels(const std::array<float, 4>& area, const Surface& surface) {
    const auto width = static_cast<float>(surface.width), height = static_cast<float>(surface.height);
    const float left = std::clamp(area[0] * surface.scale.x, 0.0f, width);
    const float top = std::clamp(area[1] * surface.scale.y, 0.0f, height);
    const float right = std::clamp((area[0] + area[2]) * surface.scale.x, left, width);
    const float bottom = std::clamp((area[1] + area[3]) * surface.scale.y, top, height);
    const int x = static_cast<int>(std::lround(left)), y = static_cast<int>(std::lround(top));
    return {x, y, static_cast<int>(std::lround(right)) - x, static_cast<int>(std::lround(bottom)) - y};
}

SDL_GPUViewport GxSender::in_pixels(const Item& item, const Surface& surface) const {
    SDL_GPUViewport viewport = item.viewport;
    viewport.x *= surface.scale.x;
    viewport.y *= surface.scale.y;
    viewport.w *= surface.scale.x;
    viewport.h *= surface.scale.y;
    if (item.from_camera) {
        viewport.x += frame_.scene.jitter[0];
        viewport.y += frame_.scene.jitter[1];
    }
    return viewport;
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
        bind_one(pass, from);
        const struct { Float4 source; float depth; } vertex{part, 0};
        const struct { Float4 colour; std::uint32_t channels; } pixel{{}, channels};
        SDL_PushGPUVertexUniformData(commands, 0, &vertex, sizeof vertex);
        SDL_PushGPUFragmentUniformData(commands, 0, &pixel, sizeof pixel);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        given_[0] = given_pixels_ = {};
    }
    SDL_EndGPURenderPass(pass);
}

void GxSender::bind_one(SDL_GPURenderPass* pass, SDL_GPUTexture* texture) const {
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> bindings;
    bindings.fill({white_, sampler_});
    bindings[0].texture = texture;
    SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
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
    const SlowNote note("sending textures");
    // Direct3D wants rows to start every 256 bytes, and images every 512.
    const auto row_pixels = [](const Image& image) { return (image.width + 63) / 64 * 64; };
    // Those in BC7 have squares of 4x4 in 16 bytes, so four rows of pixels go in one.
    const auto for_each_level = [](const LargeTexture& large, const auto& visit) {
        std::size_t from = 0;
        for (Uint32 level = 0; level < bc7_levels(large.width, large.height); ++level) {
            const Uint32 w = large.width >> level, h = large.height >> level, row = (w + 63) / 64 * 64;
            visit(level, w, h, row, from);
            from += bc7_size(w, h);
        }
    };
    const auto packed_size = [](Uint32 row, Uint32 h) { return (std::size_t{row} * h + 511) / 512 * 512; };
    // Those of a video have one byte for each pixel.
    struct VideoPart {
        const std::uint8_t* pixels;
        Uint32 width, height, row;
    };
    const auto part_of = [](const TextureUpload& upload) -> VideoPart {
        const VideoPicture& all = *upload.video;
        const Uint32 times = upload.part == 0 ? 1 : 2, w = all.width / times;
        const auto& pixels = upload.part == 0 ? all.y : upload.part == 1 ? all.u : all.v;
        return {pixels.data(), w, all.height / times, (w + 255) / 256 * 256};
    };
    std::vector<std::size_t> places;
    std::size_t size = 0;
    for (const TextureUpload& upload : frame_.uploads) {
        places.push_back(size);
        if (upload.large) {
            for_each_level(*upload.large, [&](Uint32, Uint32, Uint32 h, Uint32 row, std::size_t) { size += packed_size(row, h); });
            continue;
        }
        if (upload.video) {
            const VideoPart part = part_of(upload);
            size += packed_size(part.row, part.height);
            continue;
        }
        size += (std::size_t{row_pixels(upload.image)} * 4 * upload.image.height + 511) / 512 * 512;
    }
    std::uint8_t* const to = open(texture_staging_, size);
    for (std::size_t i = 0; i < places.size(); ++i) {
        if (const auto& large = frame_.uploads[i].large) {
            std::uint8_t* place = to + places[i];
            for_each_level(*large, [&](Uint32, Uint32 w, Uint32 h, Uint32 row, std::size_t from) {
                for (std::size_t y = 0; y < h / 4; ++y) {
                    std::memcpy(place + y * row * 4, large->blocks.data() + from + y * w * 4, std::size_t{w} * 4);
                }
                place += packed_size(row, h);
            });
            continue;
        }
        if (frame_.uploads[i].video) {
            const VideoPart part = part_of(frame_.uploads[i]);
            for (std::size_t y = 0; y < part.height; ++y) {
                std::memcpy(to + places[i] + y * part.row, part.pixels + y * part.width, part.width);
            }
            continue;
        }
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
        if (const auto& large = frame_.uploads[i].large) {
            std::size_t place = places[i];
            for_each_level(*large, [&](Uint32 level, Uint32 w, Uint32 h, Uint32 row, std::size_t) {
                const SDL_GPUTextureTransferInfo from{texture_staging_.buffer, static_cast<Uint32>(place), row, h};
                SDL_GPUTextureRegion region{};
                region.texture = frame_.uploads[i].texture;
                region.mip_level = level;
                region.w = w;
                region.h = h;
                region.d = 1;
                SDL_UploadToGPUTexture(pass, &from, &region, false);
                place += packed_size(row, h);
            });
            continue;
        }
        if (frame_.uploads[i].video) {
            const VideoPart part = part_of(frame_.uploads[i]);
            const SDL_GPUTextureTransferInfo from{texture_staging_.buffer, static_cast<Uint32>(places[i]), part.row,
                                                  part.height};
            SDL_GPUTextureRegion region{};
            region.texture = frame_.uploads[i].texture;
            region.w = part.width;
            region.h = part.height;
            region.d = 1;
            SDL_UploadToGPUTexture(pass, &from, &region, false);
            continue;
        }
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

SDL_GPUBuffer* GxSender::create_buffer(std::size_t size, SDL_GPUBufferUsageFlags usage) const {
    const SDL_GPUBufferCreateInfo info{usage, static_cast<Uint32>(size), 0};
    return check(SDL_CreateGPUBuffer(device_, &info), "Out of graphics memory");
}

void GxSender::upload_shapes(SDL_GPUCommandBuffer* commands) {
    const GxShapes& shapes = frame_.shapes;
    const std::size_t plain_bytes = shapes.vertices.bytes(), wide_bytes = shapes.wide_vertices.bytes();
    const std::size_t index_bytes = shapes.indices.bytes();
    const std::size_t kept_bytes = shapes.kept.bytes(), kept_index_bytes = shapes.kept_indices.bytes();
    round_models_.write(frame_);
    const std::size_t round_bytes = round_models_.corners().bytes();
    const std::size_t all = plain_bytes + wide_bytes + index_bytes + kept_bytes + kept_index_bytes + round_bytes;
    if (all == 0) return;
    const SlowNote note("sending shapes");
    std::uint8_t* const to = open(shape_staging_, all);
    std::size_t written = 0;
    const auto write = [&](const auto& list) {
        std::memcpy(to + written, list.data(), list.bytes());
        written += list.bytes();
    };
    write(shapes.vertices);
    write(shapes.wide_vertices);
    write(shapes.indices);
    write(shapes.kept);
    write(shapes.kept_indices);
    write(round_models_.corners());
    SDL_UnmapGPUTransferBuffer(device_, shape_staging_.buffer);

    SDL_GPUCopyPass* const pass = SDL_BeginGPUCopyPass(commands);
    std::size_t from = 0;
    // `fresh` leaves the graphics card with what the buffer had, if it is still using it.
    const auto upload = [&](const Buffer& buffer, std::size_t at, std::size_t size, bool fresh) {
        const SDL_GPUTransferBufferLocation source{shape_staging_.buffer, static_cast<Uint32>(from)};
        const SDL_GPUBufferRegion place{buffer.buffer, static_cast<Uint32>(at), static_cast<Uint32>(size)};
        if (size > 0) SDL_UploadToGPUBuffer(pass, &source, &place, fresh);
        from += size;
    };
    const auto make_room = [&](Buffer& buffer, std::size_t size, SDL_GPUBufferUsageFlags usage) {
        if (size <= buffer.room) return;
        SDL_ReleaseGPUBuffer(device_, buffer.buffer);
        buffer = {create_buffer(size * 2, usage), size * 2};
    };
    make_room(vertices_, plain_bytes + wide_bytes, SDL_GPU_BUFFERUSAGE_VERTEX);
    upload(vertices_, 0, plain_bytes + wide_bytes, true);
    make_room(indices_, index_bytes, SDL_GPU_BUFFERUSAGE_INDEX);
    upload(indices_, 0, index_bytes, true);
    // Adds the new ones after those that were there.
    const auto keep = [&](Buffer& buffer, std::size_t old_bytes, std::size_t new_bytes, SDL_GPUBufferUsageFlags usage) {
        if (old_bytes + new_bytes > buffer.room) {
            const std::size_t room = std::max<std::size_t>((old_bytes + new_bytes) * 2, 8 << 20);
            const Buffer larger{create_buffer(room, usage), room};
            const SDL_GPUBufferLocation old{buffer.buffer, 0}, start{larger.buffer, 0};
            if (old_bytes > 0) SDL_CopyGPUBufferToBuffer(pass, &old, &start, static_cast<Uint32>(old_bytes), false);
            SDL_ReleaseGPUBuffer(device_, buffer.buffer);
            buffer = larger;
        }
        upload(buffer, old_bytes, new_bytes, old_bytes == 0);
    };
    keep(kept_vertices_, shapes.kept_before * sizeof(GxVertex), kept_bytes, SDL_GPU_BUFFERUSAGE_VERTEX);
    keep(kept_indices_, shapes.kept_indices_before * sizeof(std::uint32_t), kept_index_bytes,
         SDL_GPU_BUFFERUSAGE_INDEX);
    make_room(round_corners_, round_bytes, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
    upload(round_corners_, 0, round_bytes, true);
    SDL_EndGPUCopyPass(pass);
}

// The surface that is not the one below, with a single colour for each pixel. If there are several,
// they have to be joined first, and that can go straight to the texture that needs it.
SDL_GPUTexture* GxSender::make_flat(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* wanted) {
    const Canvas& canvas = frame_.canvas;
    if (flat_) return flat_;
    if (canvas.samples == 1 && !wanted) return canvas.picture.colour;
    flat_ = wanted ? wanted : canvas.flat;
    if (canvas.samples > 1) {
        draw_on(commands, Layer::Picture, 0, 0, flat_, {});
    } else {
        copy_picture(commands, copy_pipeline_, canvas.picture.colour, {0, 0, 1, 1}, flat_, 0, nullptr);
    }
    return flat_;
}

void GxSender::copy(SDL_GPUCommandBuffer* commands, const Item& item) {
    const Canvas& canvas = frame_.canvas;
    const float rows = item.layer == Layer::Below ? kCanvasHeight : canvas.rows;
    const Float4 part{item.area[0] / kCanvasWidth, item.area[1] / rows, item.area[2] / kCanvasWidth,
                      item.area[3] / rows};
    if (item.layer != Layer::Picture) {
        if (flat_ == item.target) flat_ = nullptr;
        copy_picture(commands, copy_pipeline_, canvas.surface(item.layer).colour, part, item.target, item.channels, nullptr);
        return;
    }
    // Nobody looks at the alpha of what goes to the screen.
    const bool all = part == Float4{0, 0, 1, 1} && (item.channels == 0 || item.to_screen);
    if (all && item.to_screen && flat_ && flat_ != canvas.flat) {  // it has just been copied
        frame_.shown = flat_;
        return;
    }
    if (flat_ == item.target && !all) flat_ = nullptr;
    SDL_GPUTexture* const from = make_flat(commands, all && canvas.samples > 1 ? item.target : nullptr);
    if (from == item.target) return;
    copy_picture(commands, copy_pipeline_, from, part, item.target, item.channels, nullptr);
}

void GxSender::add_effect(SDL_GPUCommandBuffer* commands, const Item& item) {
    GxEffects::About about;
    std::memcpy(&about, frame_.numbers.data() + item.pixels.first, sizeof about);
    if (item.kind == Item::Glow) {
        effects_.add_glow(commands, frame_.canvas, item.layer, item.textures[0].texture);
        if (item.layer == Layer::Picture) flat_ = nullptr;
    } else if (item.layer != Layer::Picture) {  // there is no scene
        effects_.forget(commands);
    } else if (item.kind == Item::Measure) {
        effects_.measure(commands, frame_.canvas, about);
    } else if (item.kind == Item::Shine) {
        effects_.shine(commands, frame_.canvas, make_flat(commands, nullptr), about);
        flat_ = nullptr;
    } else if (item.kind == Item::Sunlight) {
        SunMaps maps;
        std::memcpy(&maps, frame_.numbers.data() + item.transform.first, sizeof maps);
        SDL_GPUTexture* const flat = make_flat(commands, nullptr);
        draw_sun_maps(commands, static_cast<std::size_t>(&item - frame_.items.data()), maps);
        effects_.sunlight(commands, frame_.canvas, flat, about, maps);
        flat_ = nullptr;
    } else if (item.kind == Item::Ground || item.kind == Item::Waves) {
        GroundTouches touches;
        std::memcpy(&touches, frame_.numbers.data() + item.transform.first, sizeof touches);
        if (item.kind == Item::Ground) effects_.ground(commands, frame_.canvas, about, touches);
        else effects_.waves(commands, frame_.canvas, about, touches);
        flat_ = nullptr;
    } else if (item.kind == Item::Mist) {
        SunMaps maps;
        AirLights lights;
        std::memcpy(&maps, frame_.numbers.data() + item.transform.first, sizeof maps);
        std::memcpy(&lights, frame_.numbers.data() + item.normals.first, sizeof lights);
        if (item.casts) draw_sun_maps(commands, static_cast<std::size_t>(&item - frame_.items.data()), maps);
        effects_.air(commands, frame_.canvas, about, maps, lights);
        flat_ = nullptr;
    } else if (item.kind == Item::Reflect) {
        SDL_GPUTexture* const flat = make_flat(commands, nullptr);
        draw_mirrors(commands, static_cast<std::size_t>(&item - frame_.items.data()), false, about);
        effects_.reflect(commands, frame_.canvas, flat, about);
        flat_ = nullptr;
    } else if (item.kind == Item::Bounce) {
        effects_.bounce(commands, frame_.canvas, make_flat(commands, nullptr), about, view_.deep_light);
        flat_ = nullptr;
    } else if (item.kind == Item::Warm) {
        SDL_GPUTexture* const flat = make_flat(commands, nullptr);
        draw_mirrors(commands, static_cast<std::size_t>(&item - frame_.items.data()), true, about);
        effects_.warm(commands, frame_.canvas, flat, about);
        flat_ = nullptr;
    } else if (item.kind == Item::Colour) {
        effects_.colour(commands, frame_.canvas, make_flat(commands, nullptr), about);
        flat_ = nullptr;
    } else if (item.kind == Item::Focus) {
        effects_.focus(commands, frame_.canvas, make_flat(commands, nullptr), about);
        flat_ = nullptr;
    } else if (item.kind == Item::Soften) {
        effects_.soften(commands, frame_.canvas, make_flat(commands, nullptr), about);
        flat_ = nullptr;
    } else {
        effects_.shade(commands, frame_.canvas, make_flat(commands, nullptr), about, view_.deep_light);
        flat_ = nullptr;
    }
    given_[0] = given_pixels_ = {};
}

// What reflects, or what is hot, of all that has been drawn before this item.
void GxSender::draw_mirrors(SDL_GPUCommandBuffer* commands, std::size_t last, bool hot,
                            const GxEffects::About& about) {
    effects_.measure(commands, frame_.canvas, about);
    Surface surface = frame_.canvas.picture;
    const auto times = static_cast<float>(about.times);
    surface.scale = {surface.scale.x / times, surface.scale.y / times};
    surface.width = (surface.width + static_cast<Uint32>(about.times) - 1) / static_cast<Uint32>(about.times);
    surface.height = (surface.height + static_cast<Uint32>(about.times) - 1) / static_cast<Uint32>(about.times);
    SDL_GPURenderPass* const pass = effects_.start_mirrors(commands);
    std::optional<GxVertices> bound;
    for (std::size_t i = 0; i < last; ++i) {
        const Item& item = frame_.items[i];
        if (item.kind != Item::Draw || !item.polish || item.layer != Layer::Picture) continue;
        if (((item.polish & 256) != 0) != hot) continue;
        const SDL_Rect area = in_pixels(item.area, surface);
        if (area.w <= 0 || area.h <= 0) continue;
        SDL_SetGPUScissor(pass, &area);
        const SDL_GPUViewport viewport = in_pixels(item, surface);
        SDL_SetGPUViewport(pass, &viewport);
        if (bound != item.vertices) {
            const bool kept = item.vertices == GxVertices::Kept;
            const SDL_GPUBufferBinding vertex{kept ? kept_vertices_.buffer : vertices_.buffer, 0};
            const SDL_GPUBufferBinding index{kept ? kept_indices_.buffer : indices_.buffer, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
            SDL_BindGPUIndexBuffer(pass, &index, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            bound = item.vertices;
        }
        const auto give = [&](Uint32 number, const Block& block, std::uint32_t size) {
            SDL_PushGPUVertexUniformData(commands, number, frame_.numbers.data() + block.first, size * 4);
        };
        give(0, item.positions, item.positions.size);
        give(1, item.transform, 16);
        give(2, item.normals, item.normals.size);
        const struct { float slope, offset, amount, seconds, faint; } mirror{
            about.slope, about.offset, static_cast<float>(item.polish & 127) / 100,
            item.polish & 128 ? about.sunlight[3] : -1, item.faint ? 1.0f : 0.0f};
        SDL_PushGPUFragmentUniformData(commands, 0, &mirror, sizeof mirror);
        SDL_DrawGPUIndexedPrimitives(pass, item.index_count, 1, item.first_index, 0, 0);
    }
    SDL_EndGPURenderPass(pass);
    given_ = {};
    given_pixels_ = {};
}

// What gives shade, of all that has been drawn before this item.
void GxSender::draw_sun_maps(SDL_GPUCommandBuffer* commands, std::size_t last, const SunMaps& maps) {
    struct Caster {
        std::size_t item = 0;
        std::array<float, 3> middle{};  // for the camera: to the right, up and ahead
        float reach = -1;               // or less than 0 if we do not know where it is
    };
    std::vector<Caster> casters;
    for (std::size_t i = 0; i < last; ++i) {
        const Item& item = frame_.items[i];
        if (item.layer == Layer::Picture && item.clears == Item::Everything) casters.clear();
        if (item.kind != Item::Draw || !item.casts || item.layer != Layer::Picture) continue;
        Caster& caster = casters.emplace_back(i);
        constexpr std::uint32_t kOneMatrix = (GxRows::kMoved + 3) * 4;
        if (item.vertices != GxVertices::Kept || item.positions.size != kOneMatrix) continue;
        const float* const rows = reinterpret_cast<const float*>(frame_.numbers.data() + item.positions.first) + 16;
        std::array<float, 3> middle{}, half{};
        for (std::size_t n = 0; n < 3; ++n) {
            middle[n] = (item.lowest[n] + item.highest[n]) / 2;
            half[n] = (item.highest[n] - item.lowest[n]) / 2;
        }
        caster.reach = 0;
        for (std::size_t row = 0; row < 3; ++row) {
            const float* const r = rows + row * 4;
            caster.middle[row] = r[0] * middle[0] + r[1] * middle[1] + r[2] * middle[2] + r[3];
            const float most = std::abs(r[0]) * half[0] + std::abs(r[1]) * half[1] + std::abs(r[2]) * half[2];
            caster.reach += most * most;
        }
        caster.reach = std::sqrt(caster.reach);
        caster.middle[2] = -caster.middle[2];
    }
    SDL_GPURenderPass* const pass = effects_.start_sun_maps(commands);
    const auto give = [&](Uint32 number, const Block& block) {
        SDL_PushGPUVertexUniformData(commands, number, frame_.numbers.data() + block.first, block.size * 4);
    };
    std::optional<GxVertices> bound;
    for (std::size_t map = 0; map < SunMaps::kCount; ++map) {
        constexpr int kSide = SunMaps::kSide;
        const SDL_Rect area{static_cast<int>(map & 1) * kSide, static_cast<int>(map >> 1) * kSide, kSide, kSide};
        const SDL_GPUViewport viewport{static_cast<float>(area.x), static_cast<float>(area.y), kSide, kSide, 0, 1};
        SDL_SetGPUScissor(pass, &area);
        SDL_SetGPUViewport(pass, &viewport);
        const auto& to_map = maps.to_map[map];
        SDL_PushGPUVertexUniformData(commands, 1, &to_map, sizeof to_map);
        Block given;
        std::optional<std::uint8_t> cut;
        for (const Caster& caster : casters) {
            if (caster.reach >= 0) {
                const float reach = 1 + caster.reach * 2 / maps.widths[map];
                const auto outside = [&](const Float4& row) {
                    const auto& [x, y, z] = caster.middle;
                    return std::abs(row[0] * x + row[1] * y + row[2] * z + row[3]) > reach;
                };
                if (outside(to_map[0]) || outside(to_map[1])) continue;
                if (caster.reach * 2 < maps.widths[map] / kSide * 2) continue;  // smaller than two pixels
            }
            const Item& item = frame_.items[caster.item];
            if (bound != item.vertices) {
                const bool kept = item.vertices == GxVertices::Kept;
                const SDL_GPUBufferBinding vertex{kept ? kept_vertices_.buffer : vertices_.buffer, 0};
                const SDL_GPUBufferBinding index{kept ? kept_indices_.buffer : indices_.buffer, 0};
                SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
                SDL_BindGPUIndexBuffer(pass, &index, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                bound = item.vertices;
            }
            if (given != item.positions) give(0, given = item.positions);
            if (item.cut) SDL_BindGPUFragmentSamplers(pass, 0, item.textures.data(), kTextureCount);
            if (cut != item.cut) {
                cut = item.cut;
                const float from = static_cast<float>(item.cut) / 255;
                SDL_PushGPUFragmentUniformData(commands, 0, &from, sizeof from);
            }
            SDL_DrawGPUIndexedPrimitives(pass, item.index_count, 1, item.first_index, 0, 0);
        }
    }
    SDL_EndGPURenderPass(pass);
    given_ = {};
    given_pixels_ = {};
}

// What has been asked for so far goes to the graphics card.
SDL_GPUCommandBuffer* GxSender::send_and_go_on(SDL_GPUCommandBuffer* commands) {
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
    given_ = {};
    given_pixels_ = given_lights_ = {};
    return check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
}

void GxSender::write_motion(SDL_GPUCommandBuffer* commands) {
    const Surface& picture = frame_.canvas.picture;
    const Scene& scene = frame_.scene;
    const auto width = static_cast<float>(picture.width), height = static_cast<float>(picture.height);
    SDL_GPUColorTargetInfo target{};
    target.texture = frame_.canvas.motion;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, still_pipeline_);
    bind_one(pass, picture.depth);
    const struct { Float4 source; float depth; } whole{{0, 0, 1, 1}, 0};
    const struct { std::array<Float4, 4> to_previous; std::array<float, 2> jitter; } still{
        scene.to_previous, {scene.jitter[0] / width, scene.jitter[1] / height}};
    SDL_PushGPUVertexUniformData(commands, 0, &whole, sizeof whole);
    SDL_PushGPUFragmentUniformData(commands, 0, &still, sizeof still);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    if (scene.moving.empty()) return;

    target.load_op = SDL_GPU_LOADOP_LOAD;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = picture.depth;
    depth.load_op = SDL_GPU_LOADOP_LOAD;
    depth.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(commands, &target, 1, &depth);
    SDL_BindGPUGraphicsPipeline(pass, moving_pipeline_);
    bind_one(pass, white_);
    const SDL_GPUBufferBinding vertex{kept_vertices_.buffer, 0}, index{kept_indices_.buffer, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
    SDL_BindGPUIndexBuffer(pass, &index, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_PushGPUFragmentUniformData(commands, 0, &whole, sizeof whole);
    const auto give = [&](Uint32 number, const Block& block, std::uint32_t size) {
        SDL_PushGPUVertexUniformData(commands, number, frame_.numbers.data() + block.first, size * 4);
    };
    for (const Scene::Moving& moving : scene.moving) {
        const Item& item = frame_.items[moving.item];
        const SDL_Rect area = in_pixels(item.area, picture);
        if (area.w <= 0 || area.h <= 0) continue;
        SDL_SetGPUScissor(pass, &area);
        const SDL_GPUViewport viewport = in_pixels(item, picture);
        SDL_SetGPUViewport(pass, &viewport);
        give(0, item.positions, item.positions.size);
        give(1, moving.before, moving.before.size);
        give(2, item.transform, 16);
        const struct { std::array<Float4, 4> projection; std::array<float, 2> stretch; } before{
            scene.projection_before, {viewport.w / width, viewport.h / height}};
        SDL_PushGPUVertexUniformData(commands, 3, &before, sizeof before);
        SDL_DrawGPUIndexedPrimitives(pass, item.index_count, 1, item.first_index, 0, 0);
    }
    SDL_EndGPURenderPass(pass);
}

// The driver only compiles AMD's shaders when they are used, and the first time in a PC it takes it
// almost two seconds. Nobody notices if it happens before the first picture.
void GxSender::try_fsr(SDL_GPUCommandBuffer*& commands) {
    if (std::exchange(tried_fsr_, true)) return;
    const Canvas& canvas = frame_.canvas;
    Fsr::Scene scene;
    scene.colour = canvas.picture.colour;
    scene.depth = canvas.picture.depth;
    scene.motion = canvas.motion;
    scene.size = {canvas.picture.width, canvas.picture.height};
    scene.milliseconds = 10;
    scene.restart = true;
    fsr_->enlarge(commands, scene, canvas.finished.colour, {canvas.finished.width, canvas.finished.height});
    commands = send_and_go_on(commands);
}

// The scene is complete: makes the finished picture out of it, so that the rest goes over that one.
void GxSender::enlarge(SDL_GPUCommandBuffer*& commands) {
    const Canvas& canvas = frame_.canvas;
    const Scene& about = frame_.scene;
    write_motion(commands);
    commands = send_and_go_on(commands);
    Fsr::Scene scene;
    scene.colour = canvas.picture.colour;
    scene.depth = canvas.picture.depth;
    scene.motion = canvas.motion;
    scene.size = {canvas.picture.width, canvas.picture.height};
    scene.jitter = about.jitter;
    scene.nearest = about.nearest;
    scene.farthest = about.farthest;
    scene.view_angle = about.view_angle;
    scene.milliseconds = about.milliseconds;
    scene.restart = about.restart;
    scene.place = about.place;
    scene.axes = about.axes;
    const bool done =
        fsr_->enlarge(commands, scene, canvas.finished.colour, {canvas.finished.width, canvas.finished.height});
    const SDL_GPUViewport place = place_in_window(window_width_, window_height_, view_.shape);
    if (fsr_->generates()) {
        const Fsr::Size window{window_width_, window_height_};
        if (flatless_size_ != window) {
            SDL_WaitForGPUIdle(device_);
            SDL_ReleaseGPUTexture(device_, flatless_);
            flatless_ = create_texture(device_, SDL_GetGPUSwapchainTextureFormat(device_, window_),
                                       SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                       window.width, window.height);
            flatless_size_ = window;
        }
        const auto whole = [](float number) { return static_cast<std::int32_t>(std::lround(number)); };
        fsr_->prepare(commands, scene, flatless_, window,
                      {whole(place.x), whole(place.y), whole(place.w), whole(place.h)});
        prepared_ = true;
    }
    commands = send_and_go_on(commands);
    if (!done) {
        copy_picture(commands, copy_pipeline_, canvas.picture.colour, {0, 0, 1, 1}, canvas.finished.colour, 0, nullptr);
    }
    if (prepared_) {
        copy_picture(commands, show_pipeline_, canvas.finished.colour, {0, 0, 1, 1}, flatless_, 1, &place);
    }
}

void GxSender::draw_items(SDL_GPUCommandBuffer*& commands) {
    upload_shapes(commands);
    given_ = {};
    given_pixels_ = given_lights_ = {};
    flat_ = nullptr;
    const std::vector<Item>& items = frame_.items;
    if (std::exchange(frame_.canvas_is_new, false)) {
        const Clear black{Float4{0, 0, 0, 1}, 1.0f};
        for (const Layer layer : {Layer::Picture, Layer::Below, Layer::Finished}) {
            if (frame_.canvas.surface(layer).colour) draw_on(commands, layer, 0, 0, nullptr, black);
        }
    }
    if (view().has_effects()) effects_.rehearse(commands, frame_.canvas.samples);
    for (std::size_t i = 0; i < items.size();) {
        const Item& item = items[i];
        if (item.kind == Item::Join) {
            for (const Item::Part& part : item.parts) {
                copy_picture(commands, copy_pipeline_, part.texture, {0, 0, 1, 1}, item.target, 0, &part.place,
                             &part == item.parts.data());
            }
            ++i;
            continue;
        }
        if (item.kind == Item::Copy) {
            copy(commands, item);
            ++i;
            continue;
        }
        if (item.kind >= Item::Measure && item.kind <= Item::Shine) {
            add_effect(commands, item);
            ++i;
            continue;
        }
        if (item.kind == Item::Enlarge) {
            enlarge(commands);
            ++i;
            continue;
        }
        if (item.logic) make_flat(commands, frame_.canvas.flat);
        // Everything that can be drawn without stopping. The surfaces have nothing to do with each
        // other, so first all that goes on one and then on the other.
        std::size_t last = i + 1;
        const auto stops = [](const Item& next) {
            return (next.kind != Item::Draw && next.kind != Item::Fill && next.kind != Item::Nothing) || next.logic;
        };
        while (last < items.size() && !stops(items[last])) ++last;
        for (const Layer layer : {Layer::Picture, Layer::Below, Layer::Finished}) draw_part(commands, layer, i, last);
        i = last;
    }
    frame_.items.clear();
    frame_.shapes.vertices.shorten(0);
    frame_.shapes.wide_vertices.shorten(0);
    frame_.shapes.kept.shorten(0);
    frame_.shapes.kept_indices.shorten(0);
    frame_.shapes.indices.shorten(0);
    frame_.numbers.shorten(0);
}

void GxSender::draw_part(SDL_GPUCommandBuffer* commands, Layer layer, std::size_t first, std::size_t last) {
    Clear clear;
    bool drawn = false;  // whether there is something to draw since the last time
    const auto draw = [&](std::size_t end) {
        if (!drawn && !clear.depth) return;
        draw_on(commands, layer, first, end, nullptr, clear);
        if (layer == Layer::Picture && (drawn || clear.colour)) flat_ = nullptr;
        drawn = false;
        clear = {};
    };
    for (std::size_t i = first; i < last; ++i) {
        const Item& item = frame_.items[i];
        if (item.layer != layer || item.kind == Item::Nothing) continue;
        if (item.clears == Item::Some) {
            drawn = true;
            continue;
        }
        if (item.clears == Item::OnlyDepth) {
            if (drawn) draw(i);
        } else {
            drawn = false;  // what was before cannot be seen
            clear.colour = item.colour;
        }
        clear.depth = item.depth;
        first = i + 1;
    }
    draw(last);
}

void GxSender::fill(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass, const Item& item) {
    const Surface& surface = frame_.canvas.surface(item.layer);
    const SDL_GPUViewport all{0, 0, static_cast<float>(surface.width), static_cast<float>(surface.height), 0, 1};
    SDL_SetGPUViewport(pass, &all);
    SDL_BindGPUGraphicsPipeline(pass, item.pipeline);
    const struct { Float4 source; float depth; } vertex{{}, item.depth};
    const struct { Float4 colour; std::uint32_t channels; } pixel{item.colour, 0};
    SDL_PushGPUVertexUniformData(commands, 0, &vertex, sizeof vertex);
    SDL_PushGPUFragmentUniformData(commands, 0, &pixel, sizeof pixel);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    given_[0] = given_pixels_ = {};
}

void GxSender::draw_on(SDL_GPUCommandBuffer* commands, Layer layer, std::size_t first, std::size_t last,
                       SDL_GPUTexture* joined, const Clear& clear) {
    const Surface& surface = frame_.canvas.surface(layer);
    SDL_GPUColorTargetInfo colour{};
    colour.texture = surface.colour;
    colour.load_op = clear.colour ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    const Float4 start = clear.colour.value_or(Float4{});
    colour.clear_color = {start[0], start[1], start[2], start[3]};
    colour.store_op = joined ? SDL_GPU_STOREOP_RESOLVE_AND_STORE : SDL_GPU_STOREOP_STORE;
    colour.resolve_texture = joined;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = surface.depth;
    depth.clear_depth = clear.depth.value_or(1.0f);
    depth.load_op = clear.depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    depth.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(commands, &colour, 1, &depth);

    if (round_corners_.buffer) {
        std::array<SDL_GPUBuffer*, kTextureCount> buffers;
        buffers.fill(round_corners_.buffer);
        SDL_BindGPUVertexStorageBuffers(pass, 0, buffers.data(), kTextureCount);
    }

    // What the pass is using. SDL does not notice when it is given the same again.
    SDL_GPUGraphicsPipeline* bound_pipeline = nullptr;
    SDL_Rect bound_area{};
    SDL_GPUViewport bound_viewport{};
    const Item* bound_textures = nullptr;
    std::optional<GxVertices> bound_vertices;
    for (std::size_t i = first; i < last; ++i) {
        const Item& item = frame_.items[i];
        if (item.layer != layer || item.kind == Item::Nothing) continue;
        const SDL_Rect area = in_pixels(item.area, surface);
        if (area.w <= 0 || area.h <= 0) continue;
        if (!SDL_RectsEqual(&area, &bound_area)) SDL_SetGPUScissor(pass, &area);
        bound_area = area;
        if (item.kind == Item::Fill) {
            fill(commands, pass, item);
            bound_pipeline = nullptr;
            bound_viewport = {};
            bound_vertices.reset();  // SDL sets them up for the pipeline that draws next
            continue;
        }
        const SDL_GPUViewport viewport = in_pixels(item, surface);
        if (std::memcmp(&viewport, &bound_viewport, sizeof viewport) != 0) SDL_SetGPUViewport(pass, &viewport);
        bound_viewport = viewport;
        if (bound_pipeline != item.pipeline) {
            SDL_BindGPUGraphicsPipeline(pass, item.pipeline);
            bound_pipeline = item.pipeline;
        }
        if (bound_vertices != item.vertices) {
            const bool kept = item.vertices == GxVertices::Kept, wide = item.vertices == GxVertices::Wide;
            const SDL_GPUBufferBinding vertex{kept ? kept_vertices_.buffer : vertices_.buffer,
                                              wide ? static_cast<Uint32>(frame_.shapes.vertices.bytes()) : 0};
            const SDL_GPUBufferBinding index{kept ? kept_indices_.buffer : indices_.buffer, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
            if (!bound_vertices || kept != (bound_vertices == GxVertices::Kept)) {
                SDL_BindGPUIndexBuffer(pass, &index, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            }
            bound_vertices = item.vertices;
        }
        const auto same_texture = [](const SDL_GPUTextureSamplerBinding& a, const SDL_GPUTextureSamplerBinding& b) {
            return a.texture == b.texture && a.sampler == b.sampler;
        };
        if (item.logic || item.soft || !bound_textures ||
            !std::ranges::equal(item.textures, bound_textures->textures, same_texture)) {
            auto bindings = item.textures;
            if (item.logic) bindings[7] = {flat_, sampler_};
            if (item.soft) bindings[7] = effects_.distances();
            SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
            bound_textures = item.logic || item.soft ? nullptr : &item;
        }
        const auto give = [&](Block& given, const Block& block, auto push, Uint32 number) {
            if (given == block) return;
            push(commands, number, frame_.numbers.data() + block.first, block.size * 4);
            given = block;
        };
        give(given_[0], item.positions, SDL_PushGPUVertexUniformData, 0);
        give(given_[1], item.transform, SDL_PushGPUVertexUniformData, 1);
        if (item.rich) give(given_lights_, item.transform, SDL_PushGPUFragmentUniformData, 1);
        give(given_[2], item.normals, SDL_PushGPUVertexUniformData, 2);
        give(given_[3], item.finals, SDL_PushGPUVertexUniformData, 3);
        give(given_pixels_, item.pixels, SDL_PushGPUFragmentUniformData, 0);
        if (item.round) {
            SDL_DrawGPUPrimitives(pass, item.index_count * RoundModels::kSides * RoundModels::kSides, 1, 0, 0);
        } else {
            SDL_DrawGPUIndexedPrimitives(pass, item.index_count, 1, item.first_index, 0, 0);
        }
    }
    SDL_EndGPURenderPass(pass);
}

}  // namespace purple
