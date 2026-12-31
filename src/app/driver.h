#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "runtime/console.h"

namespace ember {

// Plays the game by orders, for tests: `--drive <file>`. It obeys the file line by line, and when
// there are no more lines it stops the game's clock until somebody adds one. After each order it
// says where the hero is and which texts have appeared.
//
//   wait <seconds>
//   hold <seconds> <button>...        a b x y z l r start up down left right, and for the sticks
//                                     forward back west east, look-up look-down look-left look-right
//   go <x> <z> [seconds]              walks to a place, and jumps if something is in the way
//   fight <name> [seconds]            attacks whatever is nearest with that in its name
//   place <x> <y> <z>                 takes the hero there at once, as the game does itself
//   look <name> [seconds]             turns the camera to whatever is nearest with that in its name
//   near <distance> [name]            lists what there is around
//   shot <file.bmp>
//   quit
class Driver {
public:
    Driver(Console& console, std::filesystem::path orders);

    // To call at every retrace. Returns the picture to save now, if any.
    std::string update();
    [[nodiscard]] PadState pad() const { return pad_; }

private:
    struct Vector {
        float x = 0, y = 0, z = 0;
    };
    struct Prop {
        std::string name;
        std::uint32_t address = 0;
        Vector at;
    };

    void start(const std::string& line);
    bool obey();
    void place(const Vector& to);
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
};

}  // namespace ember
