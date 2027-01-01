# Run by SDL3.cmake in the folder of SDL's source: gives us access to what is behind its types, and
# lets us make the swapchain ourselves. It also fixes a crash: SDL noticed that a table for the graphics card
# was full only if it ended exactly at its end, and otherwise wrote after it. Nothing else in SDL changes.
set(file src/gpu/d3d12/SDL_gpu_d3d12.c)
file(READ ${file} text)
if(text MATCHES "purple_d3d12_create_swapchain")
  return()
endif()

function(replace_once from to)
  string(FIND "${text}" "${from}" first)
  string(FIND "${text}" "${from}" last REVERSE)
  if(first EQUAL -1 OR NOT first EQUAL last)
    message(FATAL_ERROR "This SDL is not the one that we know. Look at cmake/PatchSDL.cmake")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  set(text "${text}" PARENT_SCOPE)
endfunction()

replace_once("typedef struct D3D12Renderer D3D12Renderer;"
  "HRESULT (*purple_d3d12_create_swapchain)(void *factory, void *queue, HWND window,
    DXGI_SWAP_CHAIN_DESC1 *about, DXGI_SWAP_CHAIN_FULLSCREEN_DESC *fullscreen, IDXGISwapChain1 **made) = NULL;
typedef struct D3D12Renderer D3D12Renderer;")
replace_once("    res = IDXGIFactory4_CreateSwapChainForHwnd("
  "    res = purple_d3d12_create_swapchain
        ? purple_d3d12_create_swapchain(renderer->factory, renderer->commandQueue, dxgiHandle, &swapchainDesc, &fullscreenDesc, &swapchain)
        : IDXGIFactory4_CreateSwapChainForHwnd(")
replace_once("->currentDescriptorIndex >= commandBuffer->gpuDescriptorHeaps[heapType]->maxDescriptors)"
  "->currentDescriptorIndex + resourceHandleCount > commandBuffer->gpuDescriptorHeaps[heapType]->maxDescriptors)")
file(READ ${CMAKE_CURRENT_LIST_DIR}/sdl_d3d12_access.c access)
file(WRITE ${file} "${text}\n${access}")
