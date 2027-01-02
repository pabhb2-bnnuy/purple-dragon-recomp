#include "model/texture_enlarger.h"

#include <array>
#include <stdexcept>
#include <vector>

#include "model/model_runner.h"
#include "shaders/enlarge_texture_add.h"
#include "shaders/enlarge_texture_finish.h"
#include "shaders/enlarge_texture_twice.h"

namespace purple {
namespace {

// The model has 64 numbers for each pixel, and 23 blocks of 3 groups of 5 layers that change them. In each group, a
// layer knows what those before it have found: each of the first four adds 32 numbers, and the last one makes 64 again.
constexpr UINT kInside = 64, kMore = 32, kBlocks = 23, kGroups = 3, kInGroup = 5, kColours = 3;
constexpr UINT kAllInGroup = kInside + (kInGroup - 1) * kMore;
constexpr float kPart = 0.2f;  // how much of what a group or a block finds is added

}  // namespace

struct TextureEnlarger::Impl {
    explicit Impl(const std::filesystem::path& model);

    ModelRunner runner;
    GpuBuffer original, first, before_block, group, found, twice, twice_more, large, large_more;
    std::array<ModelRunner::Work, kAtOnce> works;
    std::size_t started = 0, finished = 0;
};

TextureEnlarger::Impl::Impl(const std::filesystem::path& model) {
    constexpr UINT64 kPixels = UINT64{kWidth} * kHeight, kLargePixels = kPixels * kTimes * kTimes;
    const auto make = [&](UINT64 numbers) { return runner.make_buffer(runner.bytes(numbers)); };
    original = make(kPixels * kColours);
    first = make(kPixels * kInside);
    before_block = make(kPixels * kInside);
    group = make(kPixels * kAllInGroup);
    found = make(kPixels * kInside);
    twice = make(kPixels * 4 * kInside);
    twice_more = make(kPixels * 4 * kInside);
    large = make(kLargePixels * kInside);
    large_more = make(kLargePixels * kInside);

    ModelFile file(model);
    std::vector<std::unique_ptr<LayerNumbers>> all;
    const auto add = [&](UINT times, UINT inputs, UINT outputs, const GpuBuffer& from, const GpuBuffer& to,
                         UINT first_output, bool keeps_negative) {
        all.push_back(std::make_unique<LayerNumbers>(file.read_layer(inputs, outputs)));
        runner.add_layer({all.back().get(), kWidth * times, kHeight * times, inputs, outputs, from, to, first_output,
                          keeps_negative});
    };
    add(1, kColours, kInside, original, first, 0, true);
    for (UINT i = 0; i < kBlocks * kGroups; ++i) {
        for (UINT k = 0; k + 1 < kInGroup; ++k) {
            add(1, kInside + k * kMore, kMore, group, group, kInside + k * kMore, false);
        }
        add(1, kAllInGroup, kInside, group, found, 0, true);
    }
    add(1, kInside, kInside, group, found, 0, true);
    add(2, kInside, kInside, twice, twice_more, 0, false);
    add(4, kInside, kInside, large, large_more, 0, false);
    add(4, kInside, kInside, large_more, large, 0, false);
    add(4, kInside, kColours, large, large_more, 0, true);
    file.end();
    runner.finish_layers();

    const auto add_up = runner.make_shader(k_enlarge_texture_add);
    const auto make_twice = runner.make_shader(k_enlarge_texture_twice);
    const auto finish = runner.make_shader(k_enlarge_texture_finish);
    // to += from * part, and if it is given, also_to = to.
    const auto sum = [&](ModelRunner::Work& work, const GpuBuffer& to, const GpuBuffer& from, float part,
                         ID3D12Resource* also_to) {
        work.run_shader_on_all({add_up, {to.Get(), from.Get(), also_to}, kWidth, kHeight, also_to ? 1u : 0u, part},
                               kPixels * kInside);
    };
    for (ModelRunner::Work& work : works) {
        std::size_t layer = 0;
        work = runner.make_work(runner.bytes(kPixels * kColours), kLargePixels * 4);
        work.send(original);
        work.run_layer(layer++);
        // All start with what the first layer has found.
        work.copy(first, before_block, runner.bytes(kPixels * kInside));
        work.copy(first, group, runner.bytes(kPixels * kInside));
        for (UINT block = 0; block < kBlocks; ++block) {
            for (UINT i = 0; i < kGroups; ++i) {
                for (UINT k = 0; k < kInGroup; ++k) work.run_layer(layer++);
                sum(work, group, found, kPart, nullptr);
            }
            sum(work, before_block, group, kPart, group.Get());
            work.next_part();
        }
        work.run_layer(layer++);
        sum(work, first, found, 1, nullptr);
        work.run_shader({make_twice, {first.Get(), twice.Get()}, kWidth, kHeight}, kWidth / 16, kHeight * kInside / 8);
        work.run_layer(layer++);
        work.run_shader({make_twice, {twice_more.Get(), large.Get()}, kWidth * 2, kHeight * 2}, kWidth * 2 / 16,
                        kHeight * 2 * kInside / 8);
        work.next_part();
        for (int i = 0; i < 3; ++i) {
            work.run_layer(layer++);
            if (i < 2) work.next_part();
        }
        work.run_shader({finish, {large_more.Get(), large.Get()}, kWidth * kTimes, kHeight * kTimes},
                        kWidth * kTimes / 8, kHeight * kTimes / 8);
        work.receive(large);
        work.finish();
    }
}

TextureEnlarger::TextureEnlarger(const std::filesystem::path& model) : impl_(std::make_unique<Impl>(model)) {}
TextureEnlarger::~TextureEnlarger() = default;

void TextureEnlarger::start(const Image& sheet) {
    Impl& all = *impl_;
    if (sheet.width != kWidth || sheet.height != kHeight) throw std::runtime_error("a sheet of textures has another size");
    if (all.started - all.finished == kAtOnce) throw std::runtime_error("too many sheets at once");
    ModelRunner::Work& work = all.works[all.started % kAtOnce];
    all.runner.give_colours(sheet, work);
    all.runner.start(work);
    ++all.started;
}

Image TextureEnlarger::finish() {
    Impl& all = *impl_;
    if (all.started == all.finished) throw std::runtime_error("there is no sheet to wait for");
    const ModelRunner::Work& work = all.works[all.finished % kAtOnce];
    all.runner.wait(work);
    ++all.finished;
    constexpr std::size_t kBytes = std::size_t{kWidth} * kHeight * kTimes * kTimes * 4;
    return {kWidth * kTimes, kHeight * kTimes, {work.to_bytes, work.to_bytes + kBytes}};
}

}  // namespace purple
