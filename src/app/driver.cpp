#include "app/driver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

namespace ember {
namespace {

constexpr float kClose = 60;  // Spyro is about 100 units long

float distance(float x, float z) { return std::sqrt(x * x + z * z); }

bool contains(std::string_view text, std::string_view part) {
    const auto same = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    };
    return !std::ranges::search(text, part, same).empty() || part.empty();
}

Function build_lines = nullptr;

}  // namespace

Driver::Driver(Console& console, std::filesystem::path orders)
    : console_(console), cpu_(console.machine().make_cpu(0)), orders_(std::move(orders)) {
    // Every text that the game puts in a box goes through here.
    build_lines = console.machine().original("DialogBox_BuildLines__FP6MKFontPCcP13DialogBoxLineff");
    console.machine().replace("DialogBox_BuildLines__FP6MKFontPCcP13DialogBoxLineff", [](Cpu* c) {
        static std::string last;
        std::string text = read_text(c->r[4]);
        if (text != last) std::printf("  text: %s\n", text.c_str());
        last = std::move(text);
        build_lines(c);
    });
}

std::string Driver::next_order() {
    std::ifstream file(orders_);
    std::string line;
    for (std::size_t i = 0; std::getline(file, line); ++i) {
        // Without its end, the line may be half written.
        if (i == line_ && !file.eof()) {
            ++line_;
            return line;
        }
    }
    return {};
}

