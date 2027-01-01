#pragma once

#include <SDL3/SDL_gpu.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

#include "core/worker.h"
#include "graphics/gx_frame.h"

namespace purple {

// Tells the graphics card what to draw and shows the result in the window. It takes a while, so
// it happens in another thread, while GxRenderer prepares the next picture.
class GxSender {
public:
    GxSender(SDL_GPUDevice* device, SDL_Window* window);
    ~GxSender();
    GxSender(const GxSender&) = delete;
    GxSender& operator=(const GxSender&) = delete;

    // Takes the frame and leaves an empty one in its place. Waits for the one before.
    void send(GxFrame& frame);
    // Waits until the last one is on its way to the screen. This and `send` throw if it failed.
    void finish() { worker_.finish(); }

    // How the picture goes in the window, and the scale to draw it at for that. It may be new after
    // each frame. Both only while there is nothing to send.
    void set_view(const GxView& view);
    // Of the picture, or of the window without what antialiasing enlarges.
    [[nodiscard]] Scale wanted_scale(bool enlarged) const;
    [[nodiscard]] std::uint32_t wanted_samples() const { return static_cast<std::uint32_t>(view_.samples); }

    // Seconds on the wall since the start, sending pictures and waiting for the graphics card.
    [[nodiscard]] double send_time() const { return send_time_; }
    [[nodiscard]] double wait_time() const { return wait_time_; }

    // The last picture that went to the screen. Only while there is nothing to send.
    [[nodiscard]] SDL_GPUTexture* shown() const { return frame_.shown; }

private:
    void get_ready();
    void draw_and_show();
    void draw_items(SDL_GPUCommandBuffer* commands);
    void copy(SDL_GPUCommandBuffer* commands, const Item& item);
    // Returns the picture with one colour for each pixel. If it has to be made, it goes to `wanted`.
    SDL_GPUTexture* make_flat(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* wanted);
    // Those from `first` to `last` that go on this surface. `joined` gets the picture afterwards, with
    // the samples of each pixel in one.
    struct Clear {  // what to start from, instead of what there is
        std::optional<Float4> colour;
        std::optional<float> depth;
    };
    void draw_on(SDL_GPUCommandBuffer* commands, bool below, std::size_t first, std::size_t last,
                 SDL_GPUTexture* joined, const Clear& clear);
    // The same, but clearing is done as the graphics card does it best.
    void draw_part(SDL_GPUCommandBuffer* commands, bool below, std::size_t first, std::size_t last);
    void fill(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass, const Item& item);
    void upload_textures();
    void upload_shapes(SDL_GPUCommandBuffer* commands);
    [[nodiscard]] SDL_GPUBuffer* create_buffer(std::size_t size, SDL_GPUBufferUsageFlags usage) const;
    void copy_picture(SDL_GPUCommandBuffer* commands, SDL_GPUGraphicsPipeline* pipeline,
                      SDL_GPUTexture* from, const Float4& part, SDL_GPUTexture* to,
                      std::uint32_t channels, const SDL_GPUViewport* place, bool clear = true);
    [[nodiscard]] static SDL_Rect in_pixels(const std::array<float, 4>& area, const Surface& surface);

    SDL_GPUDevice* device_;
    SDL_Window* window_;
    SDL_GPUGraphicsPipeline *copy_pipeline_ = nullptr, *show_pipeline_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* white_ = nullptr;
    struct Buffer {
        SDL_GPUBuffer* buffer = nullptr;
        std::size_t room = 0;
    };
    Buffer vertices_, indices_, kept_vertices_, kept_indices_;  // GxShapes says what the kept ones are
    // Memory that the graphics card can copy from. It is used again in every frame.
    struct Staging {
        SDL_GPUTransferBuffer* buffer = nullptr;
        std::size_t room = 0;
    };
    std::uint8_t* open(Staging& staging, std::size_t size);
    Staging shape_staging_, texture_staging_;
    GxFrame frame_;  // the one being sent
    SDL_GPUTexture* flat_ = nullptr;  // which one is like the picture now, if any
    // What the shaders were given last. SDL keeps it until something else takes its place.
    std::array<Block, 4> given_;  // to the vertices, by number
    Block given_pixels_;
    GxView view_;
    Uint32 window_width_ = 0, window_height_ = 0;
    std::atomic<double> send_time_ = 0, wait_time_ = 0;
    Worker worker_;  // the last one, so that it ends before the rest goes away
};

}  // namespace purple
