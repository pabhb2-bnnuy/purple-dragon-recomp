#include "video/video_enlarger.h"

#define NOMINMAX
#include <windows.h>
//
#include <DirectML.h>
#include <DirectXPackedVector.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "shaders/enlarge_video_add_detail.h"
#include "shaders/enlarge_video_bend_negative.h"
#include "shaders/enlarge_video_finish.h"
#include "video/enlarge_video.h"

namespace purple {
namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT result, const char* what) {
    if (SUCCEEDED(result)) return;
    char code[16];
    std::snprintf(code, sizeof code, " (%08lx)", static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(what) + code);
}
constexpr const char* kNoCard = "this graphics card cannot make videos larger";
constexpr const char* kNoMemory = "not enough memory on the graphics card for the videos";

// The model: 18 layers, each of which looks at 3x3 pixels, and between them, a slope for what is below zero.
constexpr UINT kLayers = 18, kInside = 64, kColours = 3, kOut = 48;  // kOut: 3 colours of 4x4 pixels
constexpr UINT inputs_of(UINT layer) { return layer == 0 ? kColours : kInside; }
constexpr UINT outputs_of(UINT layer) { return layer + 1 == kLayers ? kOut : kInside; }

struct Layer {
    std::vector<float> weights, bias, slopes;  // the last one has no slopes
};

// As ncnn keeps them: the weights with 16 bits, after a mark, and the rest with 32.
std::vector<Layer> read_model(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    const auto read = [&](void* to, std::size_t size) {
        if (!file.read(static_cast<char*>(to), static_cast<std::streamsize>(size))) {
            throw std::runtime_error("the model for the videos cannot be read");
        }
    };
    std::vector<Layer> layers(kLayers);
    for (UINT i = 0; i < kLayers; ++i) {
        Layer& layer = layers[i];
        std::uint32_t mark = 0;
        read(&mark, sizeof mark);
        if (mark != 0x01306B47) throw std::runtime_error("the model for the videos is not the one expected");
        std::vector<DirectX::PackedVector::HALF> halves(std::size_t{inputs_of(i)} * outputs_of(i) * 9);
        read(halves.data(), halves.size() * 2);
        layer.weights.resize(halves.size());
        DirectX::PackedVector::XMConvertHalfToFloatStream(layer.weights.data(), 4, halves.data(), 2, halves.size());
        layer.bias.resize(outputs_of(i));
        read(layer.bias.data(), layer.bias.size() * 4);
        if (i + 1 == kLayers) break;
        layer.slopes.resize(kInside);
        read(layer.slopes.data(), layer.slopes.size() * 4);
    }
    return layers;
}

// Many numbers in four dimensions: how many pictures, how many numbers for each pixel, and height and width.
class Tensor {
public:
    Tensor(DML_TENSOR_DATA_TYPE type, std::array<UINT, 4> sizes, DML_TENSOR_FLAGS flags = DML_TENSOR_FLAG_NONE)
        : sizes_(sizes), buffer_{type, flags, 4, sizes_.data(), nullptr, 0, 0} {
        const UINT64 count = UINT64{sizes[0]} * sizes[1] * sizes[2] * sizes[3];
        buffer_.TotalTensorSizeInBytes = (count * (type == DML_TENSOR_DATA_TYPE_FLOAT16 ? 2 : 4) + 3) / 4 * 4;
    }
    Tensor(const Tensor&) = delete;
    Tensor& operator=(const Tensor&) = delete;

    [[nodiscard]] const DML_TENSOR_DESC* get() const { return &tensor_; }

private:
    std::array<UINT, 4> sizes_;
    DML_BUFFER_TENSOR_DESC buffer_;
    DML_TENSOR_DESC tensor_{DML_TENSOR_TYPE_BUFFER, &buffer_};
};

