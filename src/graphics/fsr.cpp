#include "graphics/fsr.h"

#include <atomic>
#include <cstdio>
#include <optional>
#include <utility>

#include "graphics/d3d12_access.h"
#include "graphics/gpu_tools.h"

// AMD's own files.
#include <dx12/ffx_api_dx12.h>
#include <ffx_api_loader.h>
#include <ffx_framegeneration.h>
#include <ffx_upscale.h>

namespace purple {
namespace {

constexpr std::uint32_t kReadable = FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ;

FfxApiResource resource_of(SDL_GPUTexture* texture, std::uint32_t format, const Fsr::Size& size,
                           std::uint32_t usage = FFX_API_RESOURCE_USAGE_READ_ONLY) {
    FfxApiResource resource{};
    resource.resource = purple_d3d12_texture(texture);
    resource.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    resource.description.format = format;
    resource.description.width = size.width;
    resource.description.height = size.height;
    resource.description.depth = 1;
    resource.description.mipCount = 1;
    resource.description.usage = usage;
    resource.state = kReadable;
    return resource;
}

// What both have in common.
template <class Desc>
void describe(Desc& desc, const Fsr::Scene& scene) {
    desc.depth = resource_of(scene.depth, FFX_API_SURFACE_FORMAT_R32_FLOAT, scene.size,
                             FFX_API_RESOURCE_USAGE_DEPTHTARGET);
    desc.motionVectors = resource_of(scene.motion, FFX_API_SURFACE_FORMAT_R16G16_FLOAT, scene.size);
    desc.jitterOffset = {scene.jitter[0], scene.jitter[1]};
    desc.motionVectorScale = {static_cast<float>(scene.size.width), static_cast<float>(scene.size.height)};
    desc.renderSize = {scene.size.width, scene.size.height};
    desc.frameTimeDelta = scene.milliseconds;
    desc.cameraNear = scene.nearest;
    desc.cameraFar = scene.farthest;
    desc.cameraFovAngleVertical = scene.view_angle;
    desc.viewSpaceToMetersFactor = 0.01f;  // Spyro is about a hundred units tall
}

}  // namespace

struct Fsr::Impl {
    SDL_GPUDevice* device = nullptr;
    HMODULE module = nullptr;
    ffxFunctions call{};
    ffxCreateBackendDX12Desc backend{};

    Size enlarger_for;
    ffxContext enlarger = nullptr;
    bool enlarger_fails = false;

    ffxContext swapchain_context = nullptr;
    IDXGISwapChain4* swapchain = nullptr;  // SDL's: we do not keep it alive
    ffxContext generator = nullptr;
    Size generator_for;
    std::uint64_t frame = 0;
    std::atomic<std::uint64_t> made = 0;

    // SDL calls a plain function, and there is only one window.
    static inline Impl* making = nullptr;

    bool works(ffxReturnCode_t code, const char* what) const {
        if (code == FFX_API_RETURN_OK) return true;
        std::fprintf(stderr, "FSR could not %s (%u)\n", what, static_cast<unsigned>(code));
        return false;
    }

    void forget(ffxContext& context) const {
        if (!context) return;
        SDL_WaitForGPUIdle(device);
        call.DestroyContext(&context, nullptr);
        context = nullptr;
    }

    static HRESULT make_swapchain(void* factory, void* queue, HWND window, DXGI_SWAP_CHAIN_DESC1* about,
                                  DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen, IDXGISwapChain1** made) {
        Impl& self = *making;
        self.forget_window();  // SDL also makes them again to wait for the screen or stop doing it
        ffxCreateContextDescFrameGenerationSwapChainForHwndDX12 desc{};
        desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12;
        desc.swapchain = &self.swapchain;
        desc.hwnd = window;
        desc.desc = about;
        desc.fullscreenDesc = fullscreen;
        desc.dxgiFactory = static_cast<IDXGIFactory*>(factory);
        desc.gameQueue = static_cast<ID3D12CommandQueue*>(queue);
        if (!self.works(self.call.CreateContext(&self.swapchain_context, &desc.header, nullptr),
                        "take the window")) {
            self.swapchain = nullptr;
            self.swapchain_context = nullptr;
            return static_cast<IDXGIFactory2*>(factory)->CreateSwapChainForHwnd(
                static_cast<IUnknown*>(queue), window, about, fullscreen, nullptr, made);
        }
        *made = self.swapchain;
        return S_OK;
    }

    // The scene may have any size up to that of the finished picture.
    void make_enlarger(const Size& size) {
        if (enlarger_for == size) return;
        forget(enlarger);
        enlarger_for = size;
        ffxCreateContextDescUpscale desc{};
        desc.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &backend.header};
        desc.flags = FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
        desc.maxRenderSize = desc.maxUpscaleSize = {size.width, size.height};
        enlarger_fails = !works(call.CreateContext(&enlarger, &desc.header, nullptr), "start");
    }

