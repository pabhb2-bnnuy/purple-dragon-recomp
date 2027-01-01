#include "game/pc_menu.h"

#include <algorithm>
#include <charconv>

#include "formats/byte_source.h"
#include "formats/ini_file.h"

namespace purple {
namespace {

constexpr const char* kRunCommand = "Console_Execute__FPCc";
constexpr const char* kUpdateChoices = "Update__17ScriptButtonGroupFv";
constexpr const char* kTextRoom = "Init__13UIStringTableFi";
constexpr const char* kChanged = "this version of the game has another Options menu";
// Our orders for the game's console: "pc 0 3" says which choice the option number 3 of the first page
// has, and "pc 0 3 1" changes it to the second one.
constexpr std::string_view kCommand = "pc ";
constexpr std::string_view kPage = "PcOptions";  // and its number after it

PcMenu* g_menu = nullptr;

using Values = std::vector<std::string>;

Values place(int x, int y) { return {std::to_string(x) + ".0", std::to_string(y) + ".0", "0.0"}; }

IniLine& add_text(IniLine& to, const std::string& text, int x, int y, int width, const char* side) {
    IniLine& line = to.add("DSText");
    line.add("position", place(x, y));
    line.add("width", {std::to_string(width) + ".0"});
    line.add("height", {"40.0"});
    line.add("alignment", {"middle", side});
    line.add("font", {"font_game"});
    line.add("text", {text});
    return line;
}

IniLine& add_button(IniLine& to, const char* kind, const std::string& id, int y) {
    IniLine& button = to.add(kind);
    button.add("id", {id});
    button.add("colour", Values(4, "1.0"));
    button.add("position", place(0, y));
    return button;
}

void add_event(IniLine& to, const char* event, const char* target, const char* message, Values argument = {}) {
    IniLine& line = to.add(event);
    line.add("target", {target});
    line.add("message", {message});
    if (!argument.empty()) line.add("argument", std::move(argument));
}

// One of the values of a line inside another, such as the height of its position.
std::string& value_in(IniLine& line, std::string_view name, std::size_t index) {
    const auto found = std::ranges::find(line.lines, name, &IniLine::name);
    if (found == line.lines.end() || index >= found->values.size()) {
        throw FormatError(kChanged);
    }
    return found->values[index];
}

std::string page_id(std::size_t number) { return std::string(kPage) + std::to_string(number); }

// The buttons that open our pages go first. The one for a wide television goes away: it is now in our
// page as the shape of the picture. All of them take as much room as before.
void add_page_buttons(std::vector<IniLine>& lines, const std::vector<MenuPage>& pages) {
    const auto first = std::ranges::find(lines, "ThrobButton", &IniLine::name);
    const auto old = std::find_if(first, lines.end(), [](IniLine& line) {
        return line.name == "ThrobButton" && value_in(line, "id", 0) == "Widescreen";
    });
    if (old == lines.end()) throw FormatError(kChanged);
    const auto is_button = [](const IniLine& line) { return line.name == "ThrobButton"; };
    const double top = std::stod(value_in(*first, "position", 1));
    const double bottom = std::stod(value_in(*std::find_if(lines.rbegin(), lines.rend(), is_button), "position", 1));
    const auto place = first - lines.begin();
    lines.erase(old);

    IniLine holder;
    // With this name, the game says that the button A opens it. It was for something that only
    // another console had.
    for (std::size_t i = 0; i < pages.size(); ++i) {
        IniLine& button = add_button(holder, "ThrobButton", "Position", 0);
        add_text(button, pages[i].title, 0, 0, 350, "centre");
        add_event(button, "OnActivate", "system", "PushScreen", {page_id(i)});
    }
    lines.insert(lines.begin() + place, holder.lines.begin(), holder.lines.end());
    const auto count = std::ranges::count_if(lines, is_button);
    std::ptrdiff_t number = 0;
    for (IniLine& line : lines) {
        if (!is_button(line)) continue;
        const double part = static_cast<double>(number++) / static_cast<double>(count - 1);
        value_in(line, "position", 1) = std::to_string(top + (bottom - top) * part);
    }
}

void add_prompt(IniLine& to, const char* id, int x, int width, int string_id) {
    IniLine& line = to.add("PromptText");
    line.add("id", {id});
    line.add("position", place(x, 0));
    line.add("width", {std::to_string(width) + ".0"});
    line.add("height", {"36.0"});
    line.add("alignment", {"middle", "centre"});
    line.add("font", {"font_game"});
    line.add("stringId", {std::to_string(string_id)});
}

IniLine make_screen(const MenuPage& page, std::size_t number, const IniLine* background) {
    IniLine screen;
    screen.name = "UIScreen";
    screen.add("id", {page_id(number)});
    screen.add("position", place(0, 0));
    if (background) screen.lines.push_back(*background);
    add_text(screen, page.title, 320, 60, 340, "centre");

    IniLine& buttons = screen.add("MarkerButtonGroup");
    buttons.add("id", {"PcButtons"});
    buttons.add("position", place(320, 260));
    // As far apart as in the game's own pages, if they fit.
    const int gaps = static_cast<int>(page.options.size()) - 1;
    const int row_height = std::min(40, 324 / std::max(gaps, 1));
    int y = -row_height * gaps / 2;
    for (std::size_t i = 0; i < page.options.size(); ++i, y += row_height) {
        const MenuOption& option = page.options[i];
        const std::string command = std::string(kCommand) + std::to_string(number) + " " + std::to_string(i);
        IniLine& button = add_button(buttons, "ThrobButton", "Pc" + std::to_string(i), y);
        add_text(button, option.text, 0, 0, 350, "right");
        IniLine& choices = button.add("ScriptButtonGroup");
        choices.add("position", place(20, 0));
        choices.add("onReset", {command});
        for (std::size_t j = 0; j < option.choices.size(); ++j) {
            IniLine& choice = add_button(choices, "ScriptOptionButton", "Choice" + std::to_string(j), 0);
            choice.add("onSelect", {command + " " + std::to_string(j)});
            add_text(choice, option.choices[j], 0, 0, 220, "left");
        }
    }

    // The bar at the bottom that says what the buttons do, with the game's own texts.
    constexpr int kSelect = 48, kChange = 49, kBack = 55;
    IniLine& bar = screen.add("UIImage");
    bar.add("colour", {"0.0", "0.0", "0.0", "0.5"});
    bar.add("position", place(320, 473));
    bar.add("width", {"856.0"});
    bar.add("height", {"27.0"});
    bar.add("alignment", {"bottom", "centre"});
    IniLine& prompts = screen.add("PromptGroup");
    prompts.add("position", place(320, 460));
    prompts.add("width", {"726.0"});
    prompts.add("height", {"36.0"});
    add_prompt(prompts, "Back", -210, 100, kBack);
    add_prompt(prompts, "LeftRight", 30, 150, kChange);
    add_prompt(prompts, "UpDown", 220, 150, kSelect);

    add_event(screen, "OnUpPressed", "PcButtons", "SelectPrevious");
    add_event(screen, "OnDownPressed", "PcButtons", "SelectNext");
    add_event(screen, "OnCancelPressed", "system", "PopScreen");
    return screen;
}

void add_pages(IniLine& menu, const std::vector<MenuPage>& pages) {
    IniLine* const options = menu.find_id("OptionsScreen");
    IniLine* const buttons = options ? options->find_id("OptionsButtons") : nullptr;
    if (!buttons) throw FormatError(kChanged);
    add_page_buttons(buttons->lines, pages);
    const auto background = std::ranges::find(options->lines, "UIReference", &IniLine::name);
    const IniLine copy = background == options->lines.end() ? IniLine{} : *background;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        menu.lines.push_back(make_screen(pages[i], i, copy.name.empty() ? nullptr : &copy));
    }
}

}  // namespace

