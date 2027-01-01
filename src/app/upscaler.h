#pragma once

#include <filesystem>

#include "formats/texture.h"

struct SDL_Process;

namespace purple {

// The models that we have for it. One has learnt from the textures of other games, and the other from videos that had
// been made small and damaged, as those of the game are.
enum class EnlargeModel { Textures, Videos };

// Another program (upscaler/, next to ours), which makes pictures larger on the graphics card. It takes all the PNG
// files of a folder, and leaves the large ones in another, with the same names. The game goes before it on the
// graphics card, if that can be. It is gone when this is.
class Upscaler {
public:
    // Whether it is there, with that model.
    [[nodiscard]] static bool has(EnlargeModel model);

    // Throws std::runtime_error if it cannot start.
    Upscaler(EnlargeModel model, const std::filesystem::path& from, const std::filesystem::path& to);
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
