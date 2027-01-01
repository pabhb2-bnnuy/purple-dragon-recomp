#pragma once

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

#include "formats/texture.h"

namespace purple {

constexpr SDL_GPUTextureFormat kColourFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr SDL_GPUTextureFormat kDepthFormat = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
constexpr SDL_GPUTextureFormat kMotionFormat = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;

template <typename T>
T* check(T* object, const char* what) {
    if (!object) throw std::runtime_error(std::string(what) + ": " + SDL_GetError());
    return object;
}
inline void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string(what) + ": " + SDL_GetError());
}

SDL_GPUShader* load_shader(SDL_GPUDevice* device, std::span<const std::uint8_t> code, const char* entry,
                           bool pixel, Uint32 texture_count, Uint32 uniform_count,
                           SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_DXIL,
                           Uint32 buffer_count = 0);

SDL_GPUTexture* create_texture(SDL_GPUDevice* device, SDL_GPUTextureFormat format,
                               SDL_GPUTextureUsageFlags usage, Uint32 w, Uint32 h, Uint32 levels = 1,
                               std::uint32_t samples = 1);

SDL_GPUSampleCount sample_count(std::uint32_t samples);

// Fills a new texture, and its smaller copies if it has them.
void upload_texture(SDL_GPUDevice* device, SDL_GPUTexture* texture, const Image& image, bool mipmaps);

// Draws a rectangle, with no blending. On the canvas, which has this many samples, there is also depth,
// and `compare` says over what it draws.
// What to do with what is there. Double multiplies it by twice the new colour.
enum class Mix { Replace, Multiply, Add, Lighten, Cover, Double };
SDL_GPUGraphicsPipeline* create_simple_pipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex,
                                                SDL_GPUShader* pixel, SDL_GPUTextureFormat format,
                                                SDL_GPUColorComponentFlags channels, bool on_canvas,
                                                bool write_depth, std::uint32_t samples = 1,
                                                SDL_GPUCompareOp compare = SDL_GPU_COMPAREOP_ALWAYS,
                                                Mix mix = Mix::Replace);

}  // namespace purple