using CreateDml = HRESULT(WINAPI*)(ID3D12Device*, DML_CREATE_DEVICE_FLAGS, REFIID, void**);
CreateDml find_dml() {
    static const auto create = [] {
        const HMODULE library = LoadLibraryExW(L"directml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return library ? reinterpret_cast<CreateDml>(reinterpret_cast<void*>(GetProcAddress(library, "DMLCreateDevice")))
                       : nullptr;
    }();
    return create;
}

}  // namespace

bool VideoEnlarger::is_possible() { return find_dml() != nullptr; }

struct VideoEnlarger::Impl {
    // A picture that is being made.
    struct Turn {
        ComPtr<ID3D12CommandAllocator> memory;
        ComPtr<ID3D12GraphicsCommandList> commands;
        ComPtr<ID3D12Resource> from, to;  // that the processor sees
        void* from_bytes = nullptr;
        const std::uint8_t* to_bytes = nullptr;
        UINT64 number = 0;
    };
    // One layer of the model.
    struct Step {
        ComPtr<IDMLCompiledOperator> what;
        ComPtr<IDMLBindingTable> where;
        ComPtr<ID3D12Resource> numbers;  // the weights, as the graphics card likes them
        std::vector<DML_BUFFER_BINDING> given;
        ID3D12Resource* to = nullptr;  // where it leaves what it makes
    };

    Impl(const std::filesystem::path& model, std::uint32_t w, std::uint32_t h);
    ~Impl() {
        // What is being made has to end before the rest goes.
        if (fence && SUCCEEDED(queue->Signal(fence.Get(), ++signals))) fence->SetEventOnCompletion(signals, nullptr);
    }

    [[nodiscard]] UINT64 bytes(UINT numbers) const { return UINT64{numbers} * width * height * (is_half ? 2 : 4); }
    [[nodiscard]] UINT64 result_bytes() const {
        return UINT64{width} * height * kLargerVideo * kLargerVideo * 3 / 2;
    }
    [[nodiscard]] ComPtr<ID3D12Resource> make_buffer(UINT64 size, D3D12_HEAP_TYPE where) const;
    [[nodiscard]] std::vector<std::uint8_t> as_numbers(const std::vector<float>& from) const;
    void make_steps(const std::vector<Layer>& layers);
    void make_own_steps(const std::vector<Layer>& layers);
    void record(Turn& turn);
    void run(ID3D12GraphicsCommandList* commands) {
        ID3D12CommandList* const list = commands;
        queue->ExecuteCommandLists(1, &list);
        check(queue->Signal(fence.Get(), ++signals), kNoCard);
    }
    void wait_for(UINT64 number) const {
        check(fence->SetEventOnCompletion(number, nullptr), kNoCard);
        check(device->GetDeviceRemovedReason(), "the graphics card stopped while it made a video larger");
    }

    std::uint32_t width, height;
    bool is_half = true;
    std::array<std::uint32_t, 256> number_of{};  // for each byte
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    UINT64 signals = 0;
    ComPtr<IDMLDevice> dml;
    ComPtr<IDMLCommandRecorder> recorder;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    ComPtr<ID3D12Resource> original, temporary, result;
    std::array<ComPtr<ID3D12Resource>, 2> inside;  // from one to the other, and back
    ID3D12Resource* large = nullptr;  // the one that is free at the end, which has just the size that is needed then
    ComPtr<ID3D12Resource> slopes;
    std::vector<Step> steps;
    ComPtr<ID3D12RootSignature> own_inputs;
    ComPtr<ID3D12PipelineState> bend_negative, add_detail, finish;
    std::array<Turn, kAtOnce> turns;
    std::size_t started = 0, finished = 0;
};

