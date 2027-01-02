#include "saves/save_texts.h"

#include <algorithm>
#include <array>
#include <vector>

#include "core/game_text.h"

namespace purple {
namespace {

constexpr std::string_view kNewParagraph = "\\n\\n", kNewLine = "\\n";

constexpr std::array<std::string_view, 6> kLanguages{"EN", "ES", "FR", "DE", "IT", "NL"};
using Text = std::array<std::string_view, 6>;
constexpr Text kKeepOpen{
    "Please do not close the game while it is saving.",        "No cierres el juego mientras se guarda.",
    "Ne fermez pas le jeu pendant la sauvegarde.",             "Bitte das Spiel beim Speichern nicht schließen.",
    "Non chiudere il gioco durante il salvataggio.",           "Sluit het spel niet af tijdens het opslaan."};
constexpr Text kManage{"Manage Saves", "Gestionar las partidas", "Gérer les sauvegardes", "Spielstände verwalten",
                       "Gestisci i salvataggi", "Spellen beheren"};
constexpr Text kSaves{"Saved games", "Partidas guardadas", "Parties sauvegardées", "Spielstände", "Partite salvate",
                      "Opgeslagen spellen"};
constexpr Text kNone{"There are no saved games.", "No hay partidas guardadas.", "Aucune partie sauvegardée.",
                     "Es gibt keine Spielstände.", "Non ci sono partite salvate.", "Er zijn geen opgeslagen spellen."};
constexpr Text kFull{"No room to save", "No cabe la partida", "Espace insuffisant", "Kein Speicherplatz",
                     "Spazio insufficiente", "Geen ruimte meer"};
constexpr Text kNoRoom{"There is no room for more saved games.", "No hay sitio para más partidas guardadas.",
                       "Il n'y a plus de place pour d'autres sauvegardes.", "Kein Platz für weitere Spielstände.",
                       "Non c'è spazio per altre partite salvate.", "Er is geen ruimte voor meer opgeslagen spellen."};
constexpr Text kUnusable{"The saved games cannot be used.", "No se pueden usar las partidas guardadas.",
                         "Les sauvegardes sont inutilisables.", "Die Spielstände sind nicht verwendbar.",
                         "Le partite salvate non sono utilizzabili.", "De opgeslagen spellen zijn onbruikbaar."};
constexpr Text kDamaged{
    "One or more saved games are damaged, and have to be deleted.", "Hay partidas dañadas y hay que borrarlas.",
    "Des sauvegardes sont endommagées et doivent être effacées.",   "Spielstände sind beschädigt und müssen gelöscht werden.",
    "Alcuni salvataggi sono danneggiati e vanno cancellati.",       "Er zijn spellen beschadigd, die gewist moeten worden."};

std::vector<std::string> paragraphs_of(std::string_view text) {
    std::vector<std::string> paragraphs;
    for (;;) {
        const std::size_t end = text.find(kNewParagraph);
        paragraphs.emplace_back(text.substr(0, end));
        if (end == text.npos) return paragraphs;
        text.remove_prefix(end + kNewParagraph.size());
    }
}

std::string join(const std::vector<std::string>& paragraphs) {
    std::string text;
    for (const std::string& paragraph : paragraphs) {
        if (!text.empty()) text += kNewParagraph;
        text += paragraph;
    }
    return text;
}

}  // namespace

GameTexts without_memory_cards(const GameTexts& texts, std::string_view language) {
    const auto found = std::ranges::find(kLanguages, language);
    const std::size_t which = found == kLanguages.end() ? 0 : static_cast<std::size_t>(found - kLanguages.begin());
    const auto ours = [&](const Text& text) { return to_game_text(text[which]); };

    GameTexts changed;
    // Gives the paragraphs of a text, if the game has it, to somebody who changes them.
    const auto change = [&](std::uint32_t number, const auto& how) {
        const auto text = texts.find(number);
        if (text == texts.end()) return;
        std::vector<std::string> paragraphs = paragraphs_of(text->second);
        how(paragraphs);
        changed[number] = join(paragraphs);
    };
    const auto say = [&](std::initializer_list<std::uint32_t> numbers, const Text& text) {
        for (const std::uint32_t number : numbers) {
            change(number, [&](std::vector<std::string>& paragraphs) { paragraphs = {ours(text)}; });
        }
    };

    // "Saving data", and then that the card must stay in its slot.
    for (const std::uint32_t number : {97u, 98u, 99u, 100u}) {
        change(number, [](std::vector<std::string>& paragraphs) { paragraphs.resize(1); });
    }
    // "Select a saved game", and below, the slot.
    change(78, [](std::vector<std::string>& paragraphs) {
        paragraphs[0].resize(std::min(paragraphs[0].size(), paragraphs[0].find(kNewLine)));
    });
    // The notice of the autosave: what not to do meanwhile, and which button to press.
    change(110, [&](std::vector<std::string>& paragraphs) { paragraphs[0] = ours(kKeepOpen); });
    // It could not save by itself: why, that it will not do it any more, how to start it again, and the button.
    const auto failed = texts.find(102);
    for (const std::uint32_t number : {105u, 106u, 107u}) {
        change(number, [&](std::vector<std::string>& paragraphs) {
            paragraphs[0] = failed != texts.end() ? failed->second : ours(kUnusable);
        });
    }
    // "Warning", that what is not saved will be lost, and whether to go on. The game says it without cards elsewhere.
    const auto lost = texts.find(184);
    change(113, [&](std::vector<std::string>& paragraphs) {
        if (paragraphs.size() > 2 && lost != texts.end()) paragraphs = {paragraphs.front(), lost->second, paragraphs.back()};
    });
    // "There are none", and whether to make them.
    change(92, [&](std::vector<std::string>& paragraphs) { paragraphs[0] = ours(kNone); });

    say({71, 72}, Text{"PC", "PC", "PC", "PC", "PC", "PC"});
    say({73}, kManage);
    say({74}, kFull);
    say({77}, kSaves);
    say({79, 80, 86}, kNone);
    say({88, 89, 90, 91}, kNoRoom);
    say({95}, kDamaged);
    say({37, 38, 81, 82, 83, 84, 85, 94, 96, 103, 108}, kUnusable);
    return changed;
}

}  // namespace purple
