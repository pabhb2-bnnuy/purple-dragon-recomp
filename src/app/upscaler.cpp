#include "app/upscaler.h"

#define NOMINMAX
#include <windows.h>
//
#include <SDL3/SDL.h>
#include <share.h>

#include <array>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "textures/enlarge.h"
#include "video/enlarge_video.h"

namespace purple {
namespace {

namespace fs = std::filesystem;

std::string to_text(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

fs::path tool_folder() {
    const std::string_view base = SDL_GetBasePath() ? SDL_GetBasePath() : "";
    return fs::path(std::u8string(base.begin(), base.end())) / "upscaler";
}

struct Destroy {
    void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
};
using Surface = std::unique_ptr<SDL_Surface, Destroy>;

// Windows shares the graphics card between programs like this one and the game.
void let_others_go_first(SDL_Process* process) {
    const auto id = static_cast<DWORD>(
        SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0));
    const HANDLE handle = id ? OpenProcess(PROCESS_SET_INFORMATION | PROCESS_QUERY_INFORMATION, FALSE, id) : nullptr;
    if (!handle) return;
    SetPriorityClass(handle, IDLE_PRIORITY_CLASS);
    using SetGpuPriority = LONG(APIENTRY*)(HANDLE, int);
    constexpr int kIdle = 0;  // D3DKMT_SCHEDULINGPRIORITYCLASS_IDLE
    const HMODULE gdi = LoadLibraryExW(L"gdi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto set = gdi ? reinterpret_cast<SetGpuPriority>(
                               reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTSetProcessSchedulingPriorityClass")))
                         : nullptr;
    if (set) set(handle, kIdle);
    CloseHandle(handle);
}

struct Model {
    const char* name;  // what the program calls it
    const char* file;
    std::uint32_t larger;
};
Model about(EnlargeModel model) {
    static_assert(kLarger == 4 && kLargerVideo == 3, "each model is for one size");
    if (model == EnlargeModel::Textures) return {"fp16", "fp16.bin", kLarger};
    return {"realesr-animevideov3", "realesr-animevideov3-x3.bin", kLargerVideo};
}

}  // namespace

bool Upscaler::has(EnlargeModel model) {
    std::error_code ignored;
    const fs::path folder = tool_folder();
    return fs::exists(folder / "realesrgan-ncnn-vulkan.exe", ignored) &&
           fs::exists(folder / "models" / about(model).file, ignored);
}

Upscaler::Upscaler(EnlargeModel model, const fs::path& from, const fs::path& to) {
    const fs::path folder = tool_folder();
    const auto [name, file, larger] = about(model);
    // The last ones are how many files it reads, makes larger and writes at once: writing is what takes longest.
    const std::array<std::string, 13> words{to_text(folder / "realesrgan-ncnn-vulkan.exe"), "-i", to_text(from), "-o",
                                            to_text(to), "-m", to_text(folder / "models"), "-n", name, "-s",
                                            std::to_string(larger), "-j", model == EnlargeModel::Videos ? "2:2:6" : "1:2:2"};
    std::array<const char*, words.size() + 1> arguments{};
    for (std::size_t i = 0; i < words.size(); ++i) arguments[i] = words[i].c_str();
    const SDL_PropertiesID how = SDL_CreateProperties();
    SDL_SetPointerProperty(how, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, arguments.data());
    SDL_SetBooleanProperty(how, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    process_ = SDL_CreateProcessWithProperties(how);
    SDL_DestroyProperties(how);
    if (!process_) throw std::runtime_error(SDL_GetError());
    let_others_go_first(process_);
}

Upscaler::~Upscaler() {
    if (!has_ended()) {
        SDL_KillProcess(process_, true);
        SDL_WaitProcess(process_, true, nullptr);
    }
    SDL_DestroyProcess(process_);
}

bool Upscaler::has_ended() {
    if (!ended_) ended_ = SDL_WaitProcess(process_, false, nullptr);
    return ended_;
}

void write_png(Image& image, const fs::path& path) {
    const Surface surface(SDL_CreateSurfaceFrom(static_cast<int>(image.width), static_cast<int>(image.height),
                                                SDL_PIXELFORMAT_RGBA32, image.rgba.data(),
                                                static_cast<int>(image.width * 4)));
    const Surface opaque(surface ? SDL_ConvertSurface(surface.get(), SDL_PIXELFORMAT_RGB24) : nullptr);
    if (!opaque || !SDL_SavePNG(opaque.get(), to_text(path).c_str())) throw std::runtime_error(SDL_GetError());
}

Image read_png(const fs::path& path) {
    const Surface file(SDL_LoadPNG(to_text(path).c_str()));
    const Surface surface(file ? SDL_ConvertSurface(file.get(), SDL_PIXELFORMAT_RGBA32) : nullptr);
    if (!surface) throw std::runtime_error(SDL_GetError());
    Image image{static_cast<std::uint32_t>(surface->w), static_cast<std::uint32_t>(surface->h), {}};
    const std::size_t row = std::size_t{image.width} * 4;
    image.rgba.resize(row * image.height);
    for (std::size_t y = 0; y < image.height; ++y) {
        std::memcpy(&image.rgba[y * row],
                    static_cast<const std::uint8_t*>(surface->pixels) + y * static_cast<std::size_t>(surface->pitch), row);
    }
    return image;
}

// The other program may still be writing it: then it cannot be opened like this. All PNG files end alike.
bool is_whole_png(const fs::path& path) {
    constexpr std::string_view kEnd = "IEND\xAE\x42\x60\x82";
    std::ifstream file(path, std::ios::binary, _SH_DENYWR);
    std::array<char, kEnd.size()> end{};
    return file && file.seekg(-static_cast<std::streamoff>(kEnd.size()), std::ios::end) &&
           file.read(end.data(), end.size()) && std::string_view(end.data(), end.size()) == kEnd;
}

}  // namespace purple