ComPtr<ID3D12Resource> VideoEnlarger::Impl::make_buffer(UINT64 size, D3D12_HEAP_TYPE where) const {
    const D3D12_HEAP_PROPERTIES heap{where, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1};
    D3D12_RESOURCE_DESC what{};
    what.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    what.Width = size;
    what.Height = what.DepthOrArraySize = what.MipLevels = 1;
    what.SampleDesc.Count = 1;
    what.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (where == D3D12_HEAP_TYPE_DEFAULT) what.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const D3D12_RESOURCE_STATES state = where == D3D12_HEAP_TYPE_UPLOAD     ? D3D12_RESOURCE_STATE_GENERIC_READ
                                        : where == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST
                                                                            : D3D12_RESOURCE_STATE_COMMON;
    ComPtr<ID3D12Resource> buffer;
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &what, state, nullptr, IID_PPV_ARGS(&buffer)),
          kNoMemory);
    return buffer;
}

std::vector<std::uint8_t> VideoEnlarger::Impl::as_numbers(const std::vector<float>& from) const {
    std::vector<std::uint8_t> to((from.size() * (is_half ? 2 : 4) + 3) / 4 * 4);
    if (is_half) {
        DirectX::PackedVector::XMConvertFloatToHalfStream(reinterpret_cast<DirectX::PackedVector::HALF*>(to.data()), 2,
                                                          from.data(), 4, from.size());
    } else {
        std::memcpy(to.data(), from.data(), to.size());
    }
    return to;
}

VideoEnlarger::Impl::Impl(const std::filesystem::path& model, std::uint32_t w, std::uint32_t h) : width(w), height(h) {
    if (!is_possible()) throw std::runtime_error("this Windows has no DirectML");
    const std::vector<Layer> layers = read_model(model);
    ComPtr<IDXGIFactory6> cards;
    ComPtr<IDXGIAdapter1> card;
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&cards)), kNoCard);
    check(cards->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&card)), kNoCard);
    check(D3D12CreateDevice(card.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), kNoCard);
    const D3D12_COMMAND_QUEUE_DESC only_numbers{D3D12_COMMAND_LIST_TYPE_COMPUTE, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
    check(device->CreateCommandQueue(&only_numbers, IID_PPV_ARGS(&queue)), kNoCard);
    check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), kNoCard);
    check(find_dml()(device.Get(), DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&dml)), kNoCard);
    check(dml->CreateCommandRecorder(IID_PPV_ARGS(&recorder)), kNoCard);
    // Numbers with 16 bits are enough, and much faster. Some old cards do not have them.
    const DML_FEATURE_QUERY_TENSOR_DATA_TYPE_SUPPORT half{DML_TENSOR_DATA_TYPE_FLOAT16};
    DML_FEATURE_DATA_TENSOR_DATA_TYPE_SUPPORT has{};
    is_half = SUCCEEDED(dml->CheckFeatureSupport(DML_FEATURE_TENSOR_DATA_TYPE_SUPPORT, sizeof half, &half, sizeof has,
                                                 &has)) &&
              has.IsSupported;
    for (std::size_t i = 0; i < number_of.size(); ++i) {
        std::memcpy(&number_of[i], as_numbers({static_cast<float>(i) / 255}).data(), 4);
    }
    original = make_buffer(bytes(kColours), D3D12_HEAP_TYPE_DEFAULT);
    for (auto& buffer : inside) buffer = make_buffer(bytes(kInside), D3D12_HEAP_TYPE_DEFAULT);
    result = make_buffer(result_bytes(), D3D12_HEAP_TYPE_DEFAULT);
    for (Turn& turn : turns) {
        check(device->CreateCommandAllocator(only_numbers.Type, IID_PPV_ARGS(&turn.memory)), kNoMemory);
        check(device->CreateCommandList(0, only_numbers.Type, turn.memory.Get(), nullptr, IID_PPV_ARGS(&turn.commands)),
              kNoMemory);
        turn.from = make_buffer(bytes(kColours), D3D12_HEAP_TYPE_UPLOAD);
        turn.to = make_buffer(result_bytes(), D3D12_HEAP_TYPE_READBACK);
        void* to_bytes = nullptr;
        check(turn.from->Map(0, nullptr, &turn.from_bytes), kNoMemory);
        check(turn.to->Map(0, nullptr, &to_bytes), kNoMemory);
        turn.to_bytes = static_cast<const std::uint8_t*>(to_bytes);
    }
    make_steps(layers);
    make_own_steps(layers);
    for (Turn& turn : turns) record(turn);
}

