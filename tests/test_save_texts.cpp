// What the game says about memory cards, without them.

#include <string>

#include "check.h"
#include "saves/save_texts.h"

using namespace purple;

int main() {
    // Not the game's words, but as it builds them.
    const std::string card = "The CARD in %s, and a lot more about that CARD, enough to have room for anything else.";
    const std::string press = "Press <font=f:0>)</font>.";
    GameTexts texts;
    for (std::uint32_t number = 37; number <= 113; ++number) texts[number] = card;
    texts[64] = "Saved.";
    texts[78] = "Pick one.\\n(%s)";
    texts[92] = card + "\\n\\nCreate?";
    for (const std::uint32_t number : {97u, 98u, 99u, 100u}) texts[number] = "Saving.\\n\\n" + card;
    texts[102] = "Failed.";
    texts[105] = card + "\\n\\nNo more autosaves.\\n\\n" + press;
    texts[110] = card + "\\n\\n" + press;
    texts[113] = "Careful!\\n\\n" + card + "\\n\\nGo on?";
    texts[184] = "You will lose it.";

    for (const char* language : {"EN", "ES", "FR", "DE", "IT", "NL", "US"}) {
        const GameTexts now = without_memory_cards(texts, language);
        CHECK(now.size() > 30);
        for (const auto& [number, text] : now) {
            CHECK(!text.empty());
            CHECK(text.size() <= texts[number].size());
            CHECK(text.find("CARD") == text.npos && text.find("%s") == text.npos);
        }
        CHECK(!now.contains(64) && !now.contains(102) && !now.contains(184));
        CHECK(now.at(78) == "Pick one.");
        CHECK(now.at(98) == "Saving.");
        CHECK(now.at(105) == "Failed.\\n\\nNo more autosaves.\\n\\n" + press);
        CHECK(now.at(110).ends_with("\\n\\n" + press) && now.at(110).size() > press.size() + 20);
        CHECK(now.at(113) == "Careful!\\n\\nYou will lose it.\\n\\nGo on?");
        CHECK(now.at(92).ends_with("\\n\\nCreate?"));
    }
    // In each language, and with the letters of the game's font.
    CHECK(without_memory_cards(texts, "ES").at(110).starts_with("No cierres"));
    CHECK(without_memory_cards(texts, "ES").at(95).find("da\xF1" "adas") != std::string::npos);
    CHECK(without_memory_cards(texts, "US").at(86) == without_memory_cards(texts, "EN").at(86));
    // A language file without them is left alone.
    CHECK(without_memory_cards({{1, "Options"}}, "EN").empty());
    return check::finish();
}
