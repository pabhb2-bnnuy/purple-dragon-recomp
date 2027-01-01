#pragma once

#include <SDL3/SDL_gpu.h>

#include <array>
#include <atomic>
#include <compare>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/record_file.h"
#include "core/worker.h"
#include "graphics/gx_frame.h"

namespace purple {

// What the graphics card itself has to be set up for.
struct PipelineKey {
    // Besides the chip's own settings in `blend`: the alpha is written as it is, and only colours are mixed.
    static constexpr std::uint32_t kPlainAlpha = 0x1000;
    std::uint32_t blend = 0, depth = 0, cull = 0;
    bool lines = false, has_alpha = false, logic = false, wide = false;
    std::uint16_t samples = 1;
    bool each_sample = false;  // whether to work out the colour of each one
    // For particles: what of them fades near what is behind, which has a bit for the alpha and one for the colour.
    std::uint8_t soft = 0;
    // 1 for light in each pixel, if the shader is a special one, and 2 if it is also the skin of Spyro. Of this size
    // so that there are no gaps.
    std::uint16_t rich = 0;
    // Also only in the special ones: 1 if it bends out of the way, and 1 if it is made rounder.
    std::uint8_t grass = 0, round = 0;
    auto operator<=>(const PipelineKey&) const = default;
};

// Finds what to draw with. There is a pair of shaders that can do everything the console's chip
// could, but slowly. When a combination of settings is used for the first time, a pair just for
// it is compiled in another thread, and replaces the general one when it is ready. All of them are
// kept in a file, and the next time they are ready before the game needs them. The general ones that
// the game uses are made at the start, because the first picture with one of them has to wait for it.
class GxPipelines {
public:
    explicit GxPipelines(SDL_GPUDevice* device);
    ~GxPipelines();
    GxPipelines(const GxPipelines&) = delete;
    GxPipelines& operator=(const GxPipelines&) = delete;

    struct Found {
        SDL_GPUGraphicsPipeline* pipeline;
        bool special;  // made just for these settings, so it does not need to be told all of them
    };
    Found find(const PipelineKey& key, const Transform& transform, const Pixels& pixels);

    // Remembers in this file what it makes, and starts making what it had. Call it before drawing.
    // `samples` is how many places of each pixel the picture will have; it can change later.
    void use_file(const std::filesystem::path& path, std::uint32_t samples);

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

    struct General {
        std::once_flag once;
        SDL_GPUGraphicsPipeline* pipeline = nullptr;
    };

    static Combination combine(const PipelineKey& key, const Transform& transform, const Pixels& pixels);
    static std::string describe(const Combination& combination);
    void ask(const Combination& combination, Special& special);
    void ask_for_usual(std::uint32_t samples);
    SDL_GPUGraphicsPipeline* make_general(const PipelineKey& key, General& general);
    // In the other threads.
    void make_special(const Combination& combination, Special& special);
    SDL_GPUShader* special_shader(const std::string& settings, const char* entry, bool pixel, Uint32 blocks,
                                  Uint32 buffers = 0);
    void remember(const Combination& combination);
    SDL_GPUGraphicsPipeline* make(const PipelineKey& key, SDL_GPUShader* vertex, SDL_GPUShader* pixel);
    void rehearse(SDL_GPUGraphicsPipeline* pipeline, std::uint32_t samples, bool round = false);

    SDL_GPUDevice* device_;
    SDL_GPUShader *vertex_ = nullptr, *pixel_ = nullptr, *logic_ = nullptr;  // the general ones
    std::map<PipelineKey, General> general_;
    std::unordered_map<Combination, Special, Hash> special_;
    struct SpecialShader {
        std::once_flag once;
        std::vector<std::uint8_t> code;  // if it was in the file
        SDL_GPUShader* shader = nullptr;
    };
    std::mutex mutex_;  // for the next two
    std::unordered_map<std::uint64_t, SpecialShader> special_shaders_;  // by a hash of their settings
    std::unordered_set<Combination, Hash> remembered_;  // those in the file
    enum Kind : std::uint32_t { kCombination, kCode };
    std::unique_ptr<RecordFile> file_;
    // What to rehearse with.
    struct Targets {
        SDL_GPUTexture *colour = nullptr, *depth = nullptr;
    };
    std::mutex targets_mutex_;
    std::map<std::uint32_t, Targets> targets_;  // by how many samples they have
    SDL_GPUBuffer* buffer_ = nullptr;  // vertices and indices
    SDL_GPUBuffer* corners_ = nullptr;
    SDL_GPUTexture* texture_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    std::size_t next_worker_ = 0;
    std::array<Worker, 4> workers_;  // the last ones, so that they end before the rest goes away
};

}  // namespace purple
