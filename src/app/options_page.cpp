#include "app/options_page.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace purple {
namespace {

// In the order of the translations.
constexpr std::array<std::string_view, 6> kLanguages{"EN", "ES", "FR", "DE", "IT", "NL"};
using Text = std::array<std::string_view, kLanguages.size()>;

constexpr Text kTitle{"PC Options", "Opciones de PC", "Options PC", "PC-Optionen", "Opzioni PC", "PC-opties"};
constexpr Text kDisplay{"Display", "Pantalla", "Affichage", "Anzeige", "Schermo", "Weergave"};
constexpr Text kWindow{"Window", "Ventana", "Fenêtre", "Fenster", "Finestra", "Venster"};
constexpr Text kBorderless{"Borderless", "Sin bordes", "Sans bordure", "Randlos", "Senza bordi", "Randloos"};
constexpr Text kFullscreen{"Full Screen", "Completa", "Plein écran", "Vollbild", "Schermo intero",
                           "Volledig scherm"};
constexpr Text kResolution{"Resolution", "Resolución", "Résolution", "Auflösung", "Risoluzione", "Resolutie"};
constexpr Text kShape{"Picture Shape", "Formato", "Format", "Bildformat", "Formato", "Beeldformaat"};
constexpr Text kAutomatic{"Automatic", "Automático", "Automatique", "Automatisch", "Automatico", "Automatisch"};
constexpr Text kFieldOfView{"Field of View", "Campo de visión", "Champ de vision", "Sichtfeld", "Campo visivo",
                            "Gezichtsveld"};
constexpr Text kNormal{"Normal", "Normal", "Normal", "Normal", "Normale", "Normaal"};
constexpr Text kAntialiasing{"Antialiasing", "Antialiasing", "Anticrénelage", "Kantenglättung", "Antialiasing",
                             "Anti-aliasing"};
constexpr Text kGenerative{"FSR Generative", "FSR Generativo", "FSR Génératif", "FSR Generativ", "FSR Generativo",
                           "FSR Generatief"};
constexpr Text kFsrQuality{"FSR Quality", "Calidad FSR", "Qualité FSR", "FSR-Qualität", "Qualità FSR",
                           "FSR-kwaliteit"};
constexpr Text kNative{"Native", "Nativa", "Native", "Nativ", "Nativa", "Origineel"};
constexpr Text kQuality{"Quality", "Calidad", "Qualité", "Qualität", "Qualità", "Kwaliteit"};
constexpr Text kBalanced{"Balanced", "Equilibrada", "Équilibrée", "Ausgewogen", "Bilanciata", "Gebalanceerd"};
constexpr Text kPerformance{"Performance", "Rendimiento", "Performance", "Leistung", "Prestazioni", "Prestaties"};
constexpr Text kVsync{"V-Sync", "Sinc. vertical", "Synchro verticale", "V-Sync", "Sincr. verticale", "V-Sync"};
constexpr Text kLimit{"Frame Limit", "Límite de FPS", "Limite de FPS", "FPS-Limit", "Limite di FPS", "FPS-limiet"};
constexpr Text kNoLimit{"No Limit", "Sin límite", "Sans limite", "Ohne", "Nessuno", "Geen"};
constexpr Text kShowFps{"Show FPS", "Mostrar FPS", "Afficher les FPS", "FPS anzeigen", "Mostra FPS",
                        "FPS tonen"};
constexpr Text kCameraSpeed{"Camera Speed", "Velocidad cámara", "Vitesse caméra", "Kamera-Tempo",
                            "Velocità camera", "Camerasnelheid"};
constexpr Text kMouse{"Mouse Camera", "Cámara con ratón", "Caméra à la souris", "Kamera mit Maus",
                      "Camera con mouse", "Muiscamera"};
constexpr Text kButtons{"Button Icons", "Iconos de botones", "Icônes des boutons", "Tastensymbole",
                        "Icone dei tasti", "Knopicoontjes"};
constexpr Text kLight{"Enhancements: Light", "Mejoras: luz", "Améliorations : lumière", "Verbesserungen: Licht",
                      "Miglioramenti: luce", "Verbeteringen: licht"};
constexpr Text kWorld{"Enhancements: World", "Mejoras: mundo", "Améliorations : monde", "Verbesserungen: Welt",
                      "Miglioramenti: mondo", "Verbeteringen: wereld"};
constexpr Text kGraphics{"Graphics", "Gráficos", "Graphismes", "Grafik", "Grafica", "Beeld"};
constexpr Text kOriginal{"Original", "Original", "Original", "Original", "Originale", "Origineel"};
constexpr Text kEnhanced{"Enhanced", "Mejorado", "Amélioré", "Verbessert", "Migliorata", "Verbeterd"};
constexpr Text kReflections{"Reflections", "Reflejos", "Reflets", "Spiegelungen", "Riflessi", "Weerspiegelingen"};
constexpr Text kFilmFocus{"Film Focus", "Enfoque de cine", "Flou de cinéma", "Filmfokus",
                          "Fuoco da film", "Filmscherpte"};
constexpr Text kHotAir{"Hot Air", "Aire caliente", "Air chaud", "Heiße Luft", "Aria calda", "Hete lucht"};
constexpr Text kRichColours{"Rich Colours", "Colores vivos", "Couleurs vives", "Kräftige Farben",
                            "Colori vivaci", "Rijke kleuren"};
constexpr Text kSunShadows{"Sun Shadows", "Sombras del sol", "Ombres du soleil", "Sonnenschatten",
                           "Ombre del sole", "Zonneschaduwen"};
constexpr Text kLiveAir{"Glowing Mist", "Bruma con luz", "Brume lumineuse", "Leuchtender Nebel",
                        "Nebbia luminosa", "Lichtende nevel"};
constexpr Text kLivingGround{"Living Ground", "Suelo vivo", "Sol vivant", "Lebendiger Boden", "Terreno vivo",
                             "Levende grond"};
constexpr Text kRoundModels{"Rounder Models", "Modelos redondos", "Modèles arrondis", "Rundere Figuren",
                            "Modelli più tondi", "Rondere modellen"};
constexpr Text kDeepLight{"Global Light", "Luz global", "Lumière globale", "Globales Licht", "Luce globale",
                          "Globaal licht"};
constexpr Text kFineSpyro{"Deluxe Spyro", "Spyro de lujo", "Spyro de luxe", "Edler Spyro", "Spyro di lusso",
                          "Luxe Spyro"};
constexpr Text kHdTextures{"HD Textures", "Texturas HD", "Textures HD", "HD-Texturen", "Texture HD", "HD-texturen"};
constexpr Text kCustom{"Custom", "Personalizado", "Personnalisé", "Eigene", "Personalizzata", "Aangepast"};
constexpr Text kSoftParticles{"Soft Particles", "Partículas suaves", "Particules douces", "Weiche Partikel",
                              "Particelle morbide", "Zachte deeltjes"};
constexpr Text kContactShadows{"Contact Shadows", "Sombras de contacto", "Ombres de contact", "Kontaktschatten",
                               "Ombre di contatto", "Contactschaduw"};
constexpr Text kSoftShadows{"Soft Shadows", "Sombras suaves", "Ombres douces", "Weiche Schatten",
                            "Ombre morbide", "Zachte schaduw"};
constexpr Text kSmoothGlow{"Smooth Glow", "Brillo suave", "Lueur douce", "Sanftes Leuchten", "Bagliore morbido",
                           "Zachte gloed"};
constexpr Text kFarView{"See Farther", "Ver más lejos", "Voir plus loin", "Größere Sichtweite", "Vista più lontana",
                        "Verder kijken"};
constexpr Text kRichLight{"Detailed Light", "Luz con relieve", "Lumière en relief", "Plastisches Licht",
                          "Luce in rilievo", "Licht met reliëf"};
constexpr Text kSunRays{"Sun Rays", "Rayos de sol", "Rayons de soleil", "Sonnenstrahlen", "Raggi di sole",
                        "Zonnestralen"};
constexpr Text kBouncedLight{"Bounced Light", "Luz que rebota", "Lumière réfléchie", "Indirektes Licht",
                             "Luce riflessa", "Weerkaatst licht"};
constexpr Text kOn{"On", "Sí", "Oui", "Ein", "Sì", "Aan"};
constexpr Text kOff{"Off", "No", "Non", "Aus", "No", "Uit"};

// The game's font has the letters of Windows-1252, which for these texts are those of Unicode.
std::string to_game_text(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if (byte < 0x80 || i + 1 == text.size()) {
            out += text[i];
        } else {
            out += static_cast<char>((byte & 3) << 6 | (static_cast<unsigned char>(text[++i]) & 0x3F));
        }
    }
    return out;
}

