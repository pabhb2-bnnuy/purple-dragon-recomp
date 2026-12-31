#include "game/picture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace purple {
namespace {

Picture* g_picture = nullptr;

// The game draws menus and texts on a page that is 512 tall, whatever the picture. It is 640 wide on
// a normal television, and 856 on a wide one, with the middle in the same place.
constexpr float kNormalShape = 4.0f / 3, kWideShape = 16.0f / 9;
constexpr float kNormalWidth = 640, kWideWidth = 856, kPageHeight = 512, kMiddle = 320;

// The page is this wide for a picture with that shape.
float page_width(float shape) {
    return kNormalWidth + (kWideWidth - kNormalWidth) * (shape - kNormalShape) / (kWideShape - kNormalShape);
}

// The numbers that the game uses for wide televisions, everywhere it has them. We tell the game that
// it always has one of those, and put here the numbers of the picture that there really is.
enum class Meaning { Left, Right, Width, Shape };
struct Number {
    std::uint32_t address;
    Meaning meaning;
};
constexpr std::array kNumbers{
    // What everything is drawn on, fades and messages.
    Number{0x8058BAD4, Meaning::Shape}, Number{0x8058BA90, Meaning::Left}, Number{0x8058BA94, Meaning::Right},
    Number{0x8058BADC, Meaning::Width}, Number{0x8058C558, Meaning::Shape}, Number{0x8058C540, Meaning::Left},
    Number{0x8058C544, Meaning::Width},
    // The main menu, the pause and the videos in menus.
    Number{0x8058BD48, Meaning::Left}, Number{0x8058BD4C, Meaning::Right}, Number{0x8058DDF8, Meaning::Left},
    Number{0x8058DE04, Meaning::Right}, Number{0x80590E48, Meaning::Left}, Number{0x80590E4C, Meaning::Right}};

float number_for(Meaning meaning, float shape) {
    const float width = page_width(shape);
    switch (meaning) {
        case Meaning::Left: return kMiddle - width / 2;
        case Meaning::Right: return kMiddle + width / 2;
        case Meaning::Width: return width;
        case Meaning::Shape: return shape;
    }
    return 0;
}

void is_wide(Cpu* c) { c->r[3] = 1; }

// The bars behind the texts at the bottom of the menus go from side to side of a wide television.
void widen_bars(IniLine& menu) {
    for (IniLine& line : menu.lines) {
        if (line.name == "width" && !line.values.empty() &&
            (line.values[0] == "856.0" || line.values[0] == "840.0")) {
            line.values[0] = "2400.0";  // more than any picture
        }
        widen_bars(line);
    }
}

std::uint32_t call(Cpu* c, const char* name, std::initializer_list<std::uint32_t> arguments = {}) {
    return Machine::call(*c, Machine::current().symbol(name), arguments);
}

// Whether there is a cutscene now.
bool in_cutscene(Cpu* c) {
    constexpr std::uint32_t kCutscenes = 0x0C, kState = 0x24, kPlayer = 0x78, kOther = 0x84;
    const std::uint32_t cutscenes = load32(c, Machine::current().symbol("gb") + kCutscenes);
    return cutscenes != 0 && load32(c, cutscenes + kState) != 0 &&
           (load32(c, cutscenes + kPlayer) != 0 || load32(c, cutscenes + kOther) != 0);
}

// Some room in the game's stack.
class Room {
public:
    Room(Cpu* c, std::uint32_t size) : cpu_(c), old_(c->r[1]) {
        c->r[1] = (c->r[1] - size - 16) & ~15u;
        address_ = c->r[1] + 16;
    }
    ~Room() { cpu_->r[1] = old_; }
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;
    [[nodiscard]] std::uint32_t address() const { return address_; }

private:
    Cpu* cpu_;
    std::uint32_t old_, address_;
};

}  // namespace

Picture::Picture(Machine& machine, MenuFiles& menus) : machine_(machine) {
    const auto replace = [&](const char* name, Function function) {
        const Function original = machine.original(name);
        machine.replace(name, function);
        return original;
    };
    draw_game_ = replace("Game_Draw__Fv", draw_game);
    draw_level_ = replace("Draw__5LevelFv", draw_level);
    set_projection_ = replace("MKView_SetProjection__Ffff", set_projection);
    draw_hud_item_ = replace("SpyroHud_Draw__FPv12HudItemStatef", draw_hud_item);
    draw_video_ = replace("GameVideo_Draw__FP9GameVideo", draw_video);
    draw_video_frame_ = replace("Video_Draw__FP5Videofffff", draw_video_frame);
    machine.replace("System_IsWideScreenEnabled__Fv", is_wide);
    menus.on_load([](std::string_view, std::string_view, IniLine& menu) { widen_bars(menu); });
    g_picture = this;

    Cpu cpu = machine.make_cpu(0);
    for (const Number& number : kNumbers) {
        const double value = loadf(&cpu, number.address);
        if (std::abs(value - number_for(number.meaning, kWideShape)) > 0.01) {
            throw std::runtime_error("this version of the game keeps its numbers somewhere else");
        }
    }
    set_shape(kNormalShape);
}

Picture::~Picture() { g_picture = nullptr; }

void Picture::set_shape(float shape) {
    if (shape == shape_) return;
    shape_ = shape;
    Cpu cpu = machine_.make_cpu(0);
    for (const Number& number : kNumbers) storef(&cpu, number.address, number_for(number.meaning, shape));
}

