#include "model/model_runner.h"

#include <DirectXPackedVector.h>
#include <dxgi1_6.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>

namespace purple {
namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT result, const char* what) {
    if (SUCCEEDED(result)) return;
    char code[16];
    std::snprintf(code, sizeof code, " (%08lx)", static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(what) + code);
}
constexpr const char* kNoCard = "this graphics card cannot make pictures larger";
constexpr const char* kNoMemory = "not enough memory on the graphics card";

constexpr UINT64 kInGroup = 64 * 16, kInRow = 32768;  // as in numbers.hlsli

UINT64 align(UINT64 size, UINT64 to) { return (size + to - 1) / to * to; }

// Many numbers in four dimensions: how many pictures, how many numbers for each pixel, and height and width.
class Tensor {
public:
    Tensor(DML_TENSOR_DATA_TYPE type, std::array<UINT, 4> sizes, DML_TENSOR_FLAGS flags = DML_TENSOR_FLAG_NONE)
        : sizes_(sizes), buffer_{type, flags, 4, sizes_.data(), nullptr, 0, 0} {
        const UINT64 count = UINT64{sizes[0]} * sizes[1] * sizes[2] * sizes[3];
        buffer_.TotalTensorSizeInBytes = align(count * (type == DML_TENSOR_DATA_TYPE_FLOAT16 ? 2 : 4), 4);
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

ModelFile::ModelFile(const std::filesystem::path& path) : file_(path, std::ios::binary) {}

void ModelFile::read(void* to, std::size_t size) {
    if (!file_.read(static_cast<char*>(to), static_cast<std::streamsize>(size))) {
        throw std::runtime_error("the file of a model cannot be read");
    }
}

// The weights have 16 bits, after a mark, and the rest 32.
LayerNumbers ModelFile::read_layer(UINT inputs, UINT outputs) {
    std::uint32_t mark = 0;
    read(&mark, sizeof mark);
    if (mark != 0x01306B47) throw std::runtime_error("the file of a model is not the one expected");
    std::vector<DirectX::PackedVector::HALF> halves(std::size_t{inputs} * outputs * 9);
    read(halves.data(), halves.size() * 2);
    LayerNumbers layer;
    layer.weights.resize(halves.size());
    DirectX::PackedVector::XMConvertHalfToFloatStream(layer.weights.data(), 4, halves.data(), 2, halves.size());
    layer.bias = read_floats(outputs);
    return layer;
}

std::vector<float> ModelFile::read_floats(std::size_t count) {
    std::vector<float> floats(count);
    read(floats.data(), count * 4);
    return floats;
}

void ModelFile::end() {
    if (file_.peek() != std::ifstream::traits_type::eof()) {
        throw std::runtime_error("the file of a model is not the one expected");
    }
}

struct ModelRunner::Step {
    ComPtr<IDMLCompiledOperator> what;
    ComPtr<IDMLBindingTable> where;
    DML_BUFFER_BINDING from{}, to{}, weights{}, bias{}, kept{};
};

bool ModelRunner::is_possible() { return find_dml() != nullptr; }

ModelRunner::ModelRunner() {
    if (!is_possible()) throw std::runtime_error("this Windows has no DirectML");
    ComPtr<IDXGIFactory6> cards;
    ComPtr<IDXGIAdapter1> card;
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&cards)), kNoCard);
    check(cards->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&card)), kNoCard);
    check(D3D12CreateDevice(card.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)), kNoCard);
    const D3D12_COMMAND_QUEUE_DESC only_numbers{D3D12_COMMAND_LIST_TYPE_COMPUTE, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
    check(device_->CreateCommandQueue(&only_numbers, IID_PPV_ARGS(&queue_)), kNoCard);
    check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), kNoCard);
    check(find_dml()(device_.Get(), DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&dml_)), kNoCard);
    check(dml_->CreateCommandRecorder(IID_PPV_ARGS(&recorder_)), kNoCard);
    const DML_FEATURE_QUERY_TENSOR_DATA_TYPE_SUPPORT half{DML_TENSOR_DATA_TYPE_FLOAT16};
    DML_FEATURE_DATA_TENSOR_DATA_TYPE_SUPPORT has{};
    is_half_ = SUCCEEDED(dml_->CheckFeatureSupport(DML_FEATURE_TENSOR_DATA_TYPE_SUPPORT, sizeof half, &half, sizeof has,
                                                   &has)) &&
               has.IsSupported;
    for (std::size_t i = 0; i < number_of_.size(); ++i) {
        const float number = static_cast<float>(i) / 255;
        std::memcpy(&number_of_[i], as_numbers({&number, 1}).data(), 4);
    }

    std::array<D3D12_ROOT_PARAMETER, 5> inputs{};
    for (UINT i = 0; i < 3; ++i) {
        inputs[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        inputs[i].Descriptor.ShaderRegister = i;
    }
    inputs[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    inputs[3].Constants = {0, 0, 8};
    inputs[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    const D3D12_ROOT_SIGNATURE_DESC all{static_cast<UINT>(inputs.size()), inputs.data(), 0, nullptr,
                                        D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> packed;
    check(D3D12SerializeRootSignature(&all, D3D_ROOT_SIGNATURE_VERSION_1, &packed, nullptr), kNoCard);
    check(device_->CreateRootSignature(0, packed->GetBufferPointer(), packed->GetBufferSize(),
                                       IID_PPV_ARGS(&shader_inputs_)),
          kNoCard);
}

ModelRunner::~ModelRunner() {
    // What is being made has to end before the rest goes.
    if (fence_ && SUCCEEDED(queue_->Signal(fence_.Get(), ++signals_))) fence_->SetEventOnCompletion(signals_, nullptr);
}

GpuBuffer ModelRunner::make_buffer(UINT64 size, D3D12_HEAP_TYPE where) const {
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
    GpuBuffer buffer;
    check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &what, state, nullptr, IID_PPV_ARGS(&buffer)),
          kNoMemory);
    return buffer;
}

std::vector<std::uint8_t> ModelRunner::as_numbers(std::span<const float> from) const {
    std::vector<std::uint8_t> to(align(bytes(from.size()), 4));
    if (is_half_) {
        DirectX::PackedVector::XMConvertFloatToHalfStream(reinterpret_cast<DirectX::PackedVector::HALF*>(to.data()), 2,
                                                          from.data(), 4, from.size());
    } else {
        std::memcpy(to.data(), from.data(), to.size());
    }
    return to;
}

// DirectML uses the best way that the driver of the card knows.
void ModelRunner::add_layer(const Layer& layer) {
    const DML_TENSOR_DATA_TYPE type = is_half_ ? DML_TENSOR_DATA_TYPE_FLOAT16 : DML_TENSOR_DATA_TYPE_FLOAT32;
    constexpr std::array<UINT, 2> kOnes{1, 1}, kNone{0, 0};
    const Tensor in(type, {1, layer.inputs, layer.height, layer.width});
    const Tensor out(type, {1, layer.outputs, layer.height, layer.width});
    const Tensor weights(type, {layer.outputs, layer.inputs, 3, 3}, DML_TENSOR_FLAG_OWNED_BY_DML);
    const Tensor bias(type, {1, layer.outputs, 1, 1}, DML_TENSOR_FLAG_OWNED_BY_DML);
    const DML_ACTIVATION_LEAKY_RELU_OPERATOR_DESC smaller{nullptr, nullptr, 0.2f};
    const DML_OPERATOR_DESC after{DML_OPERATOR_ACTIVATION_LEAKY_RELU, &smaller};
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
                                             layer.keeps_negative ? nullptr : &after};
    const DML_OPERATOR_DESC description{DML_OPERATOR_CONVOLUTION, &look};
    ComPtr<IDMLOperator> made;
    check(dml_->CreateOperator(&description, IID_PPV_ARGS(&made)), kNoCard);
    Step& step = steps_.emplace_back();
    check(dml_->CompileOperator(made.Get(), DML_EXECUTION_FLAG_ALLOW_HALF_PRECISION_COMPUTATION, IID_PPV_ARGS(&step.what)),
          kNoCard);
    const auto keep = [&](const std::vector<float>& from) {
        const std::vector<std::uint8_t> some = as_numbers(from);
        const std::size_t at = numbers_.size();
        numbers_.insert(numbers_.end(), some.begin(), some.end());
        numbers_.resize(align(numbers_.size(), 256));
        return DML_BUFFER_BINDING{nullptr, at, some.size()};
    };
    step.weights = keep(layer.numbers->weights);
    step.bias = keep(layer.numbers->bias);
    const UINT64 plane = bytes(UINT64{layer.width} * layer.height);
    step.from = {layer.from.Get(), 0, plane * layer.inputs};
    step.to = {layer.to.Get(), plane * layer.first_output, plane * layer.outputs};
}

