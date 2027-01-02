#include "model/video_enlarger.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "model/model_runner.h"
#include "shaders/enlarge_video_bend_negative.h"
#include "shaders/enlarge_video_finish.h"

namespace purple {
namespace {

// The model: 18 layers, and between them, a slope for what is below zero.
constexpr UINT kLayers = 18, kInside = 64, kColours = 3;
constexpr UINT kOut = kColours * VideoEnlarger::kTimes * VideoEnlarger::kTimes;
constexpr UINT inputs_of(UINT layer) { return layer == 0 ? kColours : kInside; }
constexpr UINT outputs_of(UINT layer) { return layer + 1 == kLayers ? kOut : kInside; }

}  // namespace

struct VideoEnlarger::Impl {
    Impl(const std::filesystem::path& model, UINT w, UINT h);

    UINT width, height;
    ModelRunner runner;
    GpuBuffer original, slopes;
    std::array<GpuBuffer, 2> inside;  // each layer reads from one, and writes in the other
    GpuBuffer result;
    std::array<ModelRunner::Work, kAtOnce> works;
    std::size_t started = 0, finished = 0;
};

VideoEnlarger::Impl::Impl(const std::filesystem::path& model, UINT w, UINT h) : width(w), height(h) {
    if (width == 0 || height == 0 || width % 2) throw std::runtime_error("the pictures of a video have a strange size");
    const UINT64 pixels = UINT64{width} * height;
    original = runner.make_buffer(runner.bytes(pixels * kColours));
    for (GpuBuffer& one : inside) one = runner.make_buffer(runner.bytes(pixels * kInside));
    const UINT64 result_bytes = pixels * kTimes * kTimes * 3 / 2;
    result = runner.make_buffer(result_bytes);

    ModelFile file(model);
    std::vector<LayerNumbers> layers(kLayers);
    std::vector<float> all_slopes;
    for (UINT i = 0; i < kLayers; ++i) {
        layers[i] = file.read_layer(inputs_of(i), outputs_of(i));
        if (i + 1 < kLayers) {
            const std::vector<float> some = file.read_floats(kInside);
            all_slopes.insert(all_slopes.end(), some.begin(), some.end());
        }
        runner.add_layer({&layers[i], width, height, inputs_of(i), outputs_of(i), i == 0 ? original : inside[(i + 1) % 2],
                          inside[i % 2]});
    }
    file.end();
    runner.finish_layers();
    slopes = runner.make_buffer(all_slopes.size() * 4, D3D12_HEAP_TYPE_UPLOAD);
    void* to = nullptr;
    if (FAILED(slopes->Map(0, nullptr, &to))) throw std::runtime_error("not enough memory on the graphics card");
    std::memcpy(to, all_slopes.data(), all_slopes.size() * 4);
    slopes->Unmap(0, nullptr);

    const auto bend_negative = runner.make_shader(k_enlarge_video_bend_negative);
    const auto finish = runner.make_shader(k_enlarge_video_finish);
    for (ModelRunner::Work& work : works) {
        work = runner.make_work(runner.bytes(pixels * kColours), result_bytes);
        work.send(original);
        for (UINT i = 0; i < kLayers; ++i) {
            work.run_layer(i);
            if (i + 1 == kLayers) break;
            work.run_shader_on_all({bend_negative, {original.Get(), inside[i % 2].Get()}, width, height, i, 0, slopes.Get()},
                                   pixels * kInside);
        }
        work.run_shader({finish, {original.Get(), inside[(kLayers - 1) % 2].Get(), result.Get()}, width, height},
                        (width + 7) / 8, (height + 7) / 8);
        work.receive(result);
        work.finish();
    }
}

VideoEnlarger::VideoEnlarger(const std::filesystem::path& model, std::uint32_t width, std::uint32_t height)
    : impl_(std::make_unique<Impl>(model, width, height)) {}
VideoEnlarger::~VideoEnlarger() = default;

void VideoEnlarger::start(const Image& picture) {
    Impl& all = *impl_;
    if (picture.width != all.width || picture.height != all.height) {
        throw std::runtime_error("a picture of a video has another size");
    }
    if (all.started - all.finished == kAtOnce) throw std::runtime_error("too many pictures at once");
    ModelRunner::Work& work = all.works[all.started % kAtOnce];
    all.runner.give_colours(picture, work);
    all.runner.start(work);
    ++all.started;
}

VideoPicture VideoEnlarger::finish() {
    Impl& all = *impl_;
    if (all.started == all.finished) throw std::runtime_error("there is no picture to wait for");
    const ModelRunner::Work& work = all.works[all.finished % kAtOnce];
    all.runner.wait(work);
    ++all.finished;
    const std::uint32_t w = all.width * kTimes, h = all.height * kTimes;
    const std::size_t size = std::size_t{w} * h;
    VideoPicture picture{w, h, {work.to_bytes, work.to_bytes + size}, std::vector<std::uint8_t>(size / 4),
                         std::vector<std::uint8_t>(size / 4)};
    for (std::size_t i = 0; i < size / 4; ++i) {
        picture.u[i] = work.to_bytes[size + i * 2];
        picture.v[i] = work.to_bytes[size + i * 2 + 1];
    }
    return picture;
}

}  // namespace purple
