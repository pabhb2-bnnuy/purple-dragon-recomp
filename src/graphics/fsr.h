#pragma once

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <memory>

namespace purple {

// AMD's FSR 3.1, which works with any brand of graphics card. It does two things, and each can be
// used without the other:
//  - It draws the scene with fewer pixels, and finds the rest in the pictures before.
//  - It makes up one more picture between every two. The game does not run any faster for it: what
//    the player does is seen no sooner, and even a little later.
// This is the only file that knows AMD's library. It is all used from the thread that draws.
class Fsr {
public:
    // Returns nothing if the library is not there, or cannot work here.
    static std::unique_ptr<Fsr> load(SDL_GPUDevice* device);
    ~Fsr();
    Fsr(const Fsr&) = delete;
    Fsr& operator=(const Fsr&) = delete;

    struct Size {
        std::uint32_t width = 0, height = 0;
        bool operator==(const Size&) const = default;
    };
    // The scene, before anything flat goes over it.
    struct Scene {
        SDL_GPUTexture *colour = nullptr, *depth = nullptr;
        SDL_GPUTexture* motion = nullptr;  // see motion.hlsl
        Size size;
        std::array<float, 2> jitter{};  // in pixels
        float nearest = 1, farthest = 2;
        float view_angle = 1;  // from top to bottom, in radians
        float milliseconds = 0;  // since the last one
        bool restart = false;  // it has nothing to do with the one before
        // Where the camera is, and its axes: right, up and forward.
        std::array<float, 3> place{};
        std::array<std::array<float, 3>, 3> axes{};
    };

    // Gets what it needs for a finished picture and a window of these sizes, if it does not have it yet. The
    // first time it can take two seconds, so this is for when nobody is playing.
    void get_ready(Size size, Size window);

    // Both write in `commands`, which after this can only be sent.
    // Returns false if it could not.
    bool enlarge(SDL_GPUCommandBuffer* commands, const Scene& scene, SDL_GPUTexture* to, Size size);

    // Whether the window is ready to show pictures in between. To change it, give up the window before,
    // and take it again after.
    void set_window(bool generates);
    [[nodiscard]] bool generates() const { return generates_; }
    // For each picture that goes to the window, before it does. `flatless` is how the window would
    // look without anything flat, and the scene is in that part of it. Without a scene, nothing goes
    // in between.
    struct Part {
        std::int32_t left = 0, top = 0, width = 0, height = 0;
    };
    void prepare(SDL_GPUCommandBuffer* commands, const Scene& scene, SDL_GPUTexture* flatless, Size window,
                 const Part& part);
    void prepare_nothing();
    // How many it has put in between since the start.
    [[nodiscard]] std::uint64_t made() const;

private:
    struct Impl;
    explicit Fsr(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
    bool generates_ = false;
};

}  // namespace purple