void ModelRunner::finish_layers() {
    // Room for all of them.
    std::vector<IDMLCompiledOperator*> all;
    UINT64 kept = 0;
    for (Step& step : steps_) {
        all.push_back(step.what.Get());
        const UINT64 size = step.what->GetBindingProperties().PersistentResourceSize;
        step.kept = {nullptr, kept, size};
        kept = align(kept + size, 65536);
    }
    ComPtr<IDMLOperatorInitializer> first;
    check(dml_->CreateOperatorInitializer(static_cast<UINT>(all.size()), all.data(), IID_PPV_ARGS(&first)), kNoCard);
    DML_BINDING_PROPERTIES needs = first->GetBindingProperties();
    for (const Step& step : steps_) {
        const DML_BINDING_PROPERTIES more = step.what->GetBindingProperties();
        needs.RequiredDescriptorCount += more.RequiredDescriptorCount;
        needs.TemporaryResourceSize = std::max(needs.TemporaryResourceSize, more.TemporaryResourceSize);
    }
    if (needs.TemporaryResourceSize) temporary_ = make_buffer(needs.TemporaryResourceSize);
    if (kept) kept_ = make_buffer(kept);
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, needs.RequiredDescriptorCount,
                                          D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    check(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&descriptors_)), kNoMemory);
    UINT used = 0;
    const auto make_table = [&](IDMLDispatchable* what) {
        const DML_BINDING_PROPERTIES size = what->GetBindingProperties();
        const UINT one = device_->GetDescriptorHandleIncrementSize(heap.Type);
        DML_BINDING_TABLE_DESC place{what, descriptors_->GetCPUDescriptorHandleForHeapStart(),
                                     descriptors_->GetGPUDescriptorHandleForHeapStart(), size.RequiredDescriptorCount};
        place.CPUDescriptorHandle.ptr += SIZE_T{used} * one;
        place.GPUDescriptorHandle.ptr += UINT64{used} * one;
        used += size.RequiredDescriptorCount;
        ComPtr<IDMLBindingTable> table;
        check(dml_->CreateBindingTable(&place, IID_PPV_ARGS(&table)), kNoCard);
        if (size.TemporaryResourceSize) {
            const DML_BUFFER_BINDING room{temporary_.Get(), 0, size.TemporaryResourceSize};
            const DML_BINDING_DESC binding{DML_BINDING_TYPE_BUFFER, &room};
            table->BindTemporaryResource(&binding);
        }
        return table;
    };

    // The numbers go to the card, and it puts them in its own order.
    const GpuBuffer there = make_buffer(numbers_.size());
    const ComPtr<IDMLBindingTable> first_table = make_table(first.Get());
    std::vector<std::array<DML_BUFFER_BINDING, 3>> given;
    std::vector<DML_BUFFER_ARRAY_BINDING> lists;
    std::vector<DML_BINDING_DESC> all_given, all_kept;
    given.reserve(steps_.size());
    lists.reserve(steps_.size());
    for (Step& step : steps_) {
        step.weights.Buffer = step.bias.Buffer = there.Get();
        given.push_back({DML_BUFFER_BINDING{nullptr, 0, 0}, step.weights, step.bias});  // the picture comes later
        lists.push_back({3, given.back().data()});
        all_given.push_back({DML_BINDING_TYPE_BUFFER_ARRAY, &lists.back()});
        if (step.kept.SizeInBytes) step.kept.Buffer = kept_.Get();
        all_kept.push_back(step.kept.Buffer ? DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &step.kept}
                                            : DML_BINDING_DESC{DML_BINDING_TYPE_NONE, nullptr});
    }
    first_table->BindInputs(static_cast<UINT>(all_given.size()), all_given.data());
    first_table->BindOutputs(static_cast<UINT>(all_kept.size()), all_kept.data());
    Work work = make_work(numbers_.size(), 4);
    std::memcpy(work.from_bytes, numbers_.data(), numbers_.size());
    work.send(there);
    work.commands_->SetDescriptorHeaps(1, descriptors_.GetAddressOf());
    recorder_->RecordDispatch(work.commands_.Get(), first.Get(), first_table.Get());
    work.finish();
    start(work);
    wait(work);
    numbers_ = {};

    for (Step& step : steps_) {
        const DML_BINDING_DESC none{DML_BINDING_TYPE_NONE, nullptr}, to{DML_BINDING_TYPE_BUFFER, &step.to};
        const std::array<DML_BINDING_DESC, 3> inputs{DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &step.from}, none, none};
        step.where = make_table(step.what.Get());
        step.where->BindInputs(3, inputs.data());
        step.where->BindOutputs(1, &to);
        if (!step.kept.Buffer) continue;
        const DML_BINDING_DESC binding{DML_BINDING_TYPE_BUFFER, &step.kept};
        step.where->BindPersistentResource(&binding);
    }
    check(dml_->GetDeviceRemovedReason(), kNoCard);
}

