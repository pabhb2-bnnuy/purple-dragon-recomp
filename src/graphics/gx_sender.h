#pragma once

#include <SDL3/SDL_gpu.h>

#include <atomic>
#include <cstdint>
#include <memory>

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
    [[nodiscard]] Scale wanted_scale() const;

    // Seconds on the wall since the start, sending pictures and waiting for the graphics card.
    [[nodiscard]] double send_time() const { return send_time_; }
    [[nodiscard]] double wait_time() const { return wait_time_; }

private:
    void draw_and_show();
    void draw_items(SDL_GPUCommandBuffer* commands);
    void upload_textures();
    void upload_shapes(SDL_GPUCommandBuffer* commands);
    void copy_picture(SDL_GPUCommandBuffer* commands, SDL_GPUGraphicsPipeline* pipeline,
                      SDL_GPUTexture* from, const Float4& part, SDL_GPUTexture* to,
                      std::uint32_t channels, const SDL_GPUViewport* place, bool clear = true);
    [[nodiscard]] SDL_Rect in_pixels(const std::array<float, 4>& area) const;

    SDL_GPUDevice* device_;
    SDL_Window* window_;
    SDL_GPUGraphicsPipeline *copy_pipeline_ = nullptr, *show_pipeline_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* white_ = nullptr;
    SDL_GPUBuffer *vertex_buffer_ = nullptr, *index_buffer_ = nullptr;
    std::size_t vertex_room_ = 0, index_room_ = 0;
    // Memory that the graphics card can copy from. It is used again in every frame.
    struct Staging {
        SDL_GPUTransferBuffer* buffer = nullptr;
        std::size_t room = 0;
    };
    std::uint8_t* open(Staging& staging, std::size_t size);
    Staging shape_staging_, texture_staging_;
    GxFrame frame_;  // the one being sent
    GxView view_;
    Uint32 window_width_ = 0, window_height_ = 0;
    std::atomic<double> send_time_ = 0, wait_time_ = 0;
    Worker worker_;  // the last one, so that it ends before the rest goes away
};

}  // namespace purple
