#pragma once

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <initializer_list>
#include <map>

#include "graphics/gpu_tools.h"
#include "graphics/ground_map.h"
#include "graphics/gx_frame.h"
#include "graphics/sun_maps.h"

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
        Float4 sun{}, sunlight{};
        std::array<float, 2> focus{};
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
    void shade(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about,
               bool deep = false);
    // The alpha of the picture says how much darker the shadow of something makes each pixel. Darkens them,
    // with soft edges.
    void soften(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about);
    // Brings the map of the ground up to date, and draws the tracks in the snow. Then, over all of the level, the
    // waves of the water.
    void ground(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about, const GroundTouches& touches);
    void waves(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about, const GroundTouches& touches);
    // To draw what gives shade, as the sun sees it. Then darkens where it falls.
    SDL_GPURenderPass* start_sun_maps(SDL_GPUCommandBuffer* commands);
    void sunlight(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about,
                  const SunMaps& maps);
    // Adds the light of the air.
    void air(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about, const SunMaps& maps,
             const AirLights& lights);
    // To draw what reflects, with the numbers that mirror.hlsl needs, after measuring. Then adds what is seen in it.
    SDL_GPURenderPass* start_mirrors(SDL_GPUCommandBuffer* commands);
    void reflect(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about);
    // Blurs what is not as far as the camera looks, as in a film.
    void focus(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about);
    // Makes the air tremble over what start_mirrors has drawn.
    void warm(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about);
    // Gives contrast and more vivid colours to all of the picture.
    void colour(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about);
    // Lights up what is near something that shines. If it is `deep`, near anything: see effects.hlsl.
    void bounce(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about,
                bool deep = false);
    // Adds the rays of the sun, where the sky is seen between things.
    void shine(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat, const About& about);
    // Adds the game's glow to the picture, smoother.
    void add_glow(SDL_GPUCommandBuffer* commands, const Canvas& canvas, Layer layer, SDL_GPUTexture* glow);

private:
    void get_ready(Uint32 width, Uint32 height);
    [[nodiscard]] SDL_GPUGraphicsPipeline* shade_pipeline(std::uint32_t samples);
    SDL_GPUTexture* still(SDL_GPUCommandBuffer* commands, const Canvas& canvas, SDL_GPUTexture* flat);
    // To draw on the picture, which may have several samples.
    SDL_GPUGraphicsPipeline* on_picture(std::map<std::uint32_t, SDL_GPUGraphicsPipeline*>& known, SDL_GPUShader* shader,
                                        std::uint32_t samples, Mix mix);
    void multiply(SDL_GPUCommandBuffer* commands, const Canvas& canvas, const About& about);
    void draw(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass, SDL_GPUGraphicsPipeline* pipeline,
              std::initializer_list<SDL_GPUTexture*> textures, const About& about) const;
    void draw_to(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target, SDL_GPUGraphicsPipeline* pipeline,
                 std::initializer_list<SDL_GPUTexture*> textures, const About& about,
                 SDL_GPULoadOp before = SDL_GPU_LOADOP_DONT_CARE) const;

    SDL_GPUDevice* device_;
    SDL_GPUShader *vertex_ = nullptr, *shade_ = nullptr, *glow_ = nullptr, *ray_ = nullptr, *bounce_ = nullptr;
    SDL_GPUShader *reflection_ = nullptr, *focus_ = nullptr, *tremble_ = nullptr, *colour_ = nullptr;
    SDL_GPUShader *tint_ = nullptr, *air_ = nullptr, *tracks_ = nullptr, *wave_ = nullptr;
    SDL_GPUGraphicsPipeline* ground_ = nullptr;
    SDL_GPUGraphicsPipeline *mist_ = nullptr, *smooth_mist_ = nullptr;
    SDL_GPUGraphicsPipeline *distance_ = nullptr, *many_distance_ = nullptr;
    SDL_GPUGraphicsPipeline *shadow_ = nullptr, *smooth_ = nullptr;
    SDL_GPUGraphicsPipeline *cast_ = nullptr, *sunlight_ = nullptr, *smooth_sunlight_ = nullptr;
    SDL_GPUGraphicsPipeline *soften_across_ = nullptr, *soften_down_ = nullptr;
    SDL_GPUGraphicsPipeline *glow_across_ = nullptr, *glow_down_ = nullptr;
    SDL_GPUGraphicsPipeline *sky_ = nullptr, *far_rays_ = nullptr, *near_rays_ = nullptr;
    SDL_GPUGraphicsPipeline *lit_ = nullptr, *shrink_ = nullptr, *gather_ = nullptr, *spread_ = nullptr;
    SDL_GPUGraphicsPipeline *deep_shadow_ = nullptr, *deep_smooth_ = nullptr, *deep_lit_ = nullptr, *deep_gather_ = nullptr;
    SDL_GPUGraphicsPipeline *facing_ = nullptr, *round_facing_ = nullptr, *deep_spread_ = nullptr;
    SDL_GPUShader* deep_bounce_ = nullptr;
    SDL_GPUGraphicsPipeline *mirror_ = nullptr, *reflect_ = nullptr, *blend_ = nullptr;
    SDL_GPUGraphicsPipeline *lens_ = nullptr, *blur_ = nullptr, *heat_ = nullptr, *smooth_heat_ = nullptr;
    // By samples of the picture.
    std::map<std::uint32_t, SDL_GPUGraphicsPipeline*> shades_, glows_, rays_, bounces_, reflections_, focuses_, trembles_, colours_;
    std::map<std::uint32_t, SDL_GPUGraphicsPipeline*> tints_, airs_, all_tracks_, all_waves_, deep_bounces_;
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* nothing_ = nullptr;  // for the places that a shader does not use
    Uint32 width_ = 0, height_ = 0;  // of the next ones
    SDL_GPUTexture *distances_ = nullptr, *rough_ = nullptr, *shadows_ = nullptr;
    SDL_GPUTexture *mirrors_ = nullptr, *rough_mirror_ = nullptr, *smooth_mirror_ = nullptr;
    SDL_GPUTexture *lens_picture_ = nullptr, *blurred_ = nullptr;  // and for the heat
    SDL_GPUTexture* sun_map_ = nullptr;
    GroundMap ground_map_;
    GroundMap::Step ground_step_;
    SDL_GPUTexture *ground_now_ = nullptr, *ground_next_ = nullptr;
    Uint32 glow_width_ = 0, glow_height_ = 0;
    SDL_GPUTexture *half_glow_ = nullptr, *smooth_glow_ = nullptr;  // only across, and whole
    SDL_GPUTexture *bright_ = nullptr, *half_rays_ = nullptr;  // half as wide and tall as the distances
    SDL_GPUTexture *lights_ = nullptr, *rough_light_ = nullptr, *smooth_light_ = nullptr;  // these too
    SDL_GPUTexture *facings_ = nullptr, *shine_light_ = nullptr;  // and these, the first with where surfaces look
    SDL_GPUTexture* far_lights_ = nullptr;  // eight times smaller than those
    Uint32 still_width_ = 0, still_height_ = 0;
    SDL_GPUTexture* still_ = nullptr;  // a copy of the picture
};

}  // namespace purple
