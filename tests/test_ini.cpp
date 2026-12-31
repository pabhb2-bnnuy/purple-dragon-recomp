// The .bni files that describe the menus and much more. These are made up.
#include <string>
#include <utility>

#include "bytes.h"
#include "check.h"
#include "formats/byte_source.h"
#include "formats/ini_file.h"

using namespace purple;

namespace {

std::vector<IniLine> make_menu() {
    std::vector<IniLine> file(1);
    file[0].section = "UserInterface";
    IniLine& screen = file[0].add("Screen");
    screen.add("id", {"Options"});
    IniLine& buttons = screen.add("Buttons");
    buttons.add("id", {"List"});
    buttons.add("position", {"320.0", "-40.0", "0.0"});
    IniLine& button = buttons.add("Button");
    button.add("id", {"Sound"});
    button.add("text", {""});
    button.lines.back().condition = "GC";
    screen.add("include", {"more.ui"});
    return file;
}

void test_what_is_written_can_be_read() {
    const std::vector<IniLine> menu = make_menu();
    CHECK(read_ini(write_ini(menu)) == menu);
    CHECK_THROWS(write_ini(std::vector<IniLine>(2)), FormatError);
}

// The same file, byte by byte, as the game would have it.
void test_layout() {
    std::vector<IniLine> file(1);
    file[0].section = "Top";
    file[0].add("name", {"value", "7"});
    const Bytes b = write_ini(file);
    Bytes expected(0x44 + 4 * 16 + 4 + 24 + 4);
    put_be(expected, 0x20, 100);
    put_be(expected, 0x24, 4);     // lines, and ends of lists
    put_be(expected, 0x28, 0x60);  // size
    put_be(expected, 0x2C, 0x44);  // strings
    put_be(expected, 0x30, 0x40);  // values
    put_be(expected, 0x34, 0x5C);  // sections, in two orders
    put_be(expected, 0x38, 1);
    put_be(expected, 0x3C, 0x5E);
    put_be(expected, 0x40, 1);
    const auto line = [&](std::size_t index, std::initializer_list<unsigned> numbers) {
        std::size_t at = 0x44 + index * 16;
        for (const unsigned number : numbers) put_be16(expected, std::exchange(at, at + 2), number);
    };
    line(0, {0, 0, 0xFFFF, 0, 2, 0xFFFF});
    line(1, {0xFFFF});
    line(2, {2, 0xFFFF, 1, 0, 0xFFFF, 0xFFFF});
    line(3, {0xFFFF});
    put_be16(expected, 0x84, 3);
    put_be16(expected, 0x86, 5);
    put(expected, 0x88, std::string("Top\0name\0\0\0\0value\0\0\0" "7\0\0\0", 24));
    CHECK(b == expected);
}

void test_find() {
    std::vector<IniLine> menu = make_menu();
    IniLine* const sound = menu[0].find_id("sound");
    CHECK(sound && sound->name == "Button");
    CHECK(menu[0].find_id("List") && menu[0].find_id("List")->lines.size() == 3);
    CHECK(!menu[0].find_id("nothing"));
}

void test_damaged_files() {
    const Bytes good = write_ini(make_menu());
    for (std::size_t size = 0; size < good.size() - 4; size += 3) {
        try {
            (void)read_ini(std::span(good).first(size));
        } catch (const FormatError&) {
        }
    }
    CHECK_THROWS(read_ini(std::span(good).first(0x43)), FormatError);
    CHECK_THROWS(read_ini(std::span(good).first(0x80)), FormatError);
    Bytes circle = good;
    put_be16(circle, 0x44 + 8, 0);  // the first line inside itself
    CHECK_THROWS(read_ini(circle), FormatError);
}

}  // namespace

int main() {
    test_what_is_written_can_be_read();
    test_layout();
    test_find();
    test_damaged_files();
    return check::finish();
}
