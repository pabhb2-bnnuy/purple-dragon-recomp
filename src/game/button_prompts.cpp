#include "game/button_prompts.h"

#include <algorithm>
#include <array>
#include <bit>
#include <utility>

namespace purple {
namespace {

ButtonPrompts* g_prompts = nullptr;

constexpr const char* kFont = "font_buttons";
constexpr const char* kCreate = "Create__6MKFontFPCc";
constexpr const char* kDestroy = "Destroy__6MKFontFv";
constexpr const char* kSetLanguage = "Translation_SetLanguage__F19TranslationLanguage";

// Offsets in a font, in its first page, and in each of its letters. There is one for each character, used or not.
constexpr std::uint32_t kPages = 0, kUsers = 0x2C;
constexpr std::uint32_t kLetters = 0x28;
constexpr std::uint32_t kLeft = 0x08, kTop = 0x0C, kRight = 0x10, kBottom = 0x14, kWidth = 0x18;
constexpr std::uint32_t kLetterSize = 32, kCharacters = 256;
// How much smaller than in the texture the game wants them: FontXScale in font_buttons.FontInfo.
constexpr float kScale = 0.8125f;

// The texts that name a button, by their number in the files of translations: the title, the controller that is no
// longer there, and how to move the camera.
constexpr std::array<std::uint32_t, 3> kTexts{128, 60, 328};

void write_number(std::span<std::uint8_t> to, std::uint32_t at, float number) {
    const auto bits = std::bit_cast<std::uint32_t>(number);
    for (std::uint32_t i = 0; i < 4; ++i) to[at + i] = static_cast<std::uint8_t>(bits >> (24 - 8 * i));
}

}  // namespace

ButtonPrompts::ButtonPrompts(Machine& machine)
    : machine_(machine), create_font_(machine.original(kCreate)), destroy_font_(machine.original(kDestroy)),
      set_language_(machine.original(kSetLanguage)) {
    machine.replace(kCreate, create_font);
    machine.replace(kDestroy, destroy_font);
    machine.replace(kSetLanguage, set_language);
    g_prompts = this;
}

ButtonPrompts::~ButtonPrompts() { g_prompts = nullptr; }

void ButtonPrompts::show(PadKind kind, std::vector<ButtonIcon> places) {
    kind_ = kind;
    places_ = std::move(places);
    write_letters();
    write_texts();
}

// The game asks for a font by its name, and gets the one that there is if somebody already has it.
void ButtonPrompts::create_font(Cpu* c) {
    ButtonPrompts& prompts = *g_prompts;
    const bool is_ours = read_text(c->r[3]) == kFont;
    prompts.create_font_(c);
    const std::uint32_t font = c->r[3];
    if (!is_ours || font == 0 || font == prompts.font_) return;
    const std::uint32_t letters = load32(c, load32(c, load32(c, font + kPages)) + kLetters);
    const auto now = prompts.machine_.bytes(letters, kCharacters * kLetterSize);
    if (now.empty()) return;
    prompts.font_ = font;
    prompts.letters_ = letters;
    prompts.own_letters_.assign(now.begin(), now.end());
    prompts.write_letters();
}

void ButtonPrompts::destroy_font(Cpu* c) {
    ButtonPrompts& prompts = *g_prompts;
    if (c->r[3] == prompts.font_ && prompts.font_ != 0 && load32(c, prompts.font_ + kUsers) <= 1) {
        prompts.font_ = prompts.letters_ = 0;
    }
    prompts.destroy_font_(c);
}

void ButtonPrompts::write_letters() {
    if (letters_ == 0) return;
    const auto letters = machine_.bytes(letters_, kCharacters * kLetterSize);
    std::ranges::copy(own_letters_, letters.begin());
    for (const ButtonIcon& icon : places_) {
        const auto letter = letters.subspan(static_cast<std::uint8_t>(icon.letter) * kLetterSize, kLetterSize);
        write_number(letter, kLeft, icon.x / kIconsWidth);
        write_number(letter, kTop, icon.y / kIconsHeight);
        write_number(letter, kRight, (icon.x + icon.width) / kIconsWidth);
        write_number(letter, kBottom, (icon.y + kIconHeight) / kIconsHeight);
        write_number(letter, kWidth, (icon.width + 1) * kScale);
    }
}

// The game reads all its texts again when the language changes.
void ButtonPrompts::set_language(Cpu* c) {
    g_prompts->set_language_(c);
    g_prompts->read_texts(*c);
    g_prompts->write_texts();
}

void ButtonPrompts::read_texts(Cpu& c) {
    texts_.clear();
    const std::uint32_t all = load32(&c, machine_.symbol("gpTranslation_StringArray"));
    const std::uint32_t count = load32(&c, machine_.symbol("gNmbrOfStrings"));
    for (const std::uint32_t number : kTexts) {
        if (number >= count) continue;
        const std::uint32_t address = load32(&c, all + number * 4);
        texts_.push_back({address, read_text(address)});
    }
}

void ButtonPrompts::write_texts() {
    for (const Text& text : texts_) {
        const std::string now = with_buttons_of(kind_, text.own);
        const auto to = machine_.bytes(text.address, static_cast<std::uint32_t>(text.own.size() + 1));
        if (to.size() <= now.size()) continue;
        std::ranges::copy(now, to.begin());
        to[now.size()] = 0;
    }
}

}  // namespace purple