ComPtr<ID3D12PipelineState> ModelRunner::make_shader(std::span<const BYTE> code) const {
    D3D12_COMPUTE_PIPELINE_STATE_DESC how{};
    how.pRootSignature = shader_inputs_.Get();
    how.CS = {code.data(), code.size()};
    ComPtr<ID3D12PipelineState> shader;
    check(device_->CreateComputePipelineState(&how, IID_PPV_ARGS(&shader)), kNoCard);
    return shader;
}

ModelRunner::Work ModelRunner::make_work(UINT64 bytes_in, UINT64 bytes_out) {
    Work work;
    work.runner_ = this;
    check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, IID_PPV_ARGS(&work.memory_)), kNoMemory);
    work.from_ = make_buffer(bytes_in, D3D12_HEAP_TYPE_UPLOAD);
    work.to_ = make_buffer(bytes_out, D3D12_HEAP_TYPE_READBACK);
    void* to = nullptr;
    check(work.from_->Map(0, nullptr, &work.from_bytes), kNoMemory);
    check(work.to_->Map(0, nullptr, &to), kNoMemory);
    work.to_bytes = static_cast<const std::uint8_t*>(to);
    work.start_part();
    return work;
}

void ModelRunner::give_colours(const Image& picture, Work& work) const {
    const std::size_t pixels = std::size_t{picture.width} * picture.height;
    const auto give = [&]<typename Number>(Number* to) {
        for (std::size_t c = 0; c < 3; ++c) {
            for (std::size_t i = 0; i < pixels; ++i) *to++ = static_cast<Number>(number_of_[picture.rgba[i * 4 + c]]);
        }
    };
    if (is_half_) give(static_cast<std::uint16_t*>(work.from_bytes));
    else give(static_cast<std::uint32_t*>(work.from_bytes));
}

