#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace purple {

// A line of one of the game's .bni files: a name, maybe with values, and maybe with more lines
// inside. They describe menus, enemies, levels... See docs/formats/bni.md.
struct IniLine {
    std::string section;    // of the lines outside: [section]
    std::string name;
    std::string condition;  // the only console where it counts (GC, P2, XB...); empty for all
    std::vector<std::string> values;
    std::vector<IniLine> lines;

    // Adds a line inside, at the end. The reference is good until the next one is added.
    IniLine& add(std::string_view line_name, std::vector<std::string> line_values = {});
    // The first line inside, however deep, that has a line "id = <id>" in it. Capitals do not
    // matter. Returns nullptr if there is none.
    [[nodiscard]] IniLine* find_id(std::string_view id);

    bool operator==(const IniLine&) const = default;
};

std::vector<IniLine> read_ini(std::span<const std::uint8_t> file);
// Only files with one section, as those of the menus are.
std::vector<std::uint8_t> write_ini(const std::vector<IniLine>& lines);

}  // namespace purple
