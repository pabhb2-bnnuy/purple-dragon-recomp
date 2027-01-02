#pragma once

#include <filesystem>

#include "formats/texture.h"

struct SDL_Process;

namespace purple {

// Another program (upscaler/, next to ours), which makes textures larger on the graphics card, with a model that
// has learnt from the textures of other games. It takes all the PNG files of a folder, and leaves the large ones in
// another, with the same names. It is gone when this is.
class Upscaler {
public:
    // Whether it is there, with its model.
    [[nodiscard]] static bool is_there();

    // Throws std::runtime_error if it cannot start.
    Upscaler(const std::filesystem::path& from, const std::filesystem::path& to);
    ~Upscaler();
    Upscaler(const Upscaler&) = delete;
    Upscaler& operator=(const Upscaler&) = delete;

    [[nodiscard]] bool has_ended();

private:
    SDL_Process* process_ = nullptr;
    bool ended_ = false;
};

// Without alpha.
void write_png(Image& image, const std::filesystem::path& path);
Image read_png(const std::filesystem::path& path);
// Whether the other program has finished with a file.
bool is_whole_png(const std::filesystem::path& path);

}  // namespace purple