void ModelRunner::start(Work& work) {
    for (const auto& part : work.parts_) {
        ID3D12CommandList* const list = part.Get();
        queue_->ExecuteCommandLists(1, &list);
    }
    check(queue_->Signal(fence_.Get(), ++signals_), kNoCard);
    work.number_ = signals_;
}

void ModelRunner::wait(const Work& work) const {
    check(fence_->SetEventOnCompletion(work.number_, nullptr), kNoCard);
    check(device_->GetDeviceRemovedReason(), "the graphics card stopped while it made a picture larger");
}

void ModelRunner::Work::change(const GpuBuffer& what, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition = {what.Get(), 0, before, after};
    commands_->ResourceBarrier(1, &barrier);
}

void ModelRunner::Work::wait_for_last() {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    commands_->ResourceBarrier(1, &barrier);
}

void ModelRunner::Work::send(const GpuBuffer& to) {
    commands_->CopyBufferRegion(to.Get(), 0, from_.Get(), 0, from_->GetDesc().Width);
    change(to, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void ModelRunner::Work::run_layer(std::size_t i) {
    const Step& step = runner_->steps_.at(i);
    commands_->SetDescriptorHeaps(1, runner_->descriptors_.GetAddressOf());
    runner_->recorder_->RecordDispatch(commands_.Get(), step.what.Get(), step.where.Get());
    wait_for_last();
}

void ModelRunner::Work::run_shader(const Shader& shader, UINT groups_across, UINT groups_down) {
    commands_->SetComputeRootSignature(runner_->shader_inputs_.Get());  // DirectML changes it each time
    commands_->SetPipelineState(shader.code.Get());
    for (UINT i = 0; i < 3; ++i) {
        ID3D12Resource* const buffer = shader.buffers[i] ? shader.buffers[i] : shader.buffers[0];
        commands_->SetComputeRootUnorderedAccessView(i, buffer->GetGPUVirtualAddress());
    }
    std::array<UINT, 8> constants{shader.width, shader.height, runner_->is_half_, shader.number};
    std::memcpy(&constants[4], &shader.factor, 4);
    commands_->SetComputeRoot32BitConstants(3, 8, constants.data(), 0);
    commands_->SetComputeRootShaderResourceView(4, (shader.more ? shader.more : shader.buffers[0])->GetGPUVirtualAddress());
    commands_->Dispatch(groups_across, groups_down, 1);
    wait_for_last();
}

void ModelRunner::Work::run_shader_on_all(const Shader& shader, UINT64 numbers) {
    const UINT64 groups = align(runner_->bytes(numbers), kInGroup) / kInGroup;
    run_shader(shader, static_cast<UINT>(std::min(groups, kInRow)), static_cast<UINT>(align(groups, kInRow) / kInRow));
}

void ModelRunner::Work::receive(const GpuBuffer& from) {
    change(from, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    commands_->CopyBufferRegion(to_.Get(), 0, from.Get(), 0, to_->GetDesc().Width);
}

void ModelRunner::Work::copy(const GpuBuffer& from, const GpuBuffer& to, UINT64 size) {
    change(from, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    commands_->CopyBufferRegion(to.Get(), 0, from.Get(), 0, size);
    change(from, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    change(to, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void ModelRunner::Work::start_part() {
    check(runner_->device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, memory_.Get(), nullptr,
                                              IID_PPV_ARGS(commands_.ReleaseAndGetAddressOf())),
          kNoMemory);
    wait_for_last();
}

void ModelRunner::Work::next_part() {
    finish();
    start_part();
}

void ModelRunner::Work::finish() {
    check(commands_->Close(), kNoCard);
    parts_.push_back(commands_);
}

}  // namespace purple
