#pragma once

#include <SDL3/SDL_gpu.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "core/math.h"
#include "formats/material.h"
#include "formats/model.h"
#include "formats/texture.h"

namespace purple {

struct Camera {
    Mat4 view;
    Mat4 projection;
};

// Draws models with SDL_GPU (Direct3D 12). Everything goes to a picture of our own first, and
// then to the window, so its size does not have to match the window's.
class Renderer {
public:
    explicit Renderer(SDL_Window* window);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Finds what a model needs by name. An empty result means the file does not exist.
    struct Assets {
        std::function<Material(const std::string&)> material;
        std::function<std::optional<Image>(const std::string&)> texture;
    };
    // Replaces the model being shown.
    void set_model(const Model& model, const Assets& assets);

    // False if the display cannot do it, for example without VSync on some systems.
    bool set_vsync(bool enabled);

    // Draws a frame. Does nothing while the window is minimised.
    void draw(const Camera& camera);

    // Reads back the last picture drawn.
    [[nodiscard]] Image read_picture();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace purple