std::string Driver::update() {
    if (!order_.empty() && !obey()) return {};
    if (!order_.empty()) report();
    order_.clear();
    pad_ = {};

    const auto before = std::chrono::steady_clock::now();
    std::string line;
    while ((line = next_order()).empty()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    console_.skip(std::chrono::steady_clock::now() - before);
    std::printf("> %s\n", line.c_str());

    std::istringstream words(line);
    std::string word;
    words >> word;
    if (word == "shot") {
        words >> word;
        return word;
    }
    if (word == "quit") console_.stop();
    start(line);
    return {};
}

void Driver::start(const std::string& line) {
    std::istringstream words(line);
    double seconds = 0;
    words >> order_;
    held_ = {};
    name_.clear();
    if (order_ == "wait" || order_ == "hold") {
        words >> seconds;
        struct Name {
            std::string_view name;
            int button;
        };
        constexpr std::array kButtons{
            Name{"left", 1}, Name{"right", 2}, Name{"down", 4},  Name{"up", 8},
            Name{"z", 0x10}, Name{"r", 0x20},  Name{"l", 0x40},  Name{"a", 0x100},
            Name{"b", 0x200}, Name{"x", 0x400}, Name{"y", 0x800}, Name{"start", 0x1000}};
        for (std::string word; words >> word;) {
            for (const Name& button : kButtons) {
                if (word == button.name) held_.buttons |= static_cast<std::uint16_t>(button.button);
            }
            if (word == "forward") held_.stick_y = 100;
            if (word == "back") held_.stick_y = -100;
            if (word == "east") held_.stick_x = 100;
            if (word == "west") held_.stick_x = -100;
            if (word == "look-up") held_.camera_y = 100;
            if (word == "look-down") held_.camera_y = -100;
            if (word == "look-right") held_.camera_x = 100;
            if (word == "look-left") held_.camera_x = -100;
        }
    } else if (order_ == "go") {
        seconds = 20;
        words >> to_.x >> to_.z >> seconds;
    } else if (order_ == "fight" || order_ == "look") {
        seconds = 20;
        words >> name_ >> seconds;
    } else if (order_ == "place") {
        words >> to_.x >> to_.y >> to_.z;
        place(to_);
    } else if (order_ == "near") {
        float range = 0;
        words >> range >> name_;
        const Vector here = hero();
        std::vector<Prop> found = props();
        std::erase_if(found, [&](const Prop& p) {
            return distance(p.at.x - here.x, p.at.z - here.z) > range || !contains(p.name, name_);
        });
        std::ranges::sort(found, {}, [&](const Prop& p) { return distance(p.at.x - here.x, p.at.z - here.z); });
        for (const Prop& p : found) {
            std::printf("  %-32s %8.0f %7.0f %8.0f  at %.0f\n", p.name.c_str(), p.at.x, p.at.y, p.at.z,
                        distance(p.at.x - here.x, p.at.z - here.z));
        }
    } else {
        std::printf("  unknown order\n");
    }
    started_ = checked_ = console_.seconds();
    until_ = started_ + seconds;
    jump_until_ = around_until_ = 0;
    stuck_ = 0;
    last_ = hero();
}

// Returns whether the order is done.
bool Driver::obey() {
    const double now = console_.seconds();
    pad_ = held_;
    if (now >= until_) return true;
    if (order_ == "go") {
        const Vector here = hero();
        if (distance(to_.x - here.x, to_.z - here.z) < kClose) return true;
        walk(to_);
    } else if (order_ == "fight" || order_ == "look") {
        const Vector here = hero();
        const Prop target = find(name_);
        if (target.address == 0) return true;
        if (order_ == "look") {
            const auto [right, ahead] = direction(target.at);
            if (ahead > 0.99f) return true;
            pad_.camera_x = right > 0 ? 100 : -100;
            return false;
        }
        walk(target.at);
        // One hit after another, as a person would.
        const float away = distance(target.at.x - here.x, target.at.z - here.z);
        if (away < 250 && std::fmod(now, 0.3) < 0.12) pad_.buttons |= 0x200;
    }
    return false;
}

std::pair<float, float> Driver::direction(const Vector& to) const {
    const Vector here = hero(), eye = find("GameCamera").at;
    // The camera always looks more or less at the hero.
    float ahead_x = here.x - eye.x, ahead_z = here.z - eye.z;
    const float length = std::max(distance(ahead_x, ahead_z), 1.0f);
    ahead_x /= length, ahead_z /= length;
    const float x = to.x - here.x, z = to.z - here.z;
    const float left = std::max(distance(x, z), 1.0f);
    return {(x * -ahead_z + z * ahead_x) / left, (x * ahead_x + z * ahead_z) / left};
}

void Driver::place(const Vector& to) {
    const std::uint32_t spyro = find("Spyro").address;
    if (spyro == 0) return;
    Cpu cpu = console_.interrupt_cpu();
    cpu.r[1] -= 32;
    const std::uint32_t at = cpu.r[1] + 16;
    storef(&cpu, at, to.x), storef(&cpu, at + 4, to.y), storef(&cpu, at + 8, to.z);
    cpu.f[1][0] = cpu.f[1][1] = 0;  // where he looks
    Machine::call(cpu, console_.machine().symbol("Teleport__5SpyroFRC9MKVector3fibb"), {spyro, at, 30, 0, 0});
}

void Driver::walk(const Vector& to) {
    const double now = console_.seconds();
    const Vector here = hero();
    const auto [right, ahead] = direction(to);
    // Slower at the end, or it would run in circles around it.
    const float push = std::clamp(distance(to.x - here.x, to.z - here.z) / 3, 45.0f, 100.0f);
    // Something in the way: first jump, then also go around it, by one side and by the other.
    const float turn = now < around_until_ ? (stuck_ % 4 < 2 ? 1.2f : -1.2f) : 0.0f;
    pad_.stick_x = static_cast<std::int8_t>(push * (right * std::cos(turn) + ahead * std::sin(turn)));
    pad_.stick_y = static_cast<std::int8_t>(push * (ahead * std::cos(turn) - right * std::sin(turn)));

    if (now - checked_ > 0.7) {
        if (distance(here.x - last_.x, here.z - last_.z) < 50) {
            jump_until_ = now + 0.9;
            if (++stuck_ > 1) around_until_ = now + 1.2;
        }
        checked_ = now;
        last_ = here;
    }
    // A jump, and another one in the air.
    const double left_to_jump = jump_until_ - now;
    if (left_to_jump > 0.5 || (left_to_jump > 0 && left_to_jump < 0.35)) pad_.buttons |= 0x100;
}

void Driver::report() {
    const Vector here = hero();
    std::printf("  %.1f s: at %.0f %.0f %.0f, took %.1f s\n", console_.seconds(), here.x, here.y, here.z,
                console_.seconds() - started_);
}

Driver::Vector Driver::vector(std::uint32_t address) const {
    Cpu* const c = const_cast<Cpu*>(&cpu_);
    return {static_cast<float>(loadf(c, address)), static_cast<float>(loadf(c, address + 4)),
            static_cast<float>(loadf(c, address + 8))};
}

std::vector<Driver::Prop> Driver::props() const {
    Cpu* const c = const_cast<Cpu*>(&cpu_);
    std::vector<Prop> found;
    const auto valid = [](std::uint32_t address) {
        return address >= 0x80000000 && address < 0x80000000 + MEMORY_SIZE - 0x100;
    };
    const std::uint32_t manager = load32(c, console_.machine().symbol("gMK"));
    if (!valid(manager)) return found;
    const std::uint32_t chunks = load32(c, manager + 0xE8), count = load32(c, manager + 0xEC);
    if (!valid(chunks) || count > 64) return found;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t chunk = load32(c, chunks + 4 * i);
        if (!valid(chunk)) continue;
        // Three lists of objects, each one closed by its own head.
        for (const std::uint32_t list : {0x29E0u, 0x2A2Cu, 0x2A78u}) {
            const std::uint32_t head = chunk + list;
            std::uint32_t prop = load32(c, head + 0x28);
            for (int guard = 0; valid(prop) && prop != head && guard < 5000; ++guard) {
                const std::uint32_t kind = load32(c, prop), matrix = load32(c, prop + 8);
                if (valid(kind) && valid(matrix) && valid(load32(c, kind))) {
                    found.push_back({read_text(load32(c, kind)), prop, vector(matrix + 0x30)});
                }
                prop = load32(c, prop + 0x28);
            }
        }
    }
    return found;
}

Driver::Prop Driver::find(std::string_view name) const {
    std::vector<Prop> all = props();
    const auto spyro = std::ranges::find(all, "Spyro", &Prop::name);
    if (spyro == all.end()) return {};
    const Vector here = spyro->at;
    // Only with exactly that name, if there are any.
    const bool exact = std::ranges::any_of(
        all, [&](const Prop& prop) { return prop.name.size() == name.size() && contains(prop.name, name); });
    Prop nearest;
    float best = 1e9f;
    for (Prop& prop : all) {
        const float away = distance(prop.at.x - here.x, prop.at.z - here.z);
        if (exact && prop.name.size() != name.size()) continue;
        if (away < best && contains(prop.name, name)) nearest = std::move(prop), best = away;
    }
    return nearest;
}

}  // namespace ember
