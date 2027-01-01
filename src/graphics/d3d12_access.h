#pragma once

#include <SDL3/SDL_gpu.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <dxgi1_5.h>

// What SDL has behind its own types. We add these to it when we build it: see cmake/PatchSDL.cmake.
extern "C" {
void purple_d3d12_device(SDL_GPUDevice* device, void** d3d12_device, void** queue);
// An ID3D12GraphicsCommandList. Whoever writes commands in it leaves it unusable for SDL, other than to send it.
void* purple_d3d12_commands(SDL_GPUCommandBuffer* commands);
// An ID3D12Resource. Between passes, one that shaders can read is ready to be read.
void* purple_d3d12_texture(SDL_GPUTexture* texture);
// If there is one, it makes the window's pictures instead of Direct3D.
extern HRESULT (*purple_d3d12_create_swapchain)(void* factory, void* queue, HWND window,
                                                DXGI_SWAP_CHAIN_DESC1* about,
                                                DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen,
                                                IDXGISwapChain1** made);
}