    void make_generator(const Size& window) {
        if (generator_for == window) return;
        forget_generator();
        ffxCreateContextDescFrameGeneration desc{};
        desc.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION, &backend.header};
        desc.displaySize = desc.maxRenderSize = {window.width, window.height};
        desc.backBufferFormat = FFX_API_SURFACE_FORMAT_B8G8R8A8_UNORM;
        if (!works(call.CreateContext(&generator, &desc.header, nullptr), "start making pictures in between")) {
            generator = nullptr;
        }
        generator_for = window;
    }

    // When SDL has let go of the window's pictures, there is still what was behind them.
    void forget_window() {
        swapchain = nullptr;
        forget_generator();
        forget(swapchain_context);
    }

    void configure(bool enabled, const FfxApiResource& flatless, const Part& part) {
        ffxConfigureDescFrameGeneration desc{};
        desc.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
        desc.swapChain = swapchain;
        desc.frameGenerationEnabled = enabled;
        desc.HUDLessColor = flatless;
        desc.generationRect = {part.left, part.top, part.width, part.height};
        desc.frameID = frame;
        desc.frameGenerationCallback = [](ffxDispatchDescFrameGeneration* params, void* self) {
            Impl& impl = *static_cast<Impl*>(self);
            ++impl.made;
            return impl.call.Dispatch(&impl.generator, &params->header);
        };
        desc.frameGenerationCallbackUserContext = this;
        works(call.Configure(&generator, &desc.header), "set up the pictures in between");
    }

    void forget_generator() {
        if (!generator) return;
        if (swapchain) configure(false, {}, {});
        forget(generator);
        generator_for = {};
    }
};

Fsr::Fsr(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

std::unique_ptr<Fsr> Fsr::load(SDL_GPUDevice* device) {
    auto impl = std::make_unique<Impl>();
    impl->device = device;
    // Only from the folder of the game.
    impl->module = LoadLibraryExW(L"amd_fidelityfx_dx12.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    if (!impl->module) return nullptr;
    ffxLoadFunctions(&impl->call, impl->module);
    const ffxFunctions& call = impl->call;
    if (!call.CreateContext || !call.DestroyContext || !call.Configure || !call.Query || !call.Dispatch) {
        FreeLibrary(impl->module);
        return nullptr;
    }
    void *d3d12_device = nullptr, *queue = nullptr;
    purple_d3d12_device(device, &d3d12_device, &queue);
    impl->backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    impl->backend.device = static_cast<ID3D12Device*>(d3d12_device);
    return std::unique_ptr<Fsr>(new Fsr(std::move(impl)));
}

Fsr::~Fsr() {
    set_window(false);
    impl_->forget(impl_->enlarger);
    FreeLibrary(impl_->module);
}

std::uint64_t Fsr::made() const { return impl_->made; }

void Fsr::get_ready(Size size, Size window) {
    impl_->make_enlarger(size);
    if (impl_->swapchain && window != Size{}) impl_->make_generator(window);
}

bool Fsr::enlarge(SDL_GPUCommandBuffer* commands, const Scene& scene, SDL_GPUTexture* to, Size size) {
    Impl& fsr = *impl_;
    fsr.make_enlarger(size);
    if (fsr.enlarger_fails) return false;
    ffxDispatchDescUpscale desc{};
    desc.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    desc.commandList = purple_d3d12_commands(commands);
    describe(desc, scene);
    desc.color = resource_of(scene.colour, FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM, scene.size);
    desc.output = resource_of(to, FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM, size, FFX_API_RESOURCE_USAGE_UAV);
    desc.upscaleSize = {size.width, size.height};
    desc.enableSharpening = true;
    desc.sharpness = 0.2f;
    desc.preExposure = 1;
    desc.reset = scene.restart;
    desc.flags = FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
    fsr.enlarger_fails = !fsr.works(fsr.call.Dispatch(&fsr.enlarger, &desc.header), "draw");
    return !fsr.enlarger_fails;
}

void Fsr::set_window(bool generates) {
    Impl& fsr = *impl_;
    fsr.forget_window();
    generates_ = generates;
    Impl::making = generates ? &fsr : nullptr;
    purple_d3d12_create_swapchain = generates ? &Impl::make_swapchain : nullptr;
}

void Fsr::prepare(SDL_GPUCommandBuffer* commands, const Scene& scene, SDL_GPUTexture* flatless, Size window,
                  const Part& part) {
    Impl& fsr = *impl_;
    if (!fsr.swapchain) return;
    fsr.make_generator(window);
    if (!fsr.generator) return;
    ++fsr.frame;
    fsr.configure(!scene.restart, resource_of(flatless, FFX_API_SURFACE_FORMAT_B8G8R8A8_UNORM, window), part);
    ffxDispatchDescFrameGenerationPrepareCameraInfo camera{};
    camera.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO;
    for (std::size_t i = 0; i < 3; ++i) {
        camera.cameraPosition[i] = scene.place[i];
        camera.cameraRight[i] = scene.axes[0][i];
        camera.cameraUp[i] = scene.axes[1][i];
        camera.cameraForward[i] = scene.axes[2][i];
    }
    ffxDispatchDescFrameGenerationPrepare desc{};
    desc.header = {FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE, &camera.header};
    desc.frameID = fsr.frame;
    desc.commandList = purple_d3d12_commands(commands);
    describe(desc, scene);
    fsr.works(fsr.call.Dispatch(&fsr.generator, &desc.header), "follow the picture");
}

void Fsr::prepare_nothing() {
    Impl& fsr = *impl_;
    if (!fsr.swapchain || !fsr.generator) return;
    ++fsr.frame;
    fsr.configure(false, {}, {});
}

}  // namespace purple