// From small to large.
bool is_before(const Resolution& a, const Resolution& b) {
    return a.width != b.width ? a.width < b.width : a.height < b.height;
}
template <class Value>
bool is_before(const Value& a, const Value& b) { return a < b; }

float distance(const Resolution& a, const Resolution& b) {
    return static_cast<float>(std::abs(a.width - b.width) + std::abs(a.height - b.height));
}
template <class Value>
float distance(const Value& a, const Value& b) {
    return std::abs(static_cast<float>(a) - static_cast<float>(b));
}

// An option that can be any of these values. If it has another, written in the settings file, that
// one is a choice too.
template <class Value>
MenuOption make_option(const OptionsPage& page, std::string text, std::vector<Value> values,
                       const std::function<std::string(const Value&)>& name,
                       std::function<Value(const Settings&)> read,
                       std::function<void(Settings&, const Value&)> write) {
    const Value now = read(page.settings());
    if (std::ranges::find(values, now) == values.end()) values.push_back(now);
    std::ranges::sort(values, [](const Value& a, const Value& b) { return is_before(a, b); });
    MenuOption option;
    option.text = std::move(text);
    for (const Value& value : values) option.choices.push_back(name(value));
    // The nearest, because the player can also give the window any size.
    option.chosen = [&page, values, read] {
        const Value value = read(page.settings());
        const auto nearest =
            std::ranges::min_element(values, {}, [&](const Value& other) { return distance(value, other); });
        return static_cast<int>(nearest - values.begin());
    };
    option.choose = [&page, values, write](int choice) {
        const Value value = values.at(static_cast<std::size_t>(choice));
        page.change([&](Settings& settings) { write(settings, value); });
    };
    return option;
}

