#include <string>

#include "check.h"
#include "core/settings.h"

using namespace purple;

namespace {

void test_what_is_written_can_be_read() {
    CHECK(read_settings(write_settings({})) == Settings{});
    Settings all;
    all.mode = WindowMode::Fullscreen;
    all.window = {1600, 900};
    all.screen = {3840, 2160};
    all.shape = 1.75f;
    all.field_of_view = 20;
    all.antialiasing = 3;
    all.fsr = FsrMode::Generative;
    all.fsr_quality = FsrQuality::Performance;
    all.graphics = Graphics::Custom;
    all.custom = {false, true};
    all.vsync = false;
    all.frame_limit = 180;
    all.show_fps = true;
    all.camera_speed = 70;
    all.mouse_camera = 150;
    all.buttons = ShownButtons::Switch;
    CHECK(read_settings(write_settings(all)) == all);
}

void test_people_can_write_it() {
    const Settings s = read_settings(
        "vsync=no\r\n"
        "   # frame_limit = 30\n"
        "resolution =  1920 x 1080  \n"
        "  display\t= borderless\n"
        "frame_limit = 144");
    CHECK(!s.vsync);
    CHECK((s.screen == Resolution{1920, 1080}));
    CHECK(s.mode == WindowMode::Borderless);
    CHECK(s.frame_limit == 144);
}

void test_nonsense_is_ignored() {
    CHECK(read_settings("") == Settings{});
    CHECK(read_settings("=\n=5\nvsync\n\n#\nsomething = else\n") == Settings{});
    CHECK(read_settings("vsync = maybe\ndisplay = 3D\nantialiasing = 99\nframe_limit = -1\n"
                        "fsr = 4\nfsr_quality = ultra\ngraphics = best\nsoft_particles = 1\nsoft_shadows = soft\n"
                        "resolution = 0x0\nresolution = 1280x\nresolution = big\nwindow_size = 10x10\n"
                        "picture_shape = nan\npicture_shape = 0.1\nfield_of_view = 15.5\n"
                        "camera_speed = 0\n") == Settings{});
}

void test_enhancements() {
    Settings s;
    s.custom = {true, false, false, true, false, true, true, false, true, true, false, true};
    CHECK(enhancements(s) == Enhancements{});  // nothing changes until the player asks for it
    s.graphics = Graphics::Enhanced;
    CHECK(enhancements(s) == kAllEnhancements);
    s.graphics = Graphics::Custom;
    CHECK(enhancements(s) == s.custom);
}

}  // namespace

int main() {
    test_what_is_written_can_be_read();
    test_people_can_write_it();
    test_nonsense_is_ignored();
    test_enhancements();
    return check::finish();
}
