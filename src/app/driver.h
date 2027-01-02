#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/call_counter.h"
#include "app/path.h"
#include "core/shaking.h"
#include "runtime/console.h"

namespace purple {

// Plays the game by orders, for tests: `--drive <file>`. It obeys the file line by line, and when
// there are no more lines it stops the game's clock until somebody adds one. After each order it
// says where the hero is and which texts have appeared.
//
// It also says how much the controller has had to shake at most.
//
//   wait <seconds>
//   hold <seconds> <button>...        a b x y z l r start up down left right, and for the sticks
//                                     forward back west east, look-up look-down look-left look-right
//   travel <x> <y> <z> [seconds]      looks for a way to a place, and follows it
//   go <x> <z> [seconds]              walks straight to a place, and jumps if it cannot go on
//   ray <x> <y> <z> <x> <y> <z>       what there is between two places
//   map <size> <above> <file>         the height of the ground around the hero, as text
//   show <name> <range> <hex> <hex>   the memory of the objects with that in their name: from, count
//   peek <hex> <hex>                  the memory at an address: address, count
//   trace                             says where the hero is while he travels, or stops saying it
//   fight <name> [seconds]            attacks whatever is nearest with that in its name
//   place <x> <y> <z>                 takes the hero there at once, as the game does itself
//   look <name> [seconds]             turns the camera to whatever is nearest with that in its name
//   near <distance> [name]            lists what there is around
//   count <seconds> <text|text...>    how many times those functions are called, and from where
//   mouse <right> <down>              moves the mouse
//   skip                              skips the cutscene, as its button does
//   level <part>                      starts from a part of a level: ice_01, earth_03, speedway1_01
//   script <text>                     gives an order to the game's own console, as its levels do:
//                                     `send CutsceneBegin 476` starts the cutscene with that number
//   rate <fps>                        changes the limit of frames per second
//   shot <file.bmp>
//   quit
class Driver {
public:
    Driver(Console& console, std::filesystem::path orders);

    // To call at every retrace. Returns the picture to save now, if any.
    std::string update();
    [[nodiscard]] PadState pad() const { return pad_; }

    std::function<void(std::uint32_t frames_per_second)> set_limit;
    std::function<void(float right, float down)> move_mouse;
    std::function<void()> skip_cutscene;
    std::function<Shaking()> shaking;
    std::function<std::string()> doing;  // what Discord would show

private:
    using Vector = Place;
    struct Prop {
        std::string name;
        std::uint32_t address = 0;
        Vector at;
    };

    void start(const std::string& line);
    bool obey();
    void place(const Vector& to);
    std::uint32_t call_with_text(std::string_view function, const std::string& text);
    void go_to_level(const std::string& name);
    void look_for_way();
    bool follow_way();
    void map(float size, float above, const std::string& path) const;
    [[nodiscard]] std::optional<Place> ray(const Place& from, const Place& to, float radius) const;
    void walk(const Vector& to);
    void report();
    [[nodiscard]] std::string next_order();
    [[nodiscard]] std::vector<Prop> props() const;
    [[nodiscard]] Vector vector(std::uint32_t address) const;
    [[nodiscard]] Vector hero() const { return find("spyro").at; }
    // The nearest to the hero with that in its name. Without one, its address is 0.
    [[nodiscard]] Prop find(std::string_view name) const;
    // How far to the right of where the camera looks, and how far ahead, from -1 to 1.
    [[nodiscard]] std::pair<float, float> direction(const Vector& to) const;

    Console& console_;
    Cpu cpu_;
    std::filesystem::path orders_;
    std::size_t line_ = 0;

    PadState pad_;
    std::string order_, name_;
    double until_ = 0, checked_ = 0, jump_until_ = 0, around_until_ = 0, started_ = 0;
    int stuck_ = 0;
    Vector to_, last_;
    PadState held_;
    Shaking shaken_;

    std::unique_ptr<CallCounter> counter_;

    std::vector<PathStep> way_;
    std::size_t next_ = 0;
    double jumped_ = 0;
    int still_ = 0;
    bool trace_ = false, twice_ = false;
};

}  // namespace purple
