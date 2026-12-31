#include "graphics/shader_compiler.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <d3dcompiler.h>

#include <stdexcept>

namespace purple {

std::vector<std::uint8_t> compile_shader(std::string_view source, const std::string& entry, const std::string& kind) {
    static const auto compile = [] {
        const HMODULE library = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return library ? reinterpret_cast<pD3DCompile>(GetProcAddress(library, "D3DCompile")) : nullptr;
    }();
    if (!compile) throw std::runtime_error("Windows does not have its shader compiler");
    ID3DBlob *code = nullptr, *messages = nullptr;
    const HRESULT result = compile(source.data(), source.size(), nullptr, nullptr, nullptr, entry.c_str(),
                                   (kind + "_5_1").c_str(), D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &messages);
    std::string text;
    if (messages) {
        text = static_cast<const char*>(messages->GetBufferPointer());
        messages->Release();
    }
    if (FAILED(result)) throw std::runtime_error("could not compile a shader: " + text);
    const auto* bytes = static_cast<const std::uint8_t*>(code->GetBufferPointer());
    std::vector<std::uint8_t> compiled(bytes, bytes + code->GetBufferSize());
    code->Release();
    return compiled;
}

}  // namespace purple
