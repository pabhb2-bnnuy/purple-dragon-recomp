#include "game/save_notices.h"

#include <algorithm>

#include "saves/save_texts.h"

namespace purple {
namespace {

Function g_set_language = nullptr;

// The game has read all its texts again.
void set_language(Cpu* c) {
    constexpr std::uint32_t kLanguageSize = 0x14, kCode = 8;
    Machine& machine = Machine::current();
    const std::uint32_t language = machine.symbol("gLanguageInfo") + c->r[3] * kLanguageSize;
    g_set_language(c);

    const std::uint32_t all = load32(c, machine.symbol("gpTranslation_StringArray"));
    const std::uint32_t count = load32(c, machine.symbol("gNmbrOfStrings"));
    GameTexts texts;
    for (std::uint32_t number = 0; number < count; ++number) {
        if (const std::uint32_t at = load32(c, all + number * 4)) texts[number] = read_text(at);
    }
    for (const auto& [number, text] : without_memory_cards(texts, read_text(load32(c, language + kCode)))) {
        const std::size_t room = texts[number].size();
        const auto to = machine.bytes(load32(c, all + number * 4), static_cast<std::uint32_t>(room + 1));
        if (to.size() != room + 1) continue;
        const std::size_t size = std::min(text.size(), room);
        std::copy_n(text.begin(), size, to.begin());
        to[size] = 0;
    }
}

}  // namespace

void install_save_notices(Machine& machine) {
    constexpr const char* kSetLanguage = "Translation_SetLanguage__F19TranslationLanguage";
    g_set_language = machine.original(kSetLanguage);
    machine.replace(kSetLanguage, set_language);
}

}  // namespace purple
