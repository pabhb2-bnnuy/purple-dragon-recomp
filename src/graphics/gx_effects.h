#pragma once

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <initializer_list>
#include <map>

#include "graphics/gx_frame.h"

namespace purple {

// What we add to how the game looks: see effects.hlsl. Nothing of this is made until the player wants it.
class GxEffects {
public:
    // What the shaders need to know about the scene, as in effects.hlsl.
    struct About {
        Float4 rays{};
        float slope = 0, offset = 0, reach = 0;
        std::int32_t times = 1;
        float fog_a = 0, fog_b = 0, fog_c = 0;
        std::uint32_t fog = 0;
    };

    explicit GxEffects(SDL_GPUDevice* device) : device_(device) {}
    ~GxEffects();
    GxEffects(const GxEffects&) = delete;
    GxEffects& operator=(const GxEffects&) = delete;

    // The driver leaves some work for the first time that something is drawn. This does it all on a tiny picture,
    // so that it does not hold up the game later.
    void rehearse(SDL_GPUCommandBuffer* commands, std::uint32_t samples);
    // Finds how far everything in the picture is now.
    void measure(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about);
    // For when there is nothing: then nothing fades.
    void forget(SDL_GPUCommandBuffer* commands);
    [[nodiscard]] SDL_GPUTextureSamplerBinding distances() const { return {distances_, sampler_}; }
    // Draws the contact shadows over the picture. `flat` is the same one, with a single colour for each pixel.
    void shade(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about);

private:
    void get_ready(Uint32 width, Uint32 height);
    [[nodiscard]] SDL_GPUGraphicsPipeline* shade_pipeline(std::uint32_t samples);
    void draw(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass, SDL_GPUGraphicsPipeline* pipeline,
              std::initializer_list<SDL_GPUTexture*> textures, const About& about) const;
    void draw_to(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target, SDL_GPUGraphicsPipeline* pipeline,
                 std::initializer_list<SDL_GPUTexture*> textures, const About& about) const;

    SDL_GPUDevice* device_;
    SDL_GPUShader *vertex_ = nullptr, *shade_ = nullptr;
    SDL_GPUGraphicsPipeline *distance_ = nullptr, *many_distance_ = nullptr;
    SDL_GPUGraphicsPipeline *shadow_ = nullptr, *smooth_ = nullptr;
    std::map<std::uint32_t, SDL_GPUGraphicsPipeline*> shades_;  // by samples of the picture
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* nothing_ = nullptr;  // for the places that a shader does not use
    Uint32 width_ = 0, height_ = 0;  // of the next ones
    SDL_GPUTexture *distances_ = nullptr, *rough_ = nullptr, *shadows_ = nullptr;
};

}  // namespace purple