PcMenu::PcMenu(Machine& machine, MenuFiles& menus,
               std::function<std::vector<MenuPage>(std::string_view)> pages)
    : run_command_(machine.original(kRunCommand)), update_choices_(machine.original(kUpdateChoices)),
      make_text_room_(machine.original(kTextRoom)) {
    machine.replace(kRunCommand, run_command);
    machine.replace(kUpdateChoices, update_choices);
    machine.replace(kTextRoom, make_text_room);
    menus.on_load([this, make_pages = std::move(pages)](std::string_view name, std::string_view language,
                                                      IniLine& menu) {
        if (name != "options.ui.bni") return;
        pages_ = make_pages(language);
        add_pages(menu, pages_);
    });
    g_menu = this;
}

PcMenu::~PcMenu() { g_menu = nullptr; }

void PcMenu::run_command(Cpu* c) {
    const std::string command = read_text(c->r[3]);
    if (!command.starts_with(kCommand)) return g_menu->run_command_(c);
    c->f[1][0] = c->f[1][1] = g_menu->obey(command);
}

// Does what one of our orders says. Returns which choice the option has.
double PcMenu::obey(std::string_view command) {
    command.remove_prefix(kCommand.size());
    const char* const end = command.data() + command.size();
    std::size_t page = 0, option = 0;
    int choice = 0;
    const char* next = std::from_chars(command.data(), end, page).ptr;
    if (next == end || page >= pages_.size()) return 0;
    next = std::from_chars(next + 1, end, option).ptr;
    if (option >= pages_[page].options.size()) return 0;
    const MenuOption& which = pages_[page].options[option];
    // The game also says it when the page opens.
    if (next != end && std::from_chars(next + 1, end, choice).ec == std::errc{} && choice != which.chosen()) {
        which.choose(choice);
    }
    return which.chosen();
}

// All the texts of the game's menus share a place of a fixed size, and those that do not fit are not seen. Ours need
// more. The small ones are for other things.
void PcMenu::make_text_room(Cpu* c) {
    constexpr std::uint32_t kSmallest = 0x800, kMore = 0x1000;
    if (c->r[4] >= kSmallest) c->r[4] += kMore;
    g_menu->make_text_room_(c);
}

// The game does this in each frame for each option that can be seen. Choosing something in one may
// change another, which has to show it.
void PcMenu::update_choices(Cpu* c) {
    constexpr std::uint32_t kSelected = 0x68, kCommandAt = 0x80;  // offsets in the group of choices
    const std::uint32_t group = c->r[3];
    g_menu->update_choices_(c);
    const std::uint32_t command_at = load32(c, group + kCommandAt);
    if (command_at == 0) return;
    const std::string command = read_text(command_at);
    if (!command.starts_with(kCommand)) return;
    const auto chosen = static_cast<std::uint32_t>(g_menu->obey(command));
    const std::uint32_t selected = load32(c, group + kSelected);
    // It is -1 until the page opens.
    if (selected == 0xFFFFFFFF || selected == chosen) return;
    Machine::call(*c, Machine::current().symbol("SetSelection__17ScriptButtonGroupFi"), {group, chosen});
}

}  // namespace purple
