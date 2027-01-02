#pragma once

#define NOMINMAX
#include <windows.h>
//
#include <DirectML.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

#include "formats/texture.h"

namespace purple {

using GpuBuffer = Microsoft::WRL::ComPtr<ID3D12Resource>;

// What a layer of a model knows. It looks at 3x3 pixels.
struct LayerNumbers {
    std::vector<float> weights, bias;
};

// Reads the file of a model, as ncnn keeps them: one layer after another, with nothing that says what each is.
class ModelFile {
public:
    explicit ModelFile(const std::filesystem::path& path);
    LayerNumbers read_layer(UINT inputs, UINT outputs);
    std::vector<float> read_floats(std::size_t count);
    // Throws if there is something left.
    void end();

private:
    void read(void* to, std::size_t size);
    std::ifstream file_;
};

// Runs models that make pictures larger on the graphics card, with DirectML, which is part of Windows 10 and 11: a list
// of layers, and shaders of ours between them. The numbers of a picture go one plane after another.
// All throw std::runtime_error if something goes wrong.
class ModelRunner {
public:
    [[nodiscard]] static bool is_possible();
    ModelRunner();
    ~ModelRunner();
    ModelRunner(const ModelRunner&) = delete;
    ModelRunner& operator=(const ModelRunner&) = delete;

    // Numbers with 16 bits are enough, and much faster. Some old cards do not have them.
    [[nodiscard]] bool is_half() const { return is_half_; }
    [[nodiscard]] UINT64 bytes(UINT64 numbers) const { return numbers * (is_half_ ? 2 : 4); }
    [[nodiscard]] GpuBuffer make_buffer(UINT64 size, D3D12_HEAP_TYPE where = D3D12_HEAP_TYPE_DEFAULT) const;

    struct Layer {
        const LayerNumbers* numbers;
        UINT width, height, inputs, outputs;
        const GpuBuffer& from;
        const GpuBuffer& to;
        UINT first_output = 0;       // which plane is the first that it writes
        bool keeps_negative = true;  // or makes them five times smaller
    };
    // The numbers have to last until finish_layers.
    void add_layer(const Layer& layer);
    void finish_layers();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> make_shader(std::span<const BYTE> code) const;

    // A piece of work that is always the same, with what goes in and what comes out.
    class Work {
    public:
        // What it does, in order.
        void send(const GpuBuffer& to);  // what is in from_bytes
        void run_layer(std::size_t i);
        struct Shader {
            const Microsoft::WRL::ComPtr<ID3D12PipelineState>& code;
            std::array<ID3D12Resource*, 3> buffers;  // u0 to u2
            UINT width, height, number = 0;
            float factor = 0;
            ID3D12Resource* more = nullptr;  // t0
        };
        void run_shader(const Shader& shader, UINT groups_across, UINT groups_down);
        void run_shader_on_all(const Shader& shader, UINT64 numbers);  // those that change all where they are
        void copy(const GpuBuffer& from, const GpuBuffer& to, UINT64 size);
        void receive(const GpuBuffer& from);  // to to_bytes
        // Windows stops a graphics card that works for two seconds without a pause. This is a pause.
        void next_part();
        void finish();

        void* from_bytes = nullptr;
        const std::uint8_t* to_bytes = nullptr;

    private:
        friend class ModelRunner;
        ModelRunner* runner_ = nullptr;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> memory_;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commands_;  // the part that is being told
        std::vector<Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList>> parts_;
        void start_part();
        GpuBuffer from_, to_;
        UINT64 number_ = 0;
        void change(const GpuBuffer& what, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after);
        void wait_for_last();
    };
    Work make_work(UINT64 bytes_in, UINT64 bytes_out);
    // Writes the colours of a picture where the work takes them from: numbers from 0 to 1.
    void give_colours(const Image& picture, Work& work) const;
    void start(Work& work);
    void wait(const Work& work) const;

private:
    struct Step;
    [[nodiscard]] std::vector<std::uint8_t> as_numbers(std::span<const float> from) const;

    bool is_half_ = true;
    std::array<std::uint32_t, 256> number_of_{};  // for each byte, the number from 0 to 1
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    UINT64 signals_ = 0;
    Microsoft::WRL::ComPtr<IDMLDevice> dml_;
    Microsoft::WRL::ComPtr<IDMLCommandRecorder> recorder_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> descriptors_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> shader_inputs_;
    GpuBuffer temporary_, kept_;
    std::vector<Step> steps_;
    std::vector<std::uint8_t> numbers_;  // of all the layers, until they are sent
};

}  // namespace purple