// Each is a step for DirectML, which uses the best way that the driver of the card knows.
void VideoEnlarger::Impl::make_steps(const std::vector<Layer>& layers) {
    const DML_TENSOR_DATA_TYPE type = is_half ? DML_TENSOR_DATA_TYPE_FLOAT16 : DML_TENSOR_DATA_TYPE_FLOAT32;
    constexpr std::array<UINT, 2> kOnes{1, 1}, kNone{0, 0};
    std::vector<std::uint8_t> numbers;
    std::vector<std::vector<std::array<UINT64, 2>>> places;  // of the numbers of each step: where, and how many bytes
    const auto keep = [&](const std::vector<float>& from) {
        const std::vector<std::uint8_t> some = as_numbers(from);
        const std::size_t at = numbers.size();
        numbers.insert(numbers.end(), some.begin(), some.end());
        numbers.resize((numbers.size() + 255) / 256 * 256);
        places.back().push_back({at, some.size()});
    };
    for (UINT i = 0; i < kLayers; ++i) {
        const Tensor in(type, {1, inputs_of(i), height, width}), out(type, {1, outputs_of(i), height, width});
        const Tensor weights(type, {outputs_of(i), inputs_of(i), 3, 3}, DML_TENSOR_FLAG_OWNED_BY_DML);
        const Tensor bias(type, {1, outputs_of(i), 1, 1}, DML_TENSOR_FLAG_OWNED_BY_DML);
        const DML_CONVOLUTION_OPERATOR_DESC look{in.get(),
                                                 weights.get(),
                                                 bias.get(),
                                                 out.get(),
                                                 DML_CONVOLUTION_MODE_CROSS_CORRELATION,
                                                 DML_CONVOLUTION_DIRECTION_FORWARD,
                                                 2,
                                                 kOnes.data(),
                                                 kOnes.data(),
                                                 kOnes.data(),
                                                 kOnes.data(),
                                                 kNone.data(),
                                                 1,
                                                 nullptr};
        places.emplace_back();
        keep(layers[i].weights);
        keep(layers[i].bias);
        const DML_OPERATOR_DESC description{DML_OPERATOR_CONVOLUTION, &look};
        ComPtr<IDMLOperator> step;
        check(dml->CreateOperator(&description, IID_PPV_ARGS(&step)), kNoCard);
        check(dml->CompileOperator(step.Get(), DML_EXECUTION_FLAG_ALLOW_HALF_PRECISION_COMPUTATION,
                                   IID_PPV_ARGS(&steps.emplace_back().what)),
              kNoCard);
    }

    // Room for all of them.
    std::vector<IDMLCompiledOperator*> all;
    for (const Step& step : steps) all.push_back(step.what.Get());
    ComPtr<IDMLOperatorInitializer> first;
    check(dml->CreateOperatorInitializer(static_cast<UINT>(all.size()), all.data(), IID_PPV_ARGS(&first)), kNoCard);
    DML_BINDING_PROPERTIES needs = first->GetBindingProperties();
    for (const Step& step : steps) {
        const DML_BINDING_PROPERTIES more = step.what->GetBindingProperties();
        needs.RequiredDescriptorCount += more.RequiredDescriptorCount;
        needs.TemporaryResourceSize = std::max(needs.TemporaryResourceSize, more.TemporaryResourceSize);
    }
    if (needs.TemporaryResourceSize) temporary = make_buffer(needs.TemporaryResourceSize, D3D12_HEAP_TYPE_DEFAULT);
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, needs.RequiredDescriptorCount,
                                          D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&descriptors)), kNoMemory);
    UINT used = 0;
    const auto make_table = [&](IDMLDispatchable* what) {
        const DML_BINDING_PROPERTIES size = what->GetBindingProperties();
        const UINT one = device->GetDescriptorHandleIncrementSize(heap.Type);
        DML_BINDING_TABLE_DESC place{what, descriptors->GetCPUDescriptorHandleForHeapStart(),
                                     descriptors->GetGPUDescriptorHandleForHeapStart(), size.RequiredDescriptorCount};
        place.CPUDescriptorHandle.ptr += SIZE_T{used} * one;
        place.GPUDescriptorHandle.ptr += UINT64{used} * one;
        used += size.RequiredDescriptorCount;
        ComPtr<IDMLBindingTable> table;
        check(dml->CreateBindingTable(&place, IID_PPV_ARGS(&table)), kNoCard);
        if (size.TemporaryResourceSize) {
            const DML_BUFFER_BINDING room{temporary.Get(), 0, size.TemporaryResourceSize};
            const DML_BINDING_DESC binding{DML_BINDING_TYPE_BUFFER, &room};
            table->BindTemporaryResource(&binding);
        }
        return table;
    };

    // The numbers go to the card, and it puts them in its own order.
    const ComPtr<ID3D12Resource> sent = make_buffer(numbers.size(), D3D12_HEAP_TYPE_UPLOAD),
                                 there = make_buffer(numbers.size(), D3D12_HEAP_TYPE_DEFAULT);
    void* to = nullptr;
    check(sent->Map(0, nullptr, &to), kNoMemory);
    std::memcpy(to, numbers.data(), numbers.size());
    const ComPtr<IDMLBindingTable> first_table = make_table(first.Get());
    std::vector<DML_BUFFER_ARRAY_BINDING> given;
    std::vector<DML_BUFFER_BINDING> kept;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        steps[i].given.push_back({nullptr, 0, 0});  // the picture, which comes later
        for (const auto& [at, size] : places[i]) steps[i].given.push_back({there.Get(), at, size});
        given.push_back({static_cast<UINT>(steps[i].given.size()), steps[i].given.data()});
        const UINT64 size = steps[i].what->GetBindingProperties().PersistentResourceSize;
        if (size) steps[i].numbers = make_buffer(size, D3D12_HEAP_TYPE_DEFAULT);
        kept.push_back({steps[i].numbers.Get(), 0, size});
    }
    std::vector<DML_BINDING_DESC> all_given, all_kept;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        all_given.push_back({DML_BINDING_TYPE_BUFFER_ARRAY, &given[i]});
        all_kept.push_back(steps[i].numbers ? DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &kept[i]}
                                            : DML_BINDING_DESC{DML_BINDING_TYPE_NONE, nullptr});
    }
    first_table->BindInputs(static_cast<UINT>(all_given.size()), all_given.data());
    first_table->BindOutputs(static_cast<UINT>(all_kept.size()), all_kept.data());
    ID3D12GraphicsCommandList* const commands = turns[0].commands.Get();
    commands->CopyResource(there.Get(), sent.Get());
    D3D12_RESOURCE_BARRIER copied{};
    copied.Transition = {there.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
    commands->ResourceBarrier(1, &copied);
    commands->SetDescriptorHeaps(1, descriptors.GetAddressOf());
    recorder->RecordDispatch(commands, first.Get(), first_table.Get());
    check(commands->Close(), kNoCard);
    run(commands);
    wait_for(signals);
    check(turns[0].memory->Reset(), kNoCard);
    check(commands->Reset(turns[0].memory.Get(), nullptr), kNoCard);

    // And then, from each layer to the next.
    ID3D12Resource* now = original.Get();
    for (UINT i = 0; i < kLayers; ++i) {
        ID3D12Resource* const next = now == inside[0].Get() ? inside[1].Get() : inside[0].Get();
        const DML_BUFFER_BINDING in{now, 0, bytes(inputs_of(i))}, out{next, 0, bytes(outputs_of(i))};
        const DML_BINDING_DESC none{DML_BINDING_TYPE_NONE, nullptr}, to_next{DML_BINDING_TYPE_BUFFER, &out};
        const std::array<DML_BINDING_DESC, 3> inputs{DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &in}, none, none};
        steps[i].where = make_table(steps[i].what.Get());
        steps[i].where->BindInputs(3, inputs.data());
        steps[i].where->BindOutputs(1, &to_next);
        if (steps[i].numbers) {
            const DML_BINDING_DESC binding{DML_BINDING_TYPE_BUFFER, &kept[i]};
            steps[i].where->BindPersistentResource(&binding);
        }
        steps[i].to = now = next;
    }
    large = now == inside[0].Get() ? inside[1].Get() : inside[0].Get();
    check(dml->GetDeviceRemovedReason(), kNoCard);
}

