#include "graphics/gx_pipelines.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <utility>

#include "core/hash_bytes.h"
#include "core/slow_notes.h"
#include "graphics/gpu_tools.h"
#include "graphics/shader_compiler.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // for BYTE, in the generated headers

#include "shaders/gx_logic_main.h"
#include "shaders/gx_pixel_main.h"
#include "shaders/gx_source.h"
#include "shaders/gx_vertex_main.h"

namespace purple {
namespace {

constexpr Uint32 kVertexBlocks = 4;  // the cbuffers of vertex_main

inline std::uint32_t bits(std::uint32_t value, unsigned at, unsigned count) {
    return value >> at & ((1u << count) - 1);
}

std::string list(std::initializer_list<std::uint32_t> numbers) {
    std::string text;
    for (const std::uint32_t number : numbers) text += (text.empty() ? "" : ",") + std::to_string(number) + "u";
    return text;
}

}  // namespace

GxPipelines::GxPipelines(SDL_GPUDevice* device) : device_(device) {
    vertex_ = load_shader(device, k_gx_vertex_main, "vertex_main", false, 0, kVertexBlocks);
    pixel_ = load_shader(device, k_gx_pixel_main, "pixel_main", true, kTextureCount, 1);
    logic_ = load_shader(device, k_gx_logic_main, "logic_main", true, kTextureCount, 1);
    const SDL_GPUBufferCreateInfo buffer{SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_INDEX, 1024, 0};
    buffer_ = check(SDL_CreateGPUBuffer(device, &buffer), "Out of graphics memory");
    const SDL_GPUBufferCreateInfo corners{SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, 1024, 0};
    corners_ = check(SDL_CreateGPUBuffer(device, &corners), "Out of graphics memory");
    texture_ = create_texture(device, kColourFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER, 4, 4);
    const SDL_GPUSamplerCreateInfo sampler{};
    sampler_ = check(SDL_CreateGPUSampler(device, &sampler), "Could not set up textures");
}

GxPipelines::~GxPipelines() {
    for (Worker& worker : workers_) worker.stop();
    for (auto& [key, general] : general_) SDL_ReleaseGPUGraphicsPipeline(device_, general.pipeline);
    for (auto& [combination, special] : special_) SDL_ReleaseGPUGraphicsPipeline(device_, special.pipeline);
    for (auto& [settings, special] : special_shaders_) SDL_ReleaseGPUShader(device_, special.shader);
    for (SDL_GPUShader* shader : {vertex_, pixel_, logic_}) SDL_ReleaseGPUShader(device_, shader);
    for (auto& [samples, targets] : targets_) {
        SDL_ReleaseGPUTexture(device_, targets.colour);
        SDL_ReleaseGPUTexture(device_, targets.depth);
    }
    SDL_ReleaseGPUBuffer(device_, buffer_);
    SDL_ReleaseGPUBuffer(device_, corners_);
    SDL_ReleaseGPUTexture(device_, texture_);
    SDL_ReleaseGPUSampler(device_, sampler_);
}

GxPipelines::Found GxPipelines::find(const PipelineKey& key, const Transform& transform, const Pixels& pixels) {
    if (specialize) {
        const Combination combination = combine(key, transform, pixels);
        Special& special = special_[combination];
        if (SDL_GPUGraphicsPipeline* ready = special.pipeline) return {ready, true};
        if (!special.asked) ask(combination, special);
    }
    PipelineKey general = key;
    general.each_sample = false;
    general.soft = 0;
    general.rich = general.grass = general.round = 0;
    return {make_general(general, general_[general]), false};
}

// If another thread is making it, waits for it.
SDL_GPUGraphicsPipeline* GxPipelines::make_general(const PipelineKey& key, General& general) {
    std::call_once(general.once, [&] {
        const SlowNote note("making a pipeline");
        SDL_GPUGraphicsPipeline* const pipeline = make(key, vertex_, key.logic ? logic_ : pixel_);
        rehearse(pipeline, key.samples);
        general.pipeline = pipeline;
    });
    return general.pipeline;
}

// Nearly all that the game uses, in any level.
void GxPipelines::ask_for_usual(std::uint32_t samples) {
    struct Usual {
        std::uint32_t blend, depth, cull;
    };
    static constexpr std::array<Usual, 28> kOnPicture{{
        {0xE9, 0xE, 0},    {0xD0, 0xE, 0},   {0x931, 0xD, 1},  {0x4B8, 0x17, 1}, {0x4B8, 0x17, 0},
        {0x4A9, 0x17, 1},  {0x4A9, 0x17, 0}, {0x4A8, 0x17, 0}, {0x4A8, 0x17, 1}, {0x429, 7, 1},
        {0x429, 7, 0},     {0x429, 7, 2},    {0x1819, 7, 1},   {0x1819, 7, 0},   {0x131, 0xD, 2},
        {0x118, 0x17, 1},  {0x1139, 0xE, 0}, {0x1139, 7, 0},   {0x1139, 7, 1},   {0x1139, 7, 2},
        {0x110, 0xF, 0},   {0x10, 5, 1},     {0x10, 5, 0},     {0x10, 7, 0},     {0x4A9, 7, 1},
        {0x4A9, 7, 0},     {0x1809, 7, 1},   {0x1809, 7, 0},
    }};
    static constexpr std::array<std::uint32_t, 5> kBelow{0x419, 0x199, 0x18, 0x139, 0x118};
    const auto add = [&](const PipelineKey& key) {
        General& general = general_[key];
        workers_[next_worker_++ % workers_.size()].add([this, key, &general] {
            SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
            make_general(key, general);
        });
    };
    for (const Usual& usual : kOnPicture) {
        PipelineKey key{usual.blend, usual.depth, usual.cull};
        key.has_alpha = true;
        key.logic = usual.blend == 0xD0;
        key.samples = static_cast<std::uint16_t>(samples);
        add(key);
    }
    for (const std::uint32_t blend : kBelow) add({blend, 0xE, 0});
}

bool GxPipelines::Combination::operator==(const Combination& other) const {
    return std::memcmp(this, &other, sizeof other) == 0;
}

std::size_t GxPipelines::Hash::operator()(const Combination& combination) const {
    static_assert(std::has_unique_object_representations_v<Combination>);
    return hash_bytes({reinterpret_cast<const std::uint8_t*>(&combination), sizeof combination});
}

// Leaves out what makes no difference, so that there are as few combinations as possible.
GxPipelines::Combination GxPipelines::combine(const PipelineKey& key, const Transform& t, const Pixels& p) {
    Combination c;
    c.key = key;
    c.colour_count = t.colour_count;
    for (std::uint32_t i = 0; i < 4; ++i) c.channels[i] = i % 2 < t.colour_count ? t.channels[i] : 0;
    c.texgen_count = t.texgen_count;
    c.use_finals = t.use_finals;
    for (std::uint32_t i = 0; i < t.texgen_count; ++i) {
        c.texgens[i] = {t.texgen[i][0], t.use_finals ? t.texgen[i][1] : 0};
    }
    c.stage_count = p.stage_count;
    for (std::uint32_t i = 0; i < p.stage_count; ++i) {
        c.stages[i] = p.stages[i];
        if (!(p.stages[i].order & 64)) c.stages[i].order &= ~63u;  // no texture, so no matter which
    }
    c.swaps = p.swaps;
    c.alpha_tests = p.alpha_test >> 16;
    c.fog = bits(p.fog_settings, 21, 3) ? bits(p.fog_settings, 20, 4) : 0;
    c.logic = key.logic ? p.logic_operation : 0;
    return c;
}

// The definitions that gx.hlsl expects.
std::string GxPipelines::describe(const Combination& c) {
    const auto stage = [&](std::uint32_t i) {
        const Stage& s = c.stages[i];
        return "make_stage(" + list({s.colour, s.alpha, s.order, s.constants}) + ")";
    };
    std::string stages, texgens;
    for (std::uint32_t i = 0; i < c.stage_count; ++i) stages += "run_stage(mixer, " + stage(i) + "); ";
    for (const auto& texgen : c.texgens) texgens += (texgens.empty() ? "" : ",") + list({texgen[0], texgen[1]});
    std::string text = "#define SPECIAL\n#define UNROLL [unroll]\n";
    const auto define = [&](const char* name, const std::string& value) {
        text += std::string("#define ") + name + " " + value + "\n";
    };
    if (c.key.each_sample) {
        define("EACH_SAMPLE", std::to_string(1 / std::sqrt(static_cast<float>(c.key.samples))));
    }
    if (!(c.key.blend & 8)) define("ONLY_ALPHA", "");
    if (c.key.soft) define("SOFT", std::to_string(c.key.soft));
    if (c.key.grass) define("GRASS", "");
    if (c.key.round) define("ROUND", "");
    if (c.key.rich) {
        define("RICH", "");
        if (c.key.rich == 2) define("SKIN", "");
        // The relief comes from the first texture that is not a reflection.
        for (std::uint32_t i = 0; i < c.stage_count; ++i) {
            const std::uint32_t order = c.stages[i].order, map = bits(order, 0, 3), coordinate = bits(order, 3, 3);
            const std::uint32_t texgen = c.texgens[coordinate][0];
            const bool is_drawing = bits(texgen, 4, 3) == 0 && bits(texgen, 7, 5) >= 5;
            if (!(order & 64) || (order & 1024) || coordinate >= c.texgen_count || !is_drawing) continue;
            define("RELIEF_MAP", std::to_string(map));
            define("RELIEF_COORDINATE", std::to_string(coordinate));
            break;
        }
    }
    define("COLOUR_COUNT", list({c.colour_count}));
    define("CHANNEL_LIST", list({c.channels[0], c.channels[1], c.channels[2], c.channels[3]}));
    define("TEXGEN_COUNT", list({c.texgen_count}));
    define("TEXGEN_LIST", texgens);
    define("USE_FINALS", list({c.use_finals}));
    define("STAGES", stages);
    define("LAST_STAGE", stage(c.stage_count - 1));
    define("SWAPS", "uint4(" + list({c.swaps[0], c.swaps[1], c.swaps[2], c.swaps[3]}) + ")");
    define("ALPHA_TESTS", list({c.alpha_tests}));
    define("FOG", list({c.fog}));
    define("LOGIC", list({c.logic}));
    return text;
}

void GxPipelines::use_file(const std::filesystem::path& path, std::uint32_t samples) {
    file_ = std::make_unique<RecordFile>(path, hash_bytes(k_gx_source) + sizeof(Combination));
    std::vector<Combination> combinations;
    for (RecordFile::Record& record : file_->take()) {
        if (record.kind == kCombination && record.bytes.size() == sizeof(Combination)) {
            std::memcpy(&combinations.emplace_back(), record.bytes.data(), sizeof(Combination));
        } else if (record.kind == kCode && record.bytes.size() > sizeof(std::uint64_t)) {
            std::uint64_t key = 0;
            std::memcpy(&key, record.bytes.data(), sizeof key);
            special_shaders_[key].code.assign(record.bytes.begin() + sizeof key, record.bytes.end());
        }
    }
    remembered_.insert(combinations.begin(), combinations.end());
    for (Combination& combination : combinations) {
        if (combination.key.samples > 1) combination.key.samples = static_cast<std::uint16_t>(samples);
        if (samples == 1) combination.key.each_sample = false;
        Special& special = special_[combination];
        if (!special.asked) ask(combination, special);
    }
    ask_for_usual(samples);
}

void GxPipelines::ask(const Combination& combination, Special& special) {
    special.asked = true;
    workers_[next_worker_++ % workers_.size()].add(
        [this, combination, &special] { make_special(combination, special); });
}

// With any number of samples it is the same: the player may change it.
void GxPipelines::remember(const Combination& combination) {
    Combination one = combination;
    if (one.key.samples > 1) one.key.samples = 2;
    {
        const std::scoped_lock lock(mutex_);
        if (!remembered_.insert(one).second) return;
    }
    if (file_) file_->add(kCombination, {reinterpret_cast<const std::uint8_t*>(&one), sizeof one});
}

void GxPipelines::make_special(const Combination& combination, Special& special) {
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    try {
        const SlowNote note("making special shaders");
        const std::string settings = describe(combination);
        SDL_GPUShader* const vertex = special_shader(settings, "vertex_main", false, kVertexBlocks,
                                                             combination.key.round ? kTextureCount : 0);
        SDL_GPUShader* const pixel =
            special_shader(settings, combination.key.logic ? "logic_main" : "pixel_main", true,
                           combination.key.rich ? 2 : 1);
        SDL_GPUGraphicsPipeline* const pipeline = make(combination.key, vertex, pixel);
        rehearse(pipeline, combination.key.samples, combination.key.round != 0);
        special.pipeline = pipeline;
        remember(combination);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "drawing something more slowly: %s\n", error.what());
    }
}