void Picture::draw_game(Cpu* c) {
    g_picture->draw_game_(c);
    if (!g_picture->corner_text) return;
    if (const std::string text = g_picture->corner_text(); !text.empty()) g_picture->write_in_corner(c, text);
}

void Picture::draw_level(Cpu* c) {
    g_picture->in_level_ = !in_cutscene(c);
    g_picture->draw_level_(c);
    g_picture->in_level_ = false;
}

// Angle from top to bottom, and the nearest and farthest that can be seen. What is not more than 0
// stays as it was.
void Picture::set_projection(Cpu* c) {
    constexpr double kMost = 2.2;  // radians; beyond it, everything looks too stretched
    if (g_picture->in_level_ && c->f[1][0] > 0) {
        const double extra = g_picture->extra_view_ * std::numbers::pi / 180;
        c->f[1][0] = c->f[1][1] = std::max(c->f[1][0], std::min(c->f[1][0] + extra, kMost));
    }
    g_picture->set_projection_(c);
}

// Each thing around the picture, like Spyro's health, has a place for normal televisions and another
// for wide ones. In other pictures it goes between them, or as much farther as needed.
void Picture::draw_hud_item(Cpu* c) {
    constexpr std::uint32_t kNormal = 0x10, kWide = 0x18;
    const std::uint32_t item = load32(c, c->r[3]);
    const float part = (page_width(g_picture->shape_) - kNormalWidth) / (kWideWidth - kNormalWidth);
    std::array<double, 2> wide{};
    for (std::uint32_t i = 0; i < 2; ++i) {
        const std::uint32_t at = item + kWide + i * 4;
        const double normal = loadf(c, item + kNormal + i * 4);
        wide[i] = loadf(c, at);
        // Up and down there is no more room than on a wide television.
        storef(c, at, normal + (wide[i] - normal) * (i == 0 ? part : std::min(part, 1.0f)));
    }
    g_picture->draw_hud_item_(c);
    for (std::uint32_t i = 0; i < 2; ++i) storef(c, item + kWide + i * 4, wide[i]);
}

void Picture::draw_video(Cpu* c) {
    constexpr std::uint32_t kFlags = 4, kCovers = 2;
    g_picture->video_covers_ = c->r[3] != 0 && (load32(c, c->r[3] + kFlags) & kCovers) != 0;
    g_picture->draw_video_(c);
}

// Left, top, right and bottom are in f1 to f4. Videos have the shape of a wide television. In other
// pictures there are black bars around them; but those behind the menus lose their edges instead.
void Picture::draw_video_frame(Cpu* c) {
    if (c->f[1][0] < 0) {
        const float page = page_width(g_picture->shape_);
        const float width = g_picture->video_covers_ ? std::max(page, kWideWidth) : std::min(page, kWideWidth);
        const float height = kPageHeight * width / kWideWidth;
        const std::array corners{kMiddle - width / 2, (kPageHeight - height) / 2, kMiddle + width / 2,
                                 (kPageHeight + height) / 2};
        for (std::size_t i = 0; i < corners.size(); ++i) c->f[1 + i][0] = c->f[1 + i][1] = corners[i];
    }
    g_picture->draw_video_frame_(c);
}

void Picture::write_in_corner(Cpu* c, const std::string& text) const {
    constexpr std::uint32_t kFont = 0x318, kCentred = 0xA, kWhite = 0xFF808080, kBlack = 0xFF000000;
    const std::uint32_t font = load32(c, Machine::current().symbol("gb") + kFont);
    if (font == 0) return;
    const Room room(c, 0x100);
    const std::uint32_t page = room.address(), place = page + 0x10, matrix = page + 0x20, letters = page + 0x80;
    const std::size_t length = std::min<std::size_t>(text.size(), 0x3F);
    for (std::uint32_t i = 0; i <= length; ++i) {
        store8(c, letters + i, i < length ? static_cast<unsigned char>(text[i]) : 0u);
    }
    call(c, "__ct__11Tools_OrthoFv", {page});
    call(c, "CalcLength__6MKFontFPCc", {font, letters});
    const double width = c->f[1][0];
    call(c, "GetHeight__6MKFontFv", {font});
    const double height = c->f[1][0];
    constexpr double kMargin = 14;
    const auto write = [&](double moved, std::uint32_t colour) {
        storef(c, place, kMiddle + page_width(shape_) / 2 - kMargin - width / 2 + moved);
        storef(c, place + 4, kMargin + height / 2 + moved);
        storef(c, place + 8, 0);
        call(c, "SetIdentity__6MatrixFv", {matrix});
        call(c, "Translate__6MatrixFPC6MatrixRC9MKVector3", {matrix, matrix, place});
        const std::array numbers{width, height, 1.0, 1.0};
        for (std::size_t i = 0; i < numbers.size(); ++i) c->f[1 + i][0] = c->f[1 + i][1] = numbers[i];
        call(c, "DrawString__6MKFontFPCcffP6MatrixiUiffPFPP13TextCharStripiRC6Matrix_vb",
             {font, letters, matrix, kCentred, colour, 0, 1});
    };
    write(1.5, kBlack);
    write(0, kWhite);
    call(c, "__dt__11Tools_OrthoFv", {page, 0xFFFFFFFF});
}

}  // namespace purple
