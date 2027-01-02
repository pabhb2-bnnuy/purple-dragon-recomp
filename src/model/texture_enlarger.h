#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>

#include "formats/texture.h"

namespace purple {

// Makes textures larger, with a large model (HDcube) that has learnt from the textures of other games. Preparing it
// for each size would take too long, so there is only one, for a sheet with several textures. See sheets.h.
// All throw std::runtime_error if something goes wrong.
class TextureEnlarger {
public:
    static constexpr std::uint32_t kTimes = 4;  // wider and taller
    static constexpr std::uint32_t kWidth = 576, kHeight = 320;

    // `model` is the file with its numbers (.bin).
    explicit TextureEnlarger(const std::filesystem::path& model);
    ~TextureEnlarger();
    TextureEnlarger(const TextureEnlarger&) = delete;
    TextureEnlarger& operator=(const TextureEnlarger&) = delete;

    // How many can be started before the first is finished.
    static constexpr std::size_t kAtOnce = 2;
    void start(const Image& sheet);
    // Waits for the first one that is not finished. It is opaque.
    [[nodiscard]] Image finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace purple