SDL_GPUShader* GxPipelines::special_shader(const std::string& settings, const char* entry, bool pixel,
                                           Uint32 blocks, Uint32 buffers) {
    const std::string name = entry + settings;
    const std::uint64_t key = hash_bytes({reinterpret_cast<const std::uint8_t*>(name.data()), name.size()});
    SpecialShader* special = nullptr;
    {
        const std::scoped_lock lock(mutex_);
        special = &special_shaders_[key];  // stays in place while others are added
    }
    std::call_once(special->once, [&] {
        std::vector<std::uint8_t> code = std::exchange(special->code, {});
        if (code.empty()) {
            const std::string_view source(reinterpret_cast<const char*>(k_gx_source), sizeof k_gx_source);
            const std::string side = pixel ? "#define PIXEL_SIDE\n" : "";
            code = compile_shader(side + settings + std::string(source), entry, pixel ? "ps" : "vs");
            std::vector<std::uint8_t> record(sizeof key);
            std::memcpy(record.data(), &key, sizeof key);
            record.insert(record.end(), code.begin(), code.end());
            if (file_) file_->add(kCode, record);
        }
        special->shader = load_shader(device_, code, entry, pixel, pixel ? kTextureCount : 0,
                                      blocks, SDL_GPU_SHADERFORMAT_DXBC, buffers);
    });
    return special->shader;
}

