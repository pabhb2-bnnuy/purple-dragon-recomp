#pragma once

#include <SDL3/SDL_gpu.h>

#include <array>
#include <atomic>
#include <compare>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>

#include "core/worker.h"
#include "graphics/gx_frame.h"

namespace purple {

// What the graphics card itself has to be set up for.
struct PipelineKey {
    std::uint32_t blend = 0, depth = 0, cull = 0;
    bool lines = false, has_alpha = false, logic = false, wide = false;
    std::uint16_t samples = 1;
    bool each_sample = false;  // whether to work out the colour of each one
    bool padding = false;
    auto operator<=>(const PipelineKey&) const = default;
};

// Finds what to draw with. There is a pair of shaders that can do everything the console's chip
// could, but slowly. When a combination of settings is used for the first time, a pair just for
// it is compiled in another thread, and replaces the general one when it is ready.
class GxPipelines {
public:
    explicit GxPipelines(SDL_GPUDevice* device);
    ~GxPipelines();
    GxPipelines(const GxPipelines&) = delete;
    GxPipelines& operator=(const GxPipelines&) = delete;

    SDL_GPUGraphicsPipeline* find(const PipelineKey& key, const Transform& transform, const Pixels& pixels);

    // Whether to compile shaders for each combination.
    bool specialize = true;

private:
    // The settings that go written in a special pair. The rest, like colours, are still data.
    struct Combination {
        PipelineKey key;
        std::uint32_t colour_count = 0, texgen_count = 0, use_finals = 0;
        std::uint32_t stage_count = 0, alpha_tests = 0, fog = 0, logic = 0, padding = 0;
        Uint4 channels{};
        std::array<std::array<std::uint32_t, 2>, 8> texgens{};
        Uint4 swaps{};
        std::array<Stage, 16> stages{};
        bool operator==(const Combination& other) const;
    };
    struct Hash {
        std::size_t operator()(const Combination& combination) const;
    };
    struct Special {
        bool asked = false;
        std::atomic<SDL_GPUGraphicsPipeline*> pipeline = nullptr;  // null until it is ready
    };

    static Combination combine(const PipelineKey& key, const Transform& transform, const Pixels& pixels);
    static std::string describe(const Combination& combination);
    // In the other thread.
    void make_special(const Combination& combination, Special& special);
    SDL_GPUShader* special_shader(const std::string& settings, const char* entry, bool pixel);
    SDL_GPUGraphicsPipeline* make(const PipelineKey& key, SDL_GPUShader* vertex, SDL_GPUShader* pixel);

    SDL_GPUDevice* device_;
    SDL_GPUShader *vertex_ = nullptr, *pixel_ = nullptr, *logic_ = nullptr;  // the general ones
    std::map<PipelineKey, SDL_GPUGraphicsPipeline*> general_;
    std::unordered_map<Combination, Special, Hash> special_;
    std::map<std::string, SDL_GPUShader*> special_shaders_;  // only for the other thread
    Worker worker_;  // the last one, so that it ends before the rest goes away
};

}  // namespace purple
