#include "game/menu_files.h"

#include <algorithm>
#include <stdexcept>

namespace purple {
namespace {

constexpr const char* kLoad = "MKArchive_Load__FPCcPiPvi";

MenuFiles* g_files = nullptr;

std::uint32_t call(Cpu* c, const char* name, std::initializer_list<std::uint32_t> arguments = {}) {
    return Machine::call(*c, Machine::current().symbol(name), arguments);
}

}  // namespace

MenuFiles::MenuFiles(Machine& machine) : original_(machine.original(kLoad)) {
    machine.replace(kLoad, load);
    g_files = this;
}

MenuFiles::~MenuFiles() { g_files = nullptr; }

// The game loads a file: its name, where to write its size, and where to put it, which is 0 for
// new memory. It returns where it is, and the game frees it later.
void MenuFiles::load(Cpu* c) {
    const std::string name = read_text(c->r[3]);
    const std::uint32_t size_at = c->r[4];
    const bool is_menu = name.ends_with(".ui.bni") && c->r[5] == 0 && size_at != 0;
    g_files->original_(c);
    const std::uint32_t old = c->r[3];
    if (!is_menu || old == 0) return;

    Machine& m = Machine::current();
    std::vector<IniLine> menu = read_ini(m.bytes(old, load32(c, size_at)));
    if (menu.size() != 1) return;
    const std::string language = read_text(call(c, "GameLanguage_GetCode__Fi", {0xFFFFFFFF}));
    for (const Change& change : g_files->changes_) change(name, language, menu[0]);

    const std::vector<std::uint8_t> file = write_ini(menu);
    const auto size = static_cast<std::uint32_t>(file.size());
    const std::uint32_t heap = call(c, "Current__6MKHeapFv");
    const std::uint32_t place = call(c, "Alloc__6MKHeapFiPCci", {heap, (size + 0x1F) & ~0x1Fu, 0, 0});
    const std::span<std::uint8_t> room = m.bytes(place, size);
    if (room.size() != size) throw std::runtime_error("the game has no memory left for " + name);
    std::ranges::copy(file, room.begin());
    call(c, "Free__6MKHeapFPCvPCci", {heap, old, 0, 0});
    store32(c, size_at, size);
    c->r[3] = place;
}

}  // namespace purple
