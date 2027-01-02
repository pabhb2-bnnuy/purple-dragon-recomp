#include "app/driver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

namespace purple {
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
    if (shaking) {
        const Shaking now = shaking();
        shaken_ = {std::max(shaken_.strong, now.strong), std::max(shaken_.weak, now.weak)};
    }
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
            if (word == "l") held_.left = 255;
            if (word == "r") held_.right = 255;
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
    } else if (order_ == "travel") {
        seconds = 40;
        words >> to_.x >> to_.y >> to_.z >> seconds;
        jumped_ = 0;
        look_for_way();
    } else if (order_ == "show") {
        std::uint32_t from = 0, count = 0;
        float range = 0;
        words >> name_ >> range >> std::hex >> from >> count;
        const Vector here = hero();
        for (const Prop& p : props()) {
            if (!contains(p.name, name_) || distance(p.at.x - here.x, p.at.z - here.z) > range) continue;
            std::printf("  %s %08X %.0f %.0f %.0f:", p.name.c_str(), p.address, p.at.x, p.at.y, p.at.z);
            for (std::uint32_t i = 0; i < count; ++i) {
                const std::uint32_t at = p.address + from + 4 * i;
                std::printf(" +%X %X(%g)", from + 4 * i, load32(&cpu_, at), loadf(&cpu_, at));
            }
            std::printf("\n");
        }
    } else if (order_ == "map") {
        float size = 0, above = 0;
        std::string path;
        words >> size >> above >> path;
        map(size, above, path);
    } else if (order_ == "peek") {
        std::uint32_t at = 0, count = 0;
        for (words >> std::hex >> at >> count; count > 0; --count, at += 4) {
            std::printf(" %08X(%g)", load32(&cpu_, at), loadf(&cpu_, at));
        }
        std::printf("\n");
    } else if (order_ == "count") {
        words >> seconds >> name_;
        counter_ = std::make_unique<CallCounter>(console_.machine(), name_);
    } else if (order_ == "rate") {
        std::uint32_t limit = 0;
        words >> limit;
        if (set_limit) set_limit(limit);
    } else if (order_ == "mouse") {
        float right = 0, down = 0;
        words >> right >> down;
        if (move_mouse) move_mouse(right, down);
    } else if (order_ == "skip") {
        if (skip_cutscene) skip_cutscene();
    } else if (order_ == "script") {
        std::string text;
        std::getline(words >> std::ws, text);
        call_with_text("Console_Execute__FPCc", text);
    } else if (order_ == "level") {
        words >> name_;
        go_to_level(name_);
    } else if (order_ == "trace") {
        trace_ = !trace_;
    } else if (order_ == "ray") {
        Place a, b;
        words >> a.x >> a.y >> a.z >> b.x >> b.y >> b.z;
        if (const auto hit = ray(a, b, 0)) {
            std::printf("  touches %.0f %.0f %.0f\n", hit->x, hit->y, hit->z);
        } else {
            std::printf("  nothing\n");
        }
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
    } else if (order_ != "quit") {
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
    } else if (order_ == "travel") {
        return follow_way();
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
    Cpu cpu = console_.interrupt_cpu();
    const std::uint32_t camera = Machine::call(cpu, console_.machine().symbol("MKView_GetCameraMatrix__Fv"));
    const Vector here = hero(), axis = vector(camera + 0x20), eye = vector(camera + 0x30);
    // The third row is the line of sight, but may point backwards.
    const bool backwards = axis.x * (here.x - eye.x) + axis.z * (here.z - eye.z) < 0;
    const float length = std::max(distance(axis.x, axis.z), 0.001f) * (backwards ? -1.0f : 1.0f);
    const float ahead_x = axis.x / length, ahead_z = axis.z / length;
    const float x = to.x - here.x, z = to.z - here.z;
    const float left = std::max(distance(x, z), 1.0f);
    return {(x * ahead_z - z * ahead_x) / left, (x * ahead_x + z * ahead_z) / left};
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

// Calls a function of the game that takes a text.
std::uint32_t Driver::call_with_text(std::string_view function, const std::string& text) {
    Cpu cpu = console_.interrupt_cpu();
    cpu.r[1] = (cpu.r[1] - static_cast<std::uint32_t>(text.size()) - 32) & ~15u;
    const std::uint32_t at = cpu.r[1] + 16;
    for (std::uint32_t i = 0; i <= text.size(); ++i) {
        store8(&cpu, at + i, static_cast<unsigned char>(text.c_str()[i]));
    }
    return Machine::call(cpu, console_.machine().symbol(function), {at});
}

// What the game does when it loads a saved game.
void Driver::go_to_level(const std::string& name) {
    constexpr std::uint32_t kLevel = 0x32C;
    Cpu cpu = console_.interrupt_cpu();
    const std::uint32_t level = load32(&cpu, console_.machine().symbol("gb") + kLevel);
    const std::uint32_t chunk = call_with_text("GetChunkByName__5LevelFPCc", name);
    if (chunk == 0) {
        std::printf("  there is no such level\n");
        return;
    }
    Machine::call(cpu, console_.machine().symbol("ClearData__8GameDataFv"),
                  {console_.machine().symbol("gameData__8GameData")});
    Machine::call(cpu, console_.machine().symbol("SwitchTo__5LevelFP9ChunkInfo"), {level, chunk});
}

std::optional<Place> Driver::ray(const Place& from, const Place& to, float radius) const {
    static const std::uint32_t line = console_.machine().symbol(
        "MKCollision_RayCollide__FRC9MKVector3RC9MKVector3P17MKCollisionResult15MKCollisionModei");
    static const std::uint32_t ball = console_.machine().symbol(
        "MKCollision_SweepSphereCollide__FRC9MKVector3RC9MKVector3fP17MKCollisionResult15MKCollisionModei");
    Cpu cpu = console_.interrupt_cpu();
    cpu.r[1] -= 0x100;
    const std::uint32_t a = cpu.r[1] + 0x20, b = a + 0x10, result = b + 0x10;
    storef(&cpu, a, from.x), storef(&cpu, a + 4, from.y), storef(&cpu, a + 8, from.z);
    storef(&cpu, b, to.x), storef(&cpu, b + 4, to.y), storef(&cpu, b + 8, to.z);
    // 5: the ground, and objects that do not move by themselves.
    cpu.f[1][0] = cpu.f[1][1] = radius;
    if ((Machine::call(cpu, radius > 0 ? ball : line, {a, b, result, 5, 0}) & 0xFF) == 0) return std::nullopt;
    return vector(result);
}

void Driver::look_for_way() {
    const Vector here = hero();
    const auto touch = [this](const Place& a, const Place& b, float radius) { return ray(a, b, radius); };
    way_ = find_path(touch, here, to_, Legs{});
    next_ = way_.size() > 1 ? 1 : 0;
    const Place end = way_.back().at;
    std::printf("  way of %zu steps, %td jumps, ends %.0f from there\n", way_.size(),
                std::ranges::count(way_, true, &PathStep::jump), distance(end.x - to_.x, end.z - to_.z));
}

bool Driver::follow_way() {
    const double now = console_.seconds();
    const Vector here = hero();
    const auto away = [&](const Place& p) { return distance(p.x - here.x, p.z - here.z); };
    if (away(to_) < 100 && std::abs(to_.y - here.y) < 200) return true;
    if (next_ >= way_.size()) return true;

    if (jumped_ > 0) {
        // In the air: one jump, and another before the first one ends if it is far or high.
        const PathStep& landing = way_[next_];
        const double t = now - jumped_;
        walk(landing.at);
        pad_.buttons = 0;
        if (t < 0.3 || (twice_ && t > 0.45 && t < 0.8)) pad_.buttons = 0x100;
        still_ = std::abs(here.y - last_.y) < 1 ? still_ + 1 : 0;
        last_ = here;
        if (t < 0.6 || (still_ < 6 && t < 3)) return false;
        jumped_ = 0, checked_ = now;
        if (away(landing.at) < 160 && std::abs(landing.at.y - here.y) < 120) return ++next_ == way_.size();
        ++stuck_;
        look_for_way();
        return false;
    }
    if (now - checked_ > 1) {
        const bool stuck = distance(here.x - last_.x, here.z - last_.z) < 40;
        checked_ = now, last_ = here;
        if (stuck || away(way_[next_].at) > 500) {
            if (++stuck_ > 8) {
                std::printf("  no way on\n");
                return true;
            }
            look_for_way();
        }
    }
    // Past the places that are already behind.
    std::size_t nearest = next_;
    for (std::size_t i = next_; i < std::min(next_ + 6, way_.size()) && !way_[i].jump; ++i) {
        if (away(way_[i].at) < away(way_[nearest].at)) nearest = i;
    }
    const bool before_jump = nearest + 1 < way_.size() && way_[nearest + 1].jump;
    if (way_[next_].jump || (away(way_[nearest].at) < (before_jump ? 50 : 90) &&
                             std::abs(way_[nearest].at.y - here.y) < 160)) {
        if (!way_[next_].jump) next_ = nearest + 1;
        if (next_ == way_.size()) return true;
        if (way_[next_].jump) {
            const Place& landing = way_[next_].at;
            twice_ = landing.y - here.y > 170 || away(landing) > 420;
            jumped_ = now, still_ = 0, last_ = here;
            return false;
        }
    }
    // A little further, so that he runs instead of stepping on each place.
    std::size_t target = next_;
    while (target + 1 < way_.size() && !way_[target + 1].jump && away(way_[target + 1].at) < 260 &&
           target < next_ + 3) {
        ++target;
    }
    walk(way_[target].at);
    pad_.buttons = 0;
    if (trace_ && std::fmod(now, 0.5) < 0.017) {
        std::printf("   at %.0f %.0f %.0f, step %zu to %.0f %.0f %.0f\n", here.x, here.y, here.z, next_,
                    way_[next_].at.x, way_[next_].at.y, way_[next_].at.z);
    }
    return false;
}

// A picture of the ground around the hero from above, as text for a tool to draw.
void Driver::map(float size, float above, const std::string& path) const {
    const Vector here = hero();
    std::ofstream file(path);
    const float cell = size / 100;
    file << here.x << ' ' << here.y << ' ' << here.z << ' ' << cell << '\n';
    for (int z = -50; z <= 50; ++z) {
        for (int x = -50; x <= 50; ++x) {
            const float px = here.x + static_cast<float>(x) * cell, pz = here.z + static_cast<float>(z) * cell;
            const auto hit = ray({px, here.y + above, pz}, {px, here.y - 2500, pz}, 0);
            file << (hit ? static_cast<int>(hit->y) : -99999) << ' ';
        }
        file << '\n';
    }
    for (const Prop& p : props()) {
        if (std::abs(p.at.x - here.x) < size / 2 && std::abs(p.at.z - here.z) < size / 2) {
            file << p.name << ' ' << p.at.x << ' ' << p.at.y << ' ' << p.at.z << '\n';
        }
    }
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
    if (shaken_ != Shaking{}) std::printf("  shook %.2f strong, %.2f weak\n", shaken_.strong, shaken_.weak);
    shaken_ = {};
    if (doing) std::printf("  doing: %s\n", doing().c_str());
    if (counter_) {
        for (const auto& [name, calls] : counter_->counts()) {
            std::printf("  called %u %s\n", calls, name.c_str());
        }
        counter_.reset();
    }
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

}  // namespace purple