// The driver leaves some milliseconds of work for the first time that something is drawn with each
// pipeline. So that it does not hold up the game, this draws with it, and then does not send it.
void GxPipelines::rehearse(SDL_GPUGraphicsPipeline* pipeline, std::uint32_t samples, bool round) {
    Targets targets;
    {
        const std::scoped_lock lock(targets_mutex_);
        Targets& kept = targets_[samples];
        if (!kept.depth) {
            kept.colour = create_texture(device_, kColourFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, 4, 4, 1,
                                         samples);
            kept.depth = create_texture(device_, kDepthFormat, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, 4, 4,
                                        1, samples);
        }
        targets = kept;
    }
    SDL_GPUCommandBuffer* const commands =
        check(SDL_AcquireGPUCommandBuffer(device_), "The graphics card is not responding");
    SDL_GPUColorTargetInfo colour{};
    colour.texture = targets.colour;
    colour.load_op = SDL_GPU_LOADOP_LOAD;
    colour.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = targets.depth;
    depth.load_op = SDL_GPU_LOADOP_LOAD;
    depth.store_op = SDL_GPU_STOREOP_STORE;
    depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(commands, &colour, 1, &depth);
    SDL_BindGPUGraphicsPipeline(pass, pipeline);
    const SDL_GPUBufferBinding buffer{buffer_, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &buffer, 1);
    SDL_BindGPUIndexBuffer(pass, &buffer, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    if (round) {
        std::array<SDL_GPUBuffer*, kTextureCount> buffers;
        buffers.fill(corners_);
        SDL_BindGPUVertexStorageBuffers(pass, 0, buffers.data(), kTextureCount);
    }
    std::array<SDL_GPUTextureSamplerBinding, kTextureCount> bindings;
    bindings.fill({texture_, sampler_});
    SDL_BindGPUFragmentSamplers(pass, 0, bindings.data(), kTextureCount);
    const Uint4 nothing{};
    for (Uint32 block = 0; block < kVertexBlocks; ++block) {
        SDL_PushGPUVertexUniformData(commands, block, &nothing, sizeof nothing);
    }
    for (Uint32 block = 0; block < 2; ++block) {
        SDL_PushGPUFragmentUniformData(commands, block, &nothing, sizeof nothing);
    }
    SDL_DrawGPUIndexedPrimitives(pass, 3, 1, 0, 0, 0);
    SDL_EndGPURenderPass(pass);
    SDL_CancelGPUCommandBuffer(commands);
}

SDL_GPUGraphicsPipeline* GxPipelines::make(const PipelineKey& key, SDL_GPUShader* vertex, SDL_GPUShader* pixel) {
    SDL_GPUVertexBufferDescription buffer{};
    buffer.pitch = key.wide ? sizeof(GxWideVertex) : sizeof(GxVertex);
    buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    constexpr Uint32 kUv = offsetof(GxVertex, uv), kMatrices = offsetof(GxVertex, matrices);
    std::array<SDL_GPUVertexAttribute, 15> attributes{{
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, position)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GxVertex, normal)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GxVertex, colour)},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GxVertex, colour) + 4},
        {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, kUv},
    }};
    for (Uint32 i = 1; i < 8; ++i) {
        attributes[4 + i] = {4 + i, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, kUv + i * 8};
        // The shader asks for them all, so the ones that are missing are read from two zeros.
        if (!key.wide) attributes[4 + i] = {4 + i, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE2_NORM, kMatrices + 10};
    }
    for (Uint32 i = 0; i < 3; ++i) {
        attributes[12 + i] = {12 + i, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, kMatrices + i * 4};
    }

    SDL_GPUColorTargetDescription target{};
    target.format = kColourFormat;
    SDL_GPUColorTargetBlendState& blend = target.blend_state;
    blend.enable_color_write_mask = true;
    if (key.blend & 8) {
        blend.color_write_mask |=
            SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
    }
    if (key.blend & 16) blend.color_write_mask |= SDL_GPU_COLORCOMPONENT_A;
    const auto factor = [&](std::uint32_t n, bool source, bool for_alpha) {
        switch (n) {
        case 0: return SDL_GPU_BLENDFACTOR_ZERO;
        case 1: return SDL_GPU_BLENDFACTOR_ONE;
        case 2:
            return source ? for_alpha ? SDL_GPU_BLENDFACTOR_DST_ALPHA : SDL_GPU_BLENDFACTOR_DST_COLOR
                   : for_alpha ? SDL_GPU_BLENDFACTOR_SRC_ALPHA
                               : SDL_GPU_BLENDFACTOR_SRC_COLOR;
        case 3:
            return source ? for_alpha ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA
                                      : SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR
                   : for_alpha ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
                               : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
        case 4: return SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        case 5: return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        case 6: return key.has_alpha ? SDL_GPU_BLENDFACTOR_DST_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
        default:
            return key.has_alpha ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA
                                 : SDL_GPU_BLENDFACTOR_ZERO;
        }
    };
    if (key.blend & 0x800) {
        blend.enable_blend = true;
        blend.color_blend_op = blend.alpha_blend_op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
        blend.src_color_blendfactor = blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blend.src_alpha_blendfactor = blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    } else if (key.blend & 1) {
        const std::uint32_t source = bits(key.blend, 8, 3), under = bits(key.blend, 5, 3);
        blend.enable_blend = true;
        blend.color_blend_op = blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        blend.src_color_blendfactor = factor(source, true, false);
        blend.dst_color_blendfactor = factor(under, false, false);
        blend.src_alpha_blendfactor = factor(source, true, true);
        blend.dst_alpha_blendfactor = factor(under, false, true);
    }
    if (key.blend & PipelineKey::kPlainAlpha) {
        blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    }

    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = pixel;
    info.vertex_input_state.vertex_buffer_descriptions = &buffer;
    info.vertex_input_state.num_vertex_buffers = 1;
    info.vertex_input_state.vertex_attributes = attributes.data();
    info.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(attributes.size());
    if (key.round) info.vertex_input_state = {};  // it reads them itself
    info.primitive_type =
        key.lines ? SDL_GPU_PRIMITIVETYPE_LINELIST : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_CLOCKWISE;
    info.rasterizer_state.cull_mode = key.cull == 1   ? SDL_GPU_CULLMODE_BACK
                                      : key.cull == 2 ? SDL_GPU_CULLMODE_FRONT
                                                      : SDL_GPU_CULLMODE_NONE;
    info.rasterizer_state.enable_depth_clip = true;
    const bool depth = key.depth & 1;
    constexpr std::array kCompare{
        SDL_GPU_COMPAREOP_NEVER,   SDL_GPU_COMPAREOP_LESS,      SDL_GPU_COMPAREOP_EQUAL,
        SDL_GPU_COMPAREOP_LESS_OR_EQUAL, SDL_GPU_COMPAREOP_GREATER, SDL_GPU_COMPAREOP_NOT_EQUAL,
        SDL_GPU_COMPAREOP_GREATER_OR_EQUAL, SDL_GPU_COMPAREOP_ALWAYS};
    info.depth_stencil_state.enable_depth_test = depth;
    info.depth_stencil_state.enable_depth_write = depth && (key.depth & 16);
    info.depth_stencil_state.compare_op = kCompare[bits(key.depth, 1, 3)];
    info.multisample_state.sample_count = sample_count(key.samples);
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = kDepthFormat;
    return check(SDL_CreateGPUGraphicsPipeline(device_, &info),
                 "Could not set up the graphics card for a surface");
}

}  // namespace purple
