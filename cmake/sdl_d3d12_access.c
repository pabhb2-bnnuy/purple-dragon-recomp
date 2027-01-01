// Goes at the end of SDL's file for Direct3D 12 (see PatchSDL.cmake). SDL does not say what is
// behind its own types, and FSR needs to know. `src/graphics/d3d12_access.h` declares these.

#ifdef SDL_GPU_D3D12

void purple_d3d12_device(SDL_GPUDevice *device, void **d3d12_device, void **queue)
{
    D3D12Renderer *renderer = (D3D12Renderer *)device->driverData;
    *d3d12_device = renderer->device;
    *queue = renderer->commandQueue;
}

void *purple_d3d12_commands(SDL_GPUCommandBuffer *commands)
{
    return ((D3D12CommandBuffer *)commands)->graphicsCommandList;
}

void *purple_d3d12_texture(SDL_GPUTexture *texture)
{
    return ((D3D12TextureContainer *)texture)->activeTexture->resource;
}

#endif // SDL_GPU_D3D12
