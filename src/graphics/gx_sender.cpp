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
    worker_.add([this] { get_ready(); });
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
    for (const Buffer& used : {vertices_, indices_, kept_vertices_, kept_indices_}) {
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
    SDL_GPUCommandBuffer* commands =
        check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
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
    check(SDL_SubmitGPUCommandBuffer(commands), "The graphics card is not responding");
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
        given_[0] = given_pixels_ = {};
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
    const SlowNote note("sending textures");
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

SDL_GPUBuffer* GxSender::create_buffer(std::size_t size, SDL_GPUBufferUsageFlags usage) const {
    const SDL_GPUBufferCreateInfo info{usage, static_cast<Uint32>(size), 0};
    return check(SDL_CreateGPUBuffer(device_, &info), "Out of graphics memory");
}

void GxSender::upload_shapes(SDL_GPUCommandBuffer* commands) {
    const GxShapes& shapes = frame_.shapes;
    const std::size_t plain_bytes = shapes.vertices.bytes(), wide_bytes = shapes.wide_vertices.bytes();
    const std::size_t index_bytes = shapes.indices.bytes();
    const std::size_t kept_bytes = shapes.kept.bytes(), kept_index_bytes = shapes.kept_indices.bytes();
    const std::size_t all = plain_bytes + wide_bytes + index_bytes + kept_bytes + kept_index_bytes;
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
    keep(kept_indices_, shapes.kept_indices_before * sizeof(std::uint32_t), kept_index_bytes, SDL_GPU_BUFFERUSAGE_INDEX);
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
        draw_on(commands, false, 0, 0, flat_, {});
    } else {
        copy_picture(commands, copy_pipeline_, canvas.picture.colour, {0, 0, 1, 1}, flat_, 0, nullptr);
    }
    return flat_;
}

void GxSender::copy(SDL_GPUCommandBuffer* commands, const Item& item) {
    const Canvas& canvas = frame_.canvas;
    const float rows = item.below ? kCanvasHeight : canvas.rows;
    const Float4 part{item.area[0] / kCanvasWidth, item.area[1] / rows, item.area[2] / kCanvasWidth,
                      item.area[3] / rows};
    if (item.below) {
        if (flat_ == item.target) flat_ = nullptr;
        copy_picture(commands, copy_pipeline_, canvas.below.colour, part, item.target, item.channels, nullptr);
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

void GxSender::draw_items(SDL_GPUCommandBuffer* commands) {
    upload_shapes(commands);
    given_ = {};
    given_pixels_ = {};
    flat_ = nullptr;
    const std::vector<Item>& items = frame_.items;
    if (std::exchange(frame_.canvas_is_new, false)) {
        const Clear black{Float4{0, 0, 0, 1}, 1.0f};
        draw_on(commands, false, 0, 0, nullptr, black);
        draw_on(commands, true, 0, 0, nullptr, black);
    }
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
        if (item.logic) make_flat(commands, frame_.canvas.flat);
        // Everything that can be drawn without stopping. The surfaces have nothing to do with each
        // other, so first all that goes on one and then on the other.
        std::size_t last = i + 1;
        const auto stops = [](const Item& next) {
            return next.kind == Item::Join || next.kind == Item::Copy || next.logic;
        };
        while (last < items.size() && !stops(items[last])) ++last;
        for (const bool below : {false, true}) draw_part(commands, below, i, last);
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

void GxSender::draw_part(SDL_GPUCommandBuffer* commands, bool below, std::size_t first, std::size_t last) {
    Clear clear;
    bool drawn = false;  // whether there is something to draw since the last time
    const auto draw = [&](std::size_t end) {
        if (!drawn && !clear.depth) return;
        draw_on(commands, below, first, end, nullptr, clear);
        if (!below && (drawn || clear.colour)) flat_ = nullptr;
        drawn = false;
        clear = {};
    };
    for (std::size_t i = first; i < last; ++i) {
        const Item& item = frame_.items[i];
        if (item.below != below || item.kind == Item::Nothing) continue;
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
    const Surface& surface = frame_.canvas.surface(item.below);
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

void GxSender::draw_on(SDL_GPUCommandBuffer* commands, bool below, std::size_t first, std::size_t last,
                       SDL_GPUTexture* joined, const Clear& clear) {
    const Surface& surface = frame_.canvas.surface(below);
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

    // What the pass is using. SDL does not notice when it is given the same again.
    SDL_GPUGraphicsPipeline* bound_pipeline = nullptr;
    SDL_Rect bound_area{};
    SDL_GPUViewport bound_viewport{};
    const Item* bound_textures = nullptr;
    std::optional<GxVertices> bound_vertices;
    for (std::size_t i = first; i < last; ++i) {
        const Item& item = frame_.items[i];
        if (item.below != below || item.kind == Item::Nothing) continue;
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
        SDL_GPUViewport viewport = item.viewport;
        viewport.x *= surface.scale.x;
        viewport.y *= surface.scale.y;
        viewport.w *= surface.scale.x;
        viewport.h *= surface.scale.y;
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
        if (item.logic || !bound_textures ||
            !std::ranges::equal(item.textures, bound_textures->textures, same_texture)) {
            auto bindings = item.textures;
            if (item.logic) bindings[7] = {flat_, sampler_};
            SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
            bound_textures = item.logic ? nullptr : &item;
        }
        const auto give = [&](Block& given, const Block& block, auto push, Uint32 number) {
            if (given == block) return;
            push(commands, number, frame_.numbers.data() + block.first, block.size * 4);
            given = block;
        };
        give(given_[0], item.positions, SDL_PushGPUVertexUniformData, 0);
        give(given_[1], item.transform, SDL_PushGPUVertexUniformData, 1);
        give(given_[2], item.normals, SDL_PushGPUVertexUniformData, 2);
        give(given_[3], item.finals, SDL_PushGPUVertexUniformData, 3);
        give(given_pixels_, item.pixels, SDL_PushGPUFragmentUniformData, 0);
        SDL_DrawGPUIndexedPrimitives(pass, item.index_count, 1, item.first_index, 0, 0);
    }
    SDL_EndGPURenderPass(pass);
}

}  // namespace purple
