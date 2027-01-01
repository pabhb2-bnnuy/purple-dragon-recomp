#pragma once

#include <SDL3/SDL_gpu.h>

#include <filesystem>
#include <memory>

#include "formats/texture.h"
#include "graphics/gx_commands.h"
#include "graphics/gx_view.h"
#include "textures/texture_pack.h"
#include "video/video_file.h"

namespace purple {

// Draws what GxCommands reads, with SDL_GPU (Direct3D 12).
//
// The game draws a picture of 640 pixels across. We draw the same shapes at the window's size,
// so the picture is as sharp as the screen, not a small one made bigger.
class GxRenderer final : public GxListener {
public:
    GxRenderer(SDL_Window* window, GxCommands::Memory memory);
    ~GxRenderer() override;

    void draw(const GxState& state, const GxDraw& draw) override;
    void copy(const GxState& state) override;

    // Waits until the last picture is on its way to the screen.
    void finish();

    // Draws everything with the general shaders, as it does until the special ones are ready.
    void use_one_shader();

    // Keeps in this file the shaders that it makes, to have them ready the next time. After the
    // first `set_view`, and before drawing.
    void use_shader_file(const std::filesystem::path& path);

    // Where the large textures are, if the view asks for them. They appear as they are added to it.
    void use_textures(const TexturePack& pack);
    // Another one instead of one of the game's, always. With null, the game's again.
    void replace_texture(const TextureName& name, std::shared_ptr<const LargeTexture> texture);
    // The same for the three textures of a picture of a video, which is only shown for a moment. From any thread.
    void add_video_picture(const std::array<TextureName, 3>& names, std::shared_ptr<const VideoPicture> picture);

    // Whether the view can ask for FSR.
    [[nodiscard]] bool has_fsr() const;
    // False if the display cannot do it.
    bool set_vsync(bool enabled);
    // For the pictures from now on. Only while there is nothing left to draw.
    void set_view(const GxView& view);

    // Pictures finished since the start.
    [[nodiscard]] std::uint64_t frames() const;
    // Pictures that FSR has made up and put between those.
    [[nodiscard]] std::uint64_t made_up_frames() const;
    // Whether there is one after the last picture. In menus there is none.
    [[nodiscard]] bool makes_up_frames() const;
    // What the last frame took to draw. Shapes drawn alike are joined in one draw.
    struct Stats {
        std::size_t shapes = 0, draws = 0, triangles = 0, textures = 0, copies = 0;
    };
    [[nodiscard]] Stats stats() const;
    // Seconds on the wall sending pictures to the graphics card, and waiting for it, since the start.
    [[nodiscard]] double send_time() const;
    [[nodiscard]] double wait_time() const;
    // Reads back the last finished picture.
    [[nodiscard]] Image read_picture();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace purple
