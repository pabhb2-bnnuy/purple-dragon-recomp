#include "formats/ini_file.h"

#include <algorithm>
#include <array>
#include <map>

#include "formats/endian.h"
#include "formats/text.h"

namespace purple {
namespace {

constexpr std::size_t kHeaderSize = 0x44, kLineSize = 16;
constexpr std::uint16_t kNone = 0xFFFF;
// The strings start at multiples of this, and are told by which.
constexpr std::size_t kStringStep = 4;

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> file) : file_(file) {
        if (file.size() < kHeaderSize) throw FormatError("this .bni file is too short");
        body_ = file.subspan(kHeaderSize);
        line_count_ = load_be32(file, 0x24);
        strings_ = load_be32(file, 0x2C);
        values_ = load_be32(file, 0x30);
        if (line_count_ > body_.size() / kLineSize || strings_ > body_.size()) {
            throw FormatError("the header of this .bni file makes no sense");
        }
    }

    // The lines from one until the end of its list.
    std::vector<IniLine> read(std::size_t index) {
        std::vector<IniLine> lines;
        for (; index < line_count_; ++index) {
            const std::size_t at = index * kLineSize;
            const std::uint16_t value_count = number(at);
            if (value_count == kNone) break;
            // Damaged files could have lines inside themselves.
            if (++lines_read_ > line_count_) throw FormatError("this .bni file has lines in a circle");
            IniLine& line = lines.emplace_back();
            line.section = string(number(at + 2));
            line.name = string(number(at + 4));
            line.condition = string(number(at + 10));
            const std::size_t first = number(at + 6);
            for (std::size_t i = 0; i < value_count; ++i) {
                line.values.push_back(string(number(values_ + (first + i) * 2)));
            }
            const std::uint16_t inside = number(at + 8);
            if (inside != kNone) line.lines = read(inside);
        }
        return lines;
    }

private:
    [[nodiscard]] std::uint16_t number(std::size_t at) const {
        if (at + 2 > body_.size()) throw FormatError("this .bni file ends too early");
        return static_cast<std::uint16_t>(body_[at] << 8 | body_[at + 1]);
    }
    [[nodiscard]] std::string string(std::uint16_t index) const {
        return index == kNone ? std::string() : read_c_string(body_.subspan(strings_), index * kStringStep);
    }

    std::span<const std::uint8_t> file_, body_;
    std::size_t line_count_ = 0, strings_ = 0, values_ = 0, lines_read_ = 0;
};

class Writer {
public:
    std::vector<std::uint8_t> write(const std::vector<IniLine>& lines) {
        if (lines.size() != 1) throw FormatError("only .bni files with one section can be written");
        add(lines);
        const std::size_t values = lines_.size() * kLineSize, strings = values + values_.size() * 2;
        const std::size_t sections = strings + strings_.size();
        std::vector<std::uint8_t> file(kHeaderSize);
        const auto header = [&](std::size_t at, std::size_t number) {
            for (int i = 0; i < 4; ++i) file[at + i] = static_cast<std::uint8_t>(number >> (24 - 8 * i));
        };
        header(0x20, 100);
        header(0x24, lines_.size());
        header(0x28, sections + 4);
        header(0x2C, strings);
        header(0x30, values);
        // The sections, for the game to find them soon: by what their names add up to, and in order.
        header(0x34, sections);
        header(0x38, 1);
        header(0x3C, sections + 2);
        header(0x40, 1);
        const auto add_number = [&](std::uint16_t number) {
            file.push_back(static_cast<std::uint8_t>(number >> 8));
            file.push_back(static_cast<std::uint8_t>(number));
        };
        for (const Line& line : lines_) {
            for (const std::uint16_t number : line) add_number(number);
        }
        for (const std::uint16_t value : values_) add_number(value);
        file.insert(file.end(), strings_.begin(), strings_.end());
        file.resize(file.size() + 4);
        return file;
    }

private:
    // Count of values, section, name, first value, first line inside, condition, and the place
    // where the game keeps a pointer.
    using Line = std::array<std::uint16_t, kLineSize / 2>;

    void add(const std::vector<IniLine>& lines) {
        const std::size_t first = lines_.size();
        for (const IniLine& line : lines) {
            lines_.push_back({small(line.values.size()), string(line.section), string(line.name),
                              small(values_.size()), kNone, string(line.condition), 0, 0});
            for (const std::string& value : line.values) values_.push_back(string(value, true));
        }
        lines_.push_back({kNone});  // the end of the list
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].lines.empty()) continue;
            lines_[first + i][4] = small(lines_.size());
            add(lines[i].lines);
        }
    }

    static std::uint16_t small(std::size_t number) {
        if (number >= kNone) throw FormatError("too much for a .bni file");
        return static_cast<std::uint16_t>(number);
    }

    std::uint16_t string(const std::string& text, bool even_if_empty = false) {
        if (text.empty() && !even_if_empty) return kNone;
        const auto [place, is_new] = known_.try_emplace(text, std::uint16_t{0});
        if (is_new) {
            place->second = small(strings_.size() / kStringStep);
            strings_.insert(strings_.end(), text.begin(), text.end());
            strings_.resize((strings_.size() / kStringStep + 1) * kStringStep);
        }
        return place->second;
    }

    std::vector<Line> lines_;
    std::vector<std::uint16_t> values_;
    std::vector<std::uint8_t> strings_;
    std::map<std::string, std::uint16_t> known_;
};

}  // namespace

IniLine& IniLine::add(std::string_view line_name, std::vector<std::string> line_values) {
    IniLine& line = lines.emplace_back();
    line.name = line_name;
    line.values = std::move(line_values);
    return line;
}

IniLine* IniLine::find_id(std::string_view id) {
    for (IniLine& line : lines) {
        for (const IniLine& inside : line.lines) {
            if (equals_ignore_case(inside.name, "id") && !inside.values.empty() &&
                equals_ignore_case(inside.values[0], id)) {
                return &line;
            }
        }
        if (IniLine* const found = line.find_id(id)) return found;
    }
    return nullptr;
}

std::vector<IniLine> read_ini(std::span<const std::uint8_t> file) { return Reader(file).read(0); }

std::vector<std::uint8_t> write_ini(const std::vector<IniLine>& lines) { return Writer().write(lines); }

}  // namespace purple
