#pragma once

#include <SDL3/SDL_gpu.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

#include "core/worker.h"
#include "graphics/fsr.h"
#include "graphics/gx_effects.h"
#include "graphics/gx_frame.h"
#include "graphics/round_models.h"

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
    // With FSR: of the finished picture, if it has these rows.
    [[nodiscard]] Scale finished_scale(float rows) const;
    // How many times larger than the scene it is, or 0 without FSR.
    [[nodiscard]] float fsr() const { return fsr_ ? view_.fsr : 0; }
    [[nodiscard]] bool has_fsr() const { return fsr_ != nullptr; }
    [[nodiscard]] bool makes_up() const { return prepared_; }
    [[nodiscard]] std::uint64_t made_up() const { return fsr_ ? fsr_->made() : 0; }
    // Whether the window has to be given up and taken again, and for that time.
    [[nodiscard]] bool needs_other_window() const { return fsr_ && fsr_->generates() != view_.generates; }
    void prepare_window() { fsr_->set_window(view_.generates); }
    [[nodiscard]] const GxView& view() const { return view_; }
    [[nodiscard]] std::uint32_t wanted_samples() const { return static_cast<std::uint32_t>(view_.samples); }

    // Seconds on the wall since the start, sending pictures and waiting for the graphics card.
    [[nodiscard]] double send_time() const { return send_time_; }
    [[nodiscard]] double wait_time() const { return wait_time_; }

    // The last picture that went to the screen. Only while there is nothing to send.
    [[nodiscard]] SDL_GPUTexture* shown() const { return frame_.shown; }

private:
    void get_ready();
    void draw_and_show();
    // These two may send the commands and go on with others.
    void draw_items(SDL_GPUCommandBuffer*& commands);
    void enlarge(SDL_GPUCommandBuffer*& commands);
    void try_fsr(SDL_GPUCommandBuffer*& commands);
    void write_motion(SDL_GPUCommandBuffer* commands);
    SDL_GPUCommandBuffer* send_and_go_on(SDL_GPUCommandBuffer* commands);
    void copy(SDL_GPUCommandBuffer* commands, const Item& item);
    void add_effect(SDL_GPUCommandBuffer* commands, const Item& item);
    void draw_mirrors(SDL_GPUCommandBuffer* commands, std::size_t last, bool hot,
                      const GxEffects::About& about);
    void draw_sun_maps(SDL_GPUCommandBuffer* commands, std::size_t last, const SunMaps& maps);
    // Returns the picture with one colour for each pixel. If it has to be made, it goes to `wanted`.
    SDL_GPUTexture* make_flat(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* wanted);
    // Binds textures for the shaders that only want one.
    void bind_one(SDL_GPURenderPass* pass, SDL_GPUTexture* texture) const;
    // Those from `first` to `last` that go on this surface. `joined` gets the picture afterwards, with
    // the samples of each pixel in one.
    struct Clear {  // what to start from, instead of what there is
        std::optional<Float4> colour;
        std::optional<float> depth;
    };
    void draw_on(SDL_GPUCommandBuffer* commands, Layer layer, std::size_t first, std::size_t last,
                 SDL_GPUTexture* joined, const Clear& clear);
    // The same, but clearing is done as the graphics card does it best.
    void draw_part(SDL_GPUCommandBuffer* commands, Layer layer, std::size_t first, std::size_t last);
    void fill(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass, const Item& item);
    void upload_textures();
    void upload_shapes(SDL_GPUCommandBuffer* commands);
    [[nodiscard]] SDL_GPUBuffer* create_buffer(std::size_t size, SDL_GPUBufferUsageFlags usage) const;
    void copy_picture(SDL_GPUCommandBuffer* commands, SDL_GPUGraphicsPipeline* pipeline,
                      SDL_GPUTexture* from, const Float4& part, SDL_GPUTexture* to,
                      std::uint32_t channels, const SDL_GPUViewport* place, bool clear = true);
    [[nodiscard]] static SDL_Rect in_pixels(const std::array<float, 4>& area, const Surface& surface);
    // What the camera sees, or the rectangle that stands for it.
    [[nodiscard]] SDL_GPUViewport in_pixels(const Item& item, const Surface& surface) const;

    SDL_GPUDevice* device_;
    SDL_Window* window_;
    SDL_GPUGraphicsPipeline *copy_pipeline_ = nullptr, *show_pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline *still_pipeline_ = nullptr, *moving_pipeline_ = nullptr;
    std::unique_ptr<Fsr> fsr_;
    GxEffects effects_;
    SDL_GPUTexture* flatless_ = nullptr;  // the window, without what goes over the scene
    Fsr::Size flatless_size_;
    bool tried_fsr_ = false;
    std::atomic<bool> prepared_ = false;  // whether FSR knows about the picture that goes to the window
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* white_ = nullptr;
    struct Buffer {
        SDL_GPUBuffer* buffer = nullptr;
        std::size_t room = 0;
    };
    Buffer vertices_, indices_, kept_vertices_, kept_indices_;  // GxShapes says what the kept ones are
    Buffer round_corners_;
    RoundModels round_models_;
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
    Block given_lights_;  // also to the pixels
    GxView view_;
    Uint32 window_width_ = 0, window_height_ = 0;
    std::atomic<double> send_time_ = 0, wait_time_ = 0;
    Worker worker_;  // the last one, so that it ends before the rest goes away
};

}  // namespace purple