struct Shape {
    float value;
    const char* name;
};
constexpr std::array kShapes{Shape{4.0f / 3, "4:3"}, Shape{16.0f / 10, "16:10"}, Shape{16.0f / 9, "16:9"},
                             Shape{64.0f / 27, "21:9"}, Shape{32.0f / 9, "32:9"}};

}  // namespace

std::vector<MenuPage> make_options_pages(const OptionsPage& page, std::string_view language) {
    const auto known = std::ranges::find(kLanguages, language);
    const std::size_t index = known == kLanguages.end() ? 0 : static_cast<std::size_t>(known - kLanguages.begin());
    const auto text = [&](const Text& translations) { return to_game_text(translations[index]); };
    const std::string on = text(kOn), off = text(kOff), normal = text(kNormal);

    // An option of numbers, with a word for one of them.
    const auto numbers = [&](const Text& name, std::vector<int> values, int special, const std::string& word,
                             const std::string& before, auto member) {
        return make_option<int>(
            page, text(name), std::move(values),
            [=](const int& v) { return v == special ? word : before + std::to_string(v); },
            [=](const Settings& s) { return static_cast<int>(s.*member); },
            [=](Settings& s, const int& v) {
                s.*member = static_cast<std::remove_reference_t<decltype(s.*member)>>(v);
            });
    };
    const auto yes_or_no = [&](const Text& name, bool Settings::* member) {
        return make_option<int>(
            page, text(name), {0, 1}, [=](const int& v) { return v != 0 ? on : off; },
            [=](const Settings& s) { return s.*member ? 1 : 0; },
            [=](Settings& s, const int& v) { s.*member = v != 0; });
    };

    MenuPage out;
    out.title = text(kTitle);
    const std::array modes{text(kWindow), text(kBorderless), text(kFullscreen)};
    out.options.push_back(make_option<WindowMode>(
        page, text(kDisplay), {WindowMode::Window, WindowMode::Borderless, WindowMode::Fullscreen},
        [=](const WindowMode& v) { return modes.at(static_cast<std::size_t>(v)); },
        [](const Settings& s) { return s.mode; }, [](Settings& s, const WindowMode& v) { s.mode = v; }));
    out.options.push_back(make_option<Resolution>(
        page, text(kResolution), page.resolutions,
        [](const Resolution& v) { return std::to_string(v.width) + " x " + std::to_string(v.height); },
        [&page](const Settings& s) {
            return s.mode == WindowMode::Window ? s.window : s.screen == Resolution{} ? page.screen : s.screen;
        },
        [&page](Settings& s, const Resolution& v) {
            if (s.mode == WindowMode::Window) {
                s.window = v;
            } else {
                s.screen = v == page.screen ? Resolution{} : v;
            }
        }));

    const auto shape_name = [automatic = text(kAutomatic)](const float& v) -> std::string {
        if (v == 0) return automatic;
        for (const Shape& shape : kShapes) {
            if (std::abs(v - shape.value) < 0.005f) return shape.name;
        }
        return std::to_string(std::lround(v * 100)) + ":100";
    };
    std::vector<float> shapes{0};
    for (const Shape& shape : kShapes) shapes.push_back(shape.value);
    out.options.push_back(make_option<float>(
        page, text(kShape), shapes, shape_name,
        // The file has fewer decimals.
        [](const Settings& s) {
            const auto same = [&](const Shape& shape) { return std::abs(s.shape - shape.value) < 0.005f; };
            const auto found = std::ranges::find_if(kShapes, same);
            return found == kShapes.end() ? s.shape : found->value;
        },
        [](Settings& s, const float& v) { s.shape = v; }));

    out.options.push_back(
        numbers(kFieldOfView, {0, 5, 10, 15, 20, 25, 30}, 0, normal, "+", &Settings::field_of_view));
    // FSR does the same and more, so it is one choice. After 16x there are FSR and the one that makes up pictures.
    constexpr int kBest = 4;
    std::vector<int> ways{1, 2, 3, kBest};
    if (page.has_fsr) ways.insert(ways.end(), {kBest + 1, kBest + 2});
    out.options.push_back(make_option<int>(
        page, text(kAntialiasing), ways,
        [=, generative = text(kGenerative)](const int& v) {
            return v == 1 ? off : v <= kBest ? std::to_string(1 << v) + "x" : v == kBest + 1 ? "FSR" : generative;
        },
        [&page](const Settings& s) {
            return page.has_fsr && s.fsr != FsrMode::Off ? kBest + static_cast<int>(s.fsr) : s.antialiasing;
        },
        [](Settings& s, const int& v) {
            s.fsr = v <= kBest ? FsrMode::Off : static_cast<FsrMode>(v - kBest);
            if (v <= kBest) s.antialiasing = v;
        }));
    if (page.has_fsr) {
        const std::array qualities{text(kNative), text(kQuality), text(kBalanced), text(kPerformance)};
        out.options.push_back(make_option<FsrQuality>(
            page, text(kFsrQuality),
            {FsrQuality::Native, FsrQuality::Quality, FsrQuality::Balanced, FsrQuality::Performance},
            [=](const FsrQuality& v) { return qualities.at(static_cast<std::size_t>(v)); },
            [](const Settings& s) { return s.fsr_quality; },
            [](Settings& s, const FsrQuality& v) { s.fsr_quality = v; }));
    }
    out.options.push_back(yes_or_no(kVsync, &Settings::vsync));

    std::vector<int> limits{30, 60, 75, 90, 120, 144, 165, 180, 240, 360};
    if (std::ranges::find(limits, page.refresh_rate) == limits.end()) limits.push_back(page.refresh_rate);
    limits.push_back(0);
    out.options.push_back(numbers(kLimit, limits, 0, text(kNoLimit), "", &Settings::frame_limit));
    out.options.push_back(yes_or_no(kShowFps, &Settings::show_fps));

    // In percent. Each step is noticed about as much as the others.
    const auto speeds = [&](const Text& name, std::vector<int> values, int Settings::* member) {
        return make_option<int>(
            page, text(name), std::move(values),
            [=](const int& v) { return v == 0 ? off : std::to_string(v) + "%"; },
            [=](const Settings& s) { return s.*member; }, [=](Settings& s, const int& v) { s.*member = v; });
    };
    out.options.push_back(speeds(
        kCameraSpeed, {40, 50, 60, 70, 80, 90, 100, 120, 140, 160, 180, 200, 250, 300},
        &Settings::camera_speed));
    out.options.push_back(speeds(
        kMouse, {0, 20, 30, 40, 50, 60, 70, 80, 90, 100, 120, 140, 160, 180, 200, 250, 300, 400},
        &Settings::mouse_camera));
    const std::array buttons{text(kAutomatic), std::string("GameCube"), std::string("Xbox"),
                             std::string("PlayStation"), std::string("Switch")};
    out.options.push_back(make_option<ShownButtons>(
        page, text(kButtons),
        {ShownButtons::Automatic, ShownButtons::GameCube, ShownButtons::Xbox, ShownButtons::PlayStation,
         ShownButtons::Switch},
        [=](const ShownButtons& v) { return buttons.at(static_cast<std::size_t>(v)); },
        [](const Settings& s) { return s.buttons; }, [](Settings& s, const ShownButtons& v) { s.buttons = v; }));

    const std::array graphics{text(kOriginal), text(kEnhanced), text(kCustom)};
    const auto graphics_page = [&](const Text& title) {
        MenuPage looks;
        looks.title = text(title);
        looks.options.push_back(make_option<Graphics>(
            page, text(kGraphics), {Graphics::Original, Graphics::Enhanced, Graphics::Custom},
            [=](const Graphics& v) { return graphics.at(static_cast<std::size_t>(v)); },
            [](const Settings& s) { return s.graphics; }, [](Settings& s, const Graphics& v) { s.graphics = v; }));
        return looks;
    };
    // They show what there is now. Changing one of them makes it the player's own choice.
    const auto enhancement = [&](const Text& name, bool Enhancements::* member) {
        return make_option<int>(
            page, text(name), {0, 1}, [=](const int& v) { return v != 0 ? on : off; },
            [=](const Settings& s) { return enhancements(s).*member ? 1 : 0; },
            [=](Settings& s, const int& v) {
                s.custom = enhancements(s);
                s.custom.*member = v != 0;
                s.graphics = Graphics::Custom;
            });
    };
    // In one page they would be too close to each other.
    MenuPage light = graphics_page(kLight);
    light.options.push_back(enhancement(kDeepLight, &Enhancements::deep_light));
    light.options.push_back(enhancement(kSunShadows, &Enhancements::sun_shadows));
    light.options.push_back(enhancement(kLiveAir, &Enhancements::live_air));
    light.options.push_back(enhancement(kSunRays, &Enhancements::sun_rays));
    light.options.push_back(enhancement(kRichLight, &Enhancements::rich_light));
    light.options.push_back(enhancement(kReflections, &Enhancements::reflections));
    light.options.push_back(enhancement(kBouncedLight, &Enhancements::bounced_light));
    light.options.push_back(enhancement(kContactShadows, &Enhancements::contact_shadows));
    light.options.push_back(enhancement(kSoftShadows, &Enhancements::soft_shadows));
    light.options.push_back(enhancement(kSmoothGlow, &Enhancements::smooth_glow));
    MenuPage world = graphics_page(kWorld);
    if (page.has_hd_textures) world.options.push_back(enhancement(kHdTextures, &Enhancements::hd_textures));
    world.options.push_back(enhancement(kFineSpyro, &Enhancements::fine_spyro));
    world.options.push_back(enhancement(kRoundModels, &Enhancements::round_models));
    world.options.push_back(enhancement(kLivingGround, &Enhancements::living_ground));
    world.options.push_back(enhancement(kFarView, &Enhancements::far_view));
    world.options.push_back(enhancement(kSoftParticles, &Enhancements::soft_particles));
    world.options.push_back(enhancement(kHotAir, &Enhancements::hot_air));
    world.options.push_back(enhancement(kFilmFocus, &Enhancements::film_focus));
    world.options.push_back(enhancement(kRichColours, &Enhancements::rich_colours));
    return {std::move(out), std::move(light), std::move(world)};
}

}  // namespace purple