void VideoEnlarger::Impl::make_own_steps(const std::vector<Layer>& layers) {
    std::array<D3D12_ROOT_PARAMETER, 6> inputs{};
    for (UINT i = 0; i < 4; ++i) {
        inputs[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        inputs[i].Descriptor.ShaderRegister = i;
    }
    inputs[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    inputs[4].Constants = {0, 0, 4};
    inputs[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    const D3D12_ROOT_SIGNATURE_DESC all{static_cast<UINT>(inputs.size()), inputs.data(), 0, nullptr,
                                        D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> packed;
    check(D3D12SerializeRootSignature(&all, D3D_ROOT_SIGNATURE_VERSION_1, &packed, nullptr), kNoCard);
    check(device->CreateRootSignature(0, packed->GetBufferPointer(), packed->GetBufferSize(), IID_PPV_ARGS(&own_inputs)),
          kNoCard);
    D3D12_COMPUTE_PIPELINE_STATE_DESC how{};
    how.pRootSignature = own_inputs.Get();
    how.CS = {k_enlarge_video_bend_negative, sizeof k_enlarge_video_bend_negative};
    check(device->CreateComputePipelineState(&how, IID_PPV_ARGS(&bend_negative)), kNoCard);
    how.CS = {k_enlarge_video_add_detail, sizeof k_enlarge_video_add_detail};
    check(device->CreateComputePipelineState(&how, IID_PPV_ARGS(&add_detail)), kNoCard);
    how.CS = {k_enlarge_video_finish, sizeof k_enlarge_video_finish};
    check(device->CreateComputePipelineState(&how, IID_PPV_ARGS(&finish)), kNoCard);

    std::vector<float> all_slopes;
    for (const Layer& layer : layers) all_slopes.insert(all_slopes.end(), layer.slopes.begin(), layer.slopes.end());
    slopes = make_buffer(all_slopes.size() * 4, D3D12_HEAP_TYPE_UPLOAD);
    void* to = nullptr;
    check(slopes->Map(0, nullptr, &to), kNoMemory);
    std::memcpy(to, all_slopes.data(), all_slopes.size() * 4);
}

// Always the same for each picture, so only once.
void VideoEnlarger::Impl::record(Turn& turn) {
    ID3D12GraphicsCommandList* const commands = turn.commands.Get();
    const auto change = [&](ID3D12Resource* what, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition = {what, 0, before, after};
        commands->ResourceBarrier(1, &barrier);
    };
    // Each step waits for the one before.
    const auto wait = [&] {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        commands->ResourceBarrier(1, &barrier);
    };
    wait();
    commands->CopyResource(original.Get(), turn.from.Get());
    change(original.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    // DirectML changes all this each time.
    const auto use_own_steps = [&](UINT layer) {
        commands->SetComputeRootSignature(own_inputs.Get());
        commands->SetComputeRootUnorderedAccessView(0, original->GetGPUVirtualAddress());
        commands->SetComputeRootUnorderedAccessView(1, steps[layer].to->GetGPUVirtualAddress());
        commands->SetComputeRootUnorderedAccessView(2, large->GetGPUVirtualAddress());
        commands->SetComputeRootUnorderedAccessView(3, result->GetGPUVirtualAddress());
        const std::array<UINT, 4> constants{width, height, is_half, layer};
        commands->SetComputeRoot32BitConstants(4, 4, constants.data(), 0);
        commands->SetComputeRootShaderResourceView(5, slopes->GetGPUVirtualAddress());
    };
    for (UINT i = 0; i < kLayers; ++i) {
        commands->SetDescriptorHeaps(1, descriptors.GetAddressOf());
        recorder->RecordDispatch(commands, steps[i].what.Get(), steps[i].where.Get());
        wait();
        use_own_steps(i);
        if (i + 1 == kLayers) break;
        commands->SetPipelineState(bend_negative.Get());
        constexpr UINT64 kInGroup = 64 * 16, kInRow = 32768;  // as in the shader
        const auto groups = static_cast<UINT>((bytes(kInside) + kInGroup - 1) / kInGroup);
        commands->Dispatch(std::min<UINT>(groups, kInRow), (groups + kInRow - 1) / kInRow, 1);
        wait();
    }
    commands->SetPipelineState(add_detail.Get());
    commands->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    wait();
    commands->SetPipelineState(finish.Get());
    commands->Dispatch((width * kLargerVideo / 4 + 7) / 8, (height * kLargerVideo / 2 + 7) / 8, 1);
    change(result.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    commands->CopyResource(turn.to.Get(), result.Get());
    check(commands->Close(), kNoCard);
}

VideoEnlarger::VideoEnlarger(const std::filesystem::path& model, std::uint32_t width, std::uint32_t height) {
    if (width % 4 || height % 4) throw std::runtime_error("a picture of a video has another size");
    impl_ = std::make_unique<Impl>(model, width, height);
}

VideoEnlarger::~VideoEnlarger() = default;

void VideoEnlarger::start(const Image& picture) {
    Impl& all = *impl_;
    const std::size_t pixels = std::size_t{all.width} * all.height;
    if (picture.width != all.width || picture.height != all.height || picture.rgba.size() != pixels * 4) {
        throw std::runtime_error("a picture of a video has another size");
    }
    if (all.started - all.finished == kAtOnce) throw std::runtime_error("too many pictures at once");
    Impl::Turn& turn = all.turns[all.started % kAtOnce];
    for (std::size_t c = 0; c < kColours; ++c) {
        for (std::size_t i = 0; i < pixels; ++i) {
            const std::uint32_t number = all.number_of[picture.rgba[i * 4 + c]];
            if (all.is_half) static_cast<std::uint16_t*>(turn.from_bytes)[c * pixels + i] = static_cast<std::uint16_t>(number);
            else static_cast<std::uint32_t*>(turn.from_bytes)[c * pixels + i] = number;
        }
    }
    all.run(turn.commands.Get());
    turn.number = all.signals;
    ++all.started;
}

VideoPicture VideoEnlarger::finish() {
    Impl& all = *impl_;
    if (all.started == all.finished) throw std::runtime_error("there is no picture to wait for");
    const Impl::Turn& turn = all.turns[all.finished % kAtOnce];
    all.wait_for(turn.number);
    ++all.finished;
    const std::uint32_t w = all.width * kLargerVideo, h = all.height * kLargerVideo;
    const std::size_t size = std::size_t{w} * h;
    VideoPicture picture{w, h, {turn.to_bytes, turn.to_bytes + size}, std::vector<std::uint8_t>(size / 4),
                         std::vector<std::uint8_t>(size / 4)};
    for (std::size_t i = 0; i < size / 4; ++i) {
        picture.u[i] = turn.to_bytes[size + i * 2];
        picture.v[i] = turn.to_bytes[size + i * 2 + 1];
    }
    return picture;
}

}  // namespace purple
