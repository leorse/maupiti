// Maupiti Island — squelette du moteur (étape 5).
//
//   maupiti [--data DIR] [--originals DIR2]    joue ; DIR (défaut : data) = données du jeu, extraites au premier
//                                              lancement des fichiers d'origine trouvés dans DIR2 (défaut : DIR,
//                                              originals, puis originals à côté de l'exe) ; --pack = ancien nom de --data
//   maupiti --extract                          prépare les données si besoin et quitte
//   maupiti --data DIR --screenshot N F.bmp    rend le lieu N (palette A) dans un BMP et quitte
//   maupiti --data DIR --dump-indices DIR2     écrit les images décodées (tests de non-régression)
//   maupiti --data DIR --say N [--speaker C]   joue la voix du texte N (personnage C) et quitte
//   maupiti --voix originales|ameliorees       voix de synthèse de l'Atari ou voix enregistrées (F9 : en changer)
//   maupiti --test                             ouvre aussi la fenêtre de test (F9) ; avec --lieu N (1-30),
//                                              --heure [31-|1-]HH:MM et --interroger P (0-8, ordre du menu), la partie
//                                              commence là. Avec --screenshot partie : captures de contrôle
//   maupiti --data DIR --viewer                visionneuse seule (sans écran titre ni nouvelle partie)
//
// Touches : ←/→ lieu, 1/2/3 palette A/B/C, ↑/↓ texte, S sprites (1er état/dernier état/tous/aucun),
//           A proportions 4:3 / pixels carrés, T écran titre,
//           V voix oui/non, R rejouer la réplique, PgPréc/PgSuiv ±10 textes,
//           Tab/Maj+Tab voix suivante/précédente, E style d'intonation, Espace jouer,
//           H barre d'outils (cliquable : texte, voix, style, JOUER),
//           F9 fenêtre de test, F10 zones cliquables (en partie),
//           F11 ou Alt+Entrée plein écran, Échap quitter.
#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "atari_sound.hpp"
#include "crash_log.hpp"
#include "debug.hpp"
#include "disk_screen.hpp"
#include "extract.hpp"
#include "audio.hpp"
#include "jukebox.hpp"
#include "media.hpp"
#include "media_check.hpp"
#include "mode_choice.hpp"
#include "game.hpp"
#include "intro.hpp"
#include "pack.hpp"
#include "prints.hpp"
#include "screen.hpp"
#include "game_check.hpp"
#include "ui.hpp"
#include "version.hpp"

using namespace maupiti;
namespace fs = std::filesystem;

namespace {

struct ViewState {
    int room = 0;
    int lighting = 0;      // palette du lieu : 0 = A (vérifiée), 1 = B (sombre), 2 = C (chaude)
    int text = 35;         // premier texte « parlant »
    int sprites = 1;       // 0 aucun, 1 premier état, 2 dernier état, 3 tous (débogage)
    bool title = false;
    bool aspect = true;    // pixels 1:1,2 comme sur un moniteur 4:3
    bool voice = true;     // lit la réplique du texte affiché (POC synthèse vocale)
    bool toolbar = true;   // barre d'outils voix
    int voice_idx = 0;     // voix choisie (variantes de pack/voices)
    int style_idx = 0;     // style d'intonation choisi
    // Partie en cours (panneau de droite et zone de texte, comme la logique d'origine)
    bool game = false;
    GameTime time;
    int fatigue = 79;      // forme 0..99
    int lamp_text = 35;    // lampe : personnages présents, ou « Vous êtes SEUL »
    int zone_text = -1;    // texte de la zone du bas (-1 : vide)
    bool anims = true;     // animations des lieux (entrée 3 des archives Atari)
    int anim_tick = 0;     // image courante des animations
};

template <class T> int index_of(const std::vector<T>& v, const T& x) {
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i] == x) return static_cast<int>(i);
    return -1;
}

// Une banque de sprites contient, pour chaque emplacement, plusieurs états
// (porte ouverte / fermée…). En attendant la logique du jeu (étape 6), la
// visionneuse montre le premier ou le dernier état de chaque emplacement.
// Les images en (0,0) sont des icônes, pas des éléments du décor.
bool sprite_selected(const std::vector<Image>& bank, size_t k, int mode) {
    if (mode == 3) return true;
    if (mode == 0) return false;
    const Image& s = bank[k];
    if (s.x == 0 && s.y == 0) return false;
    auto same = [&](size_t j) {
        return bank[j].x == s.x && bank[j].y == s.y && bank[j].width == s.width && bank[j].height == s.height;
    };
    if (mode == 1) {
        for (size_t j = 0; j < k; ++j)
            if (same(j)) return false;
    } else {
        for (size_t j = k + 1; j < bank.size(); ++j)
            if (same(j)) return false;
    }
    return true;
}

const Palette& room_palette(const Room& r, int lighting) {
    if (lighting == 1) return r.pal_b;
    if (lighting == 2) return *r.image.palette;
    return r.pal_a;
}

// Panneau de droite, relevé sur la logique d'origine (oracle, service 9 : texte, couleur, largeur, x, y) :
// chaque texte est dessiné en noir décalé d'un pixel, puis en couleur 15.
void panel_text(Screen& scr, const Pack& pack, int text, int x, int y, int w, bool centered, const Palette& pal) {
    if (text < 0 || text >= static_cast<int>(pack.texts().size())) return;
    const auto& g = pack.texts()[text];
    scr.text_box(pack.font8(), g, x + 1, y + 1, w, centered, st_to_argb(pal[0]));
    scr.text_box(pack.font8(), g, x, y + 1, w, centered, st_to_argb(pal[0]));
    scr.text_box(pack.font8(), g, x, y, w, centered, st_to_argb(pal[15]));
}

void draw_panel(Screen& scr, const Pack& pack, const ViewState& v, const Palette& pal) {
    panel_text(scr, pack, v.lamp_text, 276, 50, 30, true, pal);                         // lampe
    panel_text(scr, pack, 36 + std::clamp(v.fatigue, 0, 99) / 20, 265, 110, 50, true, pal);  // forme
    // heure : AM/PM (textes 140/141) et date (228 = 31.01, 229 = 01.02)
    const int h24 = v.time.hour();
    panel_text(scr, pack, h24 < 12 ? 140 : 141, 270, 164, 20, false, pal);
    panel_text(scr, pack, v.time.day() == 0 ? 228 : 229, 286, 164, 30, false, pal);
    // aiguilles (centre 290,141 ; grande 12 px, petite 9 px ; ombre noire décalée)
    const double kPi = 3.14159265358979;
    const double minutes = v.time.minute();
    const double am = (minutes / 60.0) * 2 * kPi, ah = ((h24 % 12) + minutes / 60.0) / 12.0 * 2 * kPi;
    const int cx = 290, cy = 141;
    const int mx = cx + static_cast<int>(std::lround(12 * std::sin(am))), my = cy - static_cast<int>(std::lround(12 * std::cos(am)));
    const int hx = cx + static_cast<int>(std::lround(9 * std::sin(ah))), hy = cy - static_cast<int>(std::lround(9 * std::cos(ah)));
    scr.line(cx + 1, cy + 1, mx + 1, my + 1, st_to_argb(pal[0]));
    scr.line(cx + 1, cy + 1, hx + 1, hy + 1, st_to_argb(pal[0]));
    scr.line(cx, cy, mx, my, st_to_argb(pal[15]));
    scr.line(cx, cy, hx, hy, st_to_argb(pal[15]));
}

// Nouvelle partie (démarrage simplifié, sans la logique).
// Écran relevé sur l'oracle juste après le service 40 : cabine, portes fermées, lampe « Vous êtes SEUL »,
// forme, 31.01 10 h AM, et dans la zone du bas le texte 478 « Ça sent le roussi... ».
void start_game(ViewState& v, const Pack& pack) {
    const GameState& st = pack.start_state();
    if (const int room = pack.room_for_resource(st.room - 1); room >= 0) v.room = room;
    v.time = st.time();
    v.fatigue = st.energy;
    v.title = false;
    v.game = true;
    v.lighting = 0;
    v.sprites = 2;            // dernier état des emplacements : portes fermées (capture Atari)
    v.lamp_text = 35;
    v.zone_text = 478;
    v.text = 35;
}

void compose(Screen& scr, const Pack& pack, const ViewState& v) {
    scr.clear();
    if (v.title) {
        scr.draw(pack.title(), *pack.title().palette);
        return;
    }
    const Room& r = pack.rooms()[v.room];
    const Palette& pal = room_palette(r, v.lighting);
    scr.draw(r.image, pal);
    if (v.anims)
        for (const auto& a : r.anims) scr.draw(a[static_cast<size_t>(v.anim_tick) % a.size()], pal);
    // Les sprites utilisent eux aussi la palette du lieu (une seule palette à l'écran sur Atari).
    for (size_t k = 0; k < r.sprites.size(); ++k)
        if (sprite_selected(r.sprites, k, v.sprites)) scr.draw(r.sprites[k], pal);
    // Sur Atari, tout l'écran utilise la palette du décor (cadre compris).
    for (const auto& part : pack.frame()) scr.draw(part, pal);
    scr.draw(pack.menubar(), pal);
    // zone de texte sous le décor
    scr.fill(6, 179, 255, 21, st_to_argb(pal[0]));
    if (v.game) {
        draw_panel(scr, pack, v, pal);
        if (v.zone_text >= 0 && v.zone_text < static_cast<int>(pack.texts().size()))
            scr.text_box(pack.font8(), pack.texts()[v.zone_text], 4, 179, 258, true, st_to_argb(pal[15]));
        return;
    }
    if (v.text >= 0 && v.text < static_cast<int>(pack.texts().size()))
        scr.text(pack.font8(), pack.texts()[v.text], 8, 181, st_to_argb(pal[15]), 250);
}

// --textes : textes du jeu (disquettes Atari) en JSON, pour les outils de voix (tools/tts)
int dump_texts(const Pack& pack, const fs::path& out) {
    if (out.has_parent_path()) fs::create_directories(out.parent_path());
    std::ofstream f(out, std::ios::binary);
    f << "[";
    for (size_t k = 0; k < pack.texts().size(); ++k) {
        f << (k ? ",\n" : "\n") << " {\"id\": " << k << ", \"text\": \"";
        for (const char c : utf8_from_glyphs(pack.texts()[k])) {
            if (c == '\n') f << "\\n";
            else if (c == '"' || c == '\\') f << '\\' << c;
            else f << c;
        }
        f << "\"}";
    }
    f << "\n]\n";
    if (!f) throw std::runtime_error(out.string() + " : écriture impossible");
    std::printf("%zu textes dans %s\n", pack.texts().size(), out.string().c_str());
    return 0;
}

constexpr const char* kEditionFile = "sauvegardes/voix.txt";   // dernier choix de l'écran de lancement
constexpr const char* kTestSave = "sauvegardes/essai.mau";   // mode de test : la vraie sauvegarde n'est pas touchée

// Début de partie demandé en ligne de commande (--lieu, --heure, --interroger)
struct TestStart {
    int room = 0, person = -1;
    std::optional<GameTime> time;
    bool wanted() const { return room > 0 || person >= 0 || time; }
    void apply(Game& game, const Pack& pack) const {
        if (!wanted()) return;
        game.save_file = kTestSave;
        const GameState& st = pack.start_state();
        GameState s = DebugPanel(pack).travel(st, room > 0 ? room : st.room, time.value_or(st.time()));
        if (person >= 0) {
            s.unlock_interrogations();
            game.summons = {{s.half_hour, person, s.room}};
            game.interrogate = person;
        }
        game.from = s;
    }
    static GameTime parse(const std::string& t) {       // [31-|1-]HH:MM
        const auto dash = t.find('-');
        const int day = dash == std::string::npos || t.substr(0, dash) == "31" ? 0 : 1;
        int h = 0, m = 0;
        if (std::sscanf(t.c_str() + (dash == std::string::npos ? 0 : dash + 1), "%d:%d", &h, &m) < 1 || h < 0 || h > 23 ||
            m < 0 || m > 59)
            throw std::runtime_error("heure illisible : " + t + " (exemples : 14:30, 1-09:05)");
        const GameTime g{day * 48 + h * 2 + m / 30, m % 30 / 5};
        if (g.half_hour < GameTime::kFirst || g.half_hour > GameTime::kLast)
            throw std::runtime_error("heure hors de la partie (du 31 à 10:00 au 1er à 22:55) : " + t);
        return g;
    }
};

int dump_indices(const Pack& pack, const fs::path& out) {
    fs::create_directories(out);
    auto write = [&](const fs::path& p, const Image& img) {
        std::ofstream f(p, std::ios::binary);
        const uint16_t hdr[4] = {static_cast<uint16_t>(img.width), static_cast<uint16_t>(img.height),
                                 static_cast<uint16_t>(img.x), static_cast<uint16_t>(img.y)};
        f.write(reinterpret_cast<const char*>(hdr), sizeof hdr);
        f.write(reinterpret_cast<const char*>(img.pixels.data()), static_cast<std::streamsize>(img.pixels.size()));
    };
    int n = 0;
    for (const auto& r : pack.rooms()) {
        char name[64];
        std::snprintf(name, sizeof name, "room_%02d.idx", r.id);
        write(out / name, r.image);
        ++n;
        for (size_t k = 0; k < r.sprites.size(); ++k) {
            std::snprintf(name, sizeof name, "room_%02d_sprite_%03zu.idx", r.id, k);
            write(out / name, r.sprites[k]);
            ++n;
        }
    }
    std::printf("%d images écrites dans %s\n", n, out.string().c_str());
    return 0;
}

}  // namespace

// Réplique k (à partir de 0) dite par la synthèse vocale de l'original
bool play_original(Audio& audio, const PhoneticScript& script, int k, int pitch) {
    SynthVoice voice;
    script.read(k + 1, pitch, 0, &voice);
    return audio.play(voice.wave(audio.rate()));
}

// Voix générées (versionnées dans le dépôt, dossier « voix/ » à côté du lancement) ; à défaut, dans le paquet.
fs::path g_pack_dir = "data";
fs::path voices_dir() { return fs::exists("voix/personnages") ? fs::path("voix/personnages") : g_pack_dir / "voice_chars"; }
fs::path speakers_file() { return fs::exists("voix/speakers.txt") ? fs::path("voix/speakers.txt") : g_pack_dir / "speakers.txt"; }
fs::path missing_voice() {
    // Audio::play essaie aussi l'autre extension (.ogg <-> .wav)
    return fs::exists("voix/voix manquante.ogg") || fs::exists("voix/voix manquante.wav")
               ? fs::path("voix/voix manquante.ogg") : g_pack_dir / "voix manquante.ogg";
}

int main(int argc, char** argv) {
    maupiti::install_crash_log();
    fs::path pack_dir = "data", originals_dir;
    bool extract_only = false, interactive = true;   // interactive : fenêtre de jeu (sinon outil en ligne de commande)
    int shot_room = -1;
    fs::path shot_file, dump_dir, texts_file;
    int say = -1, say_speaker = -1;
    bool original_voices = false, voices_given = false;     // --voix : pas d'écran de choix
    bool viewer_only = false, test_mode = false;
    TestStart test_start;
    fs::path save_file;                                 // --partie : autre fichier de sauvegarde
    std::string son_what;                       // --son : rendu WAV de la musique Atari (contrôle)
    fs::path son_out;
    double son_seconds = 30;   // --viewer : visionneuse seule, sans écran titre ni nouvelle partie
    size_t shot_variant = 0;   // variante de voix affichée dans la barre de la capture
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if ((a == "--data" || a == "--pack") && i + 1 < argc) pack_dir = argv[++i];
        else if (a == "--originals" && i + 1 < argc) originals_dir = argv[++i];
        else if (a == "--extract") extract_only = true;
        else if (a == "--anims" || a.starts_with("--controle-")) interactive = false;   // traités plus bas
        else if (a == "--screenshot" && i + 2 < argc) {
            const std::string what = argv[++i];        // n° de lieu, « title » ou « start » (nouvelle partie)
            shot_room = what == "title" ? -2 : what == "start" ? -3 : what == "musiques" ? -4
                      : what == "bruitages" ? -5
                      : what.rfind("page", 0) == 0 ? -10 - std::stoi(what.substr(4))   // page4 ... page8
                      : what == "choix" ? -19         // écran de choix des voix
                      : what == "partie" ? -6                                          // logique d'origine
                      : what == "intro" ? -7          // générique : une image par instant de MAUPITI_INTRO_MS (ms)
                      : std::stoi(what);
            shot_file = argv[++i];
        }
        else if (a == "--dump-indices" && i + 1 < argc) dump_dir = argv[++i];
        else if (a == "--textes" && i + 1 < argc) { texts_file = argv[++i]; interactive = false; }
        else if (a == "--say" && i + 1 < argc) say = std::stoi(argv[++i]);
        else if (a == "--speaker" && i + 1 < argc) say_speaker = std::stoi(argv[++i]);
        else if (a == "--voix" && i + 1 < argc) {
            const std::string which = argv[++i];
            if (which != "originales" && which != "ameliorees") {
                std::fprintf(stderr, "--voix : originales ou ameliorees\n");
                return 1;
            }
            original_voices = which == "originales";
            voices_given = true;
        }
        else if (a == "--viewer") viewer_only = true;
        else if (a == "--test") test_mode = true;
        else if (a == "--noter") PrintBook::record = true;
        else if ((a == "--lieu" || a == "--interroger") && i + 1 < argc) {
            const int n = std::atoi(argv[++i]);
            const bool room = a == "--lieu";
            if (room ? n < 1 || n > 30 || n == 18 || n == 23 : n < 0 || n > 8) {
                std::fprintf(stderr, "%s : valeur hors limites\n", a.c_str());
                return 1;
            }
            (room ? test_start.room : test_start.person) = n;
        }
        else if (a == "--heure" && i + 1 < argc) {
            try { test_start.time = TestStart::parse(argv[++i]); }
            catch (const std::exception& ex) { std::fprintf(stderr, "%s\n", ex.what()); return 1; }
        }
        else if (a == "--son" && i + 2 < argc) {        // --son titre|N|bN fichier.wav [secondes]
            son_what = argv[++i];
            son_out = argv[++i];
            if (i + 1 < argc && argv[i + 1][0] != '-') son_seconds = std::stod(argv[++i]);
        }
        else if (a == "--partie" && i + 1 < argc) save_file = argv[++i];
        else if (a == "--variant" && i + 1 < argc) shot_variant = std::stoi(argv[++i]);
    }
    g_pack_dir = pack_dir;
    GameWindow window;                                  // déjà ouverte si les disquettes manquaient
    if (extract_only || shot_room != -1 || !dump_dir.empty() || say >= 0 || !son_what.empty()) interactive = false;
    try {
        std::vector<fs::path> sources{originals_dir, pack_dir};
        if (originals_dir.empty()) {
            sources = {pack_dir, "originals"};
            if (char* base = SDL_GetBasePath()) {
                const fs::path beside = fs::path(base) / "originals";
                if (beside != fs::absolute("originals")) sources.push_back(beside);
                SDL_free(base);
            }
        }
        bool extracted = false;
        try {
            extracted = ensure_data(pack_dir, sources);
        } catch (const maupiti::MissingDisks& ex) {
            const fs::path place = pack_dir / "maupiti";
            const auto name = place.generic_u8string();
            const std::string ask = "Les disquettes Atari originales du jeu sont nécessaires.\nPlacez-les dans le répertoire \"" +
                                    std::string(name.begin(), name.end()) + "\".";
            auto message = [&](const maupiti::MissingDisks& missing) {
                return missing.other_format ? ask + "\nSeules les images .STX sont acceptées, telles quelles ou dans un zip." : ask;
            };
            const std::string msg = message(ex);
            std::fprintf(stderr, "%s\n\n%s\n", msg.c_str(), ex.what());
            if (!interactive) return 1;
            std::error_code ec;
            fs::create_directories(place, ec);              // le répertoire annoncé existe, il n'y a plus qu'à le remplir
            window = wait_for_disks(msg, [&](std::string& text) {
                try { ensure_data(pack_dir, sources); return true; }
                catch (const maupiti::MissingDisks& missing) { text = message(missing); return false; }
            });
            if (!window.win) return 0;                             // fenêtre fermée par le joueur
        }
        if (extract_only) {
            std::printf("%s : %s\n", pack_dir.string().c_str(), extracted ? "données extraites" : "données déjà présentes");
            return 0;
        }
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Erreur : %s\n", ex.what());
        maupiti::crash_note(std::string("erreur : ") + ex.what());
        // lancé par double-clic, l'exe n'a pas de console : le dire dans une fenêtre
        if (interactive) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, maupiti::kWindowTitle, ex.what(), nullptr);
        return 1;
    }
    if (!son_what.empty()) return render_atari_wav(pack_dir / "atari", son_what, son_out, son_seconds);
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--anims") {             // diagnostic : animations chargées par lieu
            const Pack pk(pack_dir);
            for (size_t r = 0; r < pk.rooms().size(); ++r) {
                std::printf("lieu %zu (archive %d) :", r + 1, pk.rooms()[r].atari_archive);
                for (const auto& a : pk.rooms()[r].anims)
                    std::printf(" [%dx%d en %d,%d, %zu images]", a[0].width, a[0].height, a[0].x, a[0].y, a.size());
                std::printf("\n   sprites :");
                for (const auto& sp : pk.rooms()[r].sprites) std::printf(" %dx%d@%d,%d", sp.width, sp.height, sp.x, sp.y);
                std::printf("\n");
            }
            return 0;
        }
    try {
        const Pack pack(pack_dir);
        if (!dump_dir.empty()) return dump_indices(pack, dump_dir);
        if (!texts_file.empty()) return dump_texts(pack, texts_file);
        for (int i = 1; i + 1 < argc; ++i)
            if (const std::string what = argv[i]; what.starts_with("--controle-")) {     // P/N : partie P (à partir de 0) sur N
                int part = 0, parts = 1;
                std::sscanf(argv[i + 1], "%d/%d", &part, &parts);
                parts = std::max(1, parts);
                PrintBook::file = "engine/controles/empreintes.txt";
                if (what == "--controle-sons") return check_sounds(pack_dir / "atari", part, parts) ? 1 : 0;
                if (what == "--controle-transitions") return check_effects(pack_dir / "atari", part, parts) ? 1 : 0;
                if (what == "--controle-voix") return check_voices(pack_dir / "atari", part, parts) ? 1 : 0;
                if (what == "--controle-visages") return check_faces(pack_dir / "atari", part, parts) ? 1 : 0;
                if (what == "--controle-decors") return check_decors(pack, pack_dir, part, parts) ? 1 : 0;
                return (what == "--controle-trajets" ? check_travel(pack, pack_dir, part, parts)
                        : what == "--controle-temps" ? check_clock(pack, pack_dir, part, parts)
                        : what == "--controle-interrogatoires" ? check_talks(pack, pack_dir, part, parts)
                        : what == "--controle-lieux" ? check_scenes(pack, pack_dir, part, parts)
                        : what == "--controle-menus" ? check_menus(pack, pack_dir, part, parts)
                        : what == "--controle-fins" ? check_ends(pack, pack_dir, part, parts)
                        : what == "--controle-filatures" ? check_tails(pack, pack_dir, part, parts)
                                                     : check_actions(pack, pack_dir, part, parts, 60, what == "--controle-actions-ciblees")) ? 1 : 0;
            }
        Screen scr;
        ViewState v;
        if (shot_room == -6) {                              // partie : écran dessiné par la logique d'origine
            Game game(pack, pack_dir, nullptr);
            if (!save_file.empty()) game.save_file = save_file;
            if (const char* acc = std::getenv("MAUPITI_ACCEL")) game.time_scale = std::max(1, std::atoi(acc));
            if (const char* seed = std::getenv("MAUPITI_HASARD")) game.host().seed(static_cast<uint32_t>(std::atoi(seed)));
            test_start.apply(game, pack);
            if (!game.start()) throw std::runtime_error(game.error());
            auto settle = [&] { for (int k = 0; k < 1000 && game.in_transition(); ++k) game.update(20); };   // fin des transitions
            for (int k = 0; k < 40; ++k) game.update(50);
            settle();
            if (const char* money = std::getenv("MAUPITI_ARGENT")) {
                GameState s = game.live();
                s.money = static_cast<int16_t>(std::atoi(money));
                game.set_live(s);
            }
            if (const char* zones = std::getenv("MAUPITI_ZONES")) {     // changements de décor déjà faits : "59;…"
                GameState s = game.live();
                std::istringstream list(zones);
                for (std::string z; std::getline(list, z, ';');)
                    if (const size_t k = static_cast<size_t>(std::atoi(z.c_str())); k < s.zone_on.size()) s.zone_on[k] = 1;
                game.set_live(s);
            }
            // clics simulés : MAUPITI_CLICKS="x,y[,bouton];..." ; une capture par clic (fichier_1.bmp, …)
            if (const char* clicks = std::getenv("MAUPITI_CLICKS")) {
                std::string list = clicks;
                int k = 0;
                for (size_t pos = 0; pos < list.size();) {
                    const size_t end = std::min(list.find(';', pos), list.size());
                    int x = 0, y = 0, b = 1;
                    std::sscanf(list.substr(pos, end - pos).c_str(), "%d,%d,%d", &x, &y, &b);
                    if (x >= 0) { game.mouse(x, y); game.click(x, y, b); }      // x négatif : attendre
                    const char* ms = std::getenv("MAUPITI_CLICK_MS");
                    for (int t = 0; t < (ms ? std::atoi(ms) : 2000) / 50; ++t) game.update(50);
                    game.render(scr);
                    fs::path f = shot_file;
                    f.replace_filename(shot_file.stem().string() + "_" + std::to_string(++k) + ".bmp");
                    scr.save_bmp(f);
                    pos = end + 1;
                }
            }
            if (const char* secs = std::getenv("MAUPITI_ATTENTE")) {   // temps de jeu écoulé pendant N s réelles
                const int n = std::atoi(secs);
                for (int t = 0; t <= n; ++t) {
                    if (t % 10 == 0) {
                        if (std::getenv("MAUPITI_CAPTURES")) {      // une capture toutes les 10 s
                            game.render(scr);
                            fs::path f = shot_file;
                            f.replace_filename(shot_file.stem().string() + "_t" + std::to_string(t) + ".bmp");
                            scr.save_bmp(f);
                        }
                        const auto st = game.state();
                        if (std::getenv("MAUPITI_DEBUG"))
                            std::printf("    bloqué %d\n", game.blocked() ? 1 : 0);
                        std::printf("%3d s réelles : lieu %d, %s, forme %d\n", t, st[0],
                                    GameTime{st[1], st[2]}.str().c_str(), st[3]);
                    }
                    for (int k = 0; k < 20; ++k) game.update(50);
                }
            }
            settle();
            game.render(scr);
            if (test_mode) {                                // les quatre onglets de la fenêtre de test
                DebugPanel panel(pack);
                panel.show_zones = true;
                game.original_voice = original_voices;
                if (test_start.person >= 0) panel.select_person(test_start.person);
                Screen ps(DebugPanel::kWidth, DebugPanel::kHeight);
                for (int t = 0; t < 4; ++t) {
                    panel.select(static_cast<DebugPanel::Tab>(t));
                    panel.draw(ps, &game);
                    fs::path f = shot_file;
                    f.replace_filename(shot_file.stem().string() + "_test" + std::to_string(t + 1) + ".bmp");
                    ps.save_bmp(f);
                }
                panel.overlay(scr, game);
            }
            scr.save_bmp(shot_file);
            for (const auto& [svc, cnt] : game.unknown_services) std::printf("service %d non écrit : %d appels\n", svc, cnt);
            return 0;
        }
        if (shot_room <= -14 && shot_room >= -18) {         // pages du navigateur de médias (F4-F8)
            if (SDL_Init(0) != 0) throw std::runtime_error(SDL_GetError());
            AtariMusic music(pack_dir / "atari", pack);
            MediaBrowser mb(pack, pack_dir / "atari", music);
            mb.draw(scr, pack.font8(), -10 - shot_room - 1);
            scr.save_bmp(shot_file);
            SDL_Quit();
            return 0;
        }
        if (shot_room == -4 || shot_room == -5) {         // pages du juke-box
            if (SDL_Init(0) != 0) throw std::runtime_error(SDL_GetError());
            AtariMusic music(pack_dir / "atari", pack);
            Jukebox jb(music);
            jb.draw(scr, pack.font8(), shot_room == -4 ? 1 : 2);
            scr.save_bmp(shot_file);
            SDL_Quit();
            return 0;
        }
        if (shot_room == -7) {                            // générique Atari à des instants donnés
            Intro intro(pack, pack_dir / "atari");
            if (!intro.ok()) throw std::runtime_error("générique Atari illisible");
            AtariSound snd(pack_dir / "atari");      // pilote son hors ligne : le générique suit la partition
            bool snd_on = false;
            if (snd.ok()) {
                intro.start_music = [&snd, &snd_on]() { snd.title(); snd_on = true; };
                intro.score_position = [&snd]() { return snd.score_position(); };
            }
            std::vector<int16_t> pcm(441);
            const char* env = std::getenv("MAUPITI_INTRO_MS");
            std::stringstream ss(env ? env : "1000;5000;10000;20000;30000");
            std::string item;
            uint32_t t = 0;
            int n = 0;
            const fs::path base = fs::path(shot_file).replace_extension();
            while (std::getline(ss, item, ';')) {
                const uint32_t at = static_cast<uint32_t>(std::stoul(item));
                for (; t + 10 <= at; t += 10) {
                    if (snd_on) snd.render(pcm.data(), 441, 44100);     // 10 ms de son
                    intro.update(10);
                }
                intro.render(scr);
                scr.save_bmp(base.string() + "_" + std::to_string(++n) + ".bmp");
                std::fprintf(stderr, "générique %u ms%s\n", at, intro.done() ? " (fin du script)" : "");
            }
            return 0;
        }
        if (shot_room == -19) {
            ModeChoice choice(pack, nullptr, ModeChoice::last(kEditionFile));
            for (int k = 0; k < 40; ++k) choice.update(100);
            choice.render(scr);
            scr.save_bmp(shot_file);
            return 0;
        }
        if (shot_room == -2 || shot_room == -3) {
            if (shot_room == -2) v.title = true;
            else start_game(v, pack);
            compose(scr, pack, v);
            scr.save_bmp(shot_file);
            return 0;
        }
        if (shot_room >= 0) {
            v.room = shot_room;
            compose(scr, pack, v);
            if (const auto vars = load_voice_variants(pack_dir); !vars.empty()) {
                const auto& vv = vars[std::min<size_t>(shot_variant, vars.size() - 1)];
                Toolbar tb;
                tb.draw(scr, pack.font8(), 1379, vv.voice, vv.style);
            }
            scr.save_bmp(shot_file);
            return 0;
        }

        if (say >= 0) {
            if (SDL_Init(0) != 0) throw std::runtime_error(SDL_GetError());
            Audio audio;
            char name[16];
            std::snprintf(name, sizeof name, "%04d.wav", say);
            // voix d'un personnage (--speaker C, défaut : le premier qui peut la dire), sinon ancienne voix, sinon secours
            bool ok = false;
            if (original_voices && say >= 1138 && say <= 1587) {
                ok = play_original(audio, PhoneticScript(pack_dir / "atari"), say - 1138, kVoicePitch[static_cast<size_t>(std::clamp(say_speaker, 0, 8))]);
            } else if (say >= 1138 && say <= 1587 && fs::exists(voices_dir())) {
                static const char* names[9] = {"maguy", "sue", "anita", "bruce", "roy", "chris", "bob", "anton", "juste"};
                int c = say_speaker;
                if (c < 0) {
                    std::ifstream f(speakers_file());
                    std::string line;
                    while (std::getline(f, line))
                        if (std::stoi(line.substr(0, line.find(';'))) == say - 1138) {
                            c = std::stoi(line.substr(line.find(';') + 1));
                            break;
                        }
                }
                if (c >= 0 && c < 9) {
                    char cn[16];
                    std::snprintf(cn, sizeof cn, "%03d.ogg", say - 1138);
                    ok = audio.play(voices_dir() / (std::to_string(c) + "_" + names[c]) / cn);
                }
                if (!ok) ok = audio.play(missing_voice());
            } else {
                ok = audio.play(pack_dir / "voice" / name);
            }
            if (!ok) throw std::runtime_error("pas de voix pour ce texte");
            while (audio.playing()) SDL_Delay(50);
            SDL_Delay(300);
            SDL_Quit();
            return 0;
        }
        if (SDL_Init(SDL_INIT_VIDEO) != 0) throw std::runtime_error(SDL_GetError());
        if (!window.win) window = open_game_window();
        const auto [win, ren] = window;
        // Mise à l'échelle en deux temps : agrandissement entier sans lissage (pixels nets),
        // puis étirement 4:3 avec lissage léger (évite des lignes de hauteurs inégales).
        constexpr int kPre = 5;
        SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kScreenW, kScreenH);
        SDL_Texture* big = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                             kScreenW * kPre, kScreenH * kPre);
        if (!tex || !big) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest);
        SDL_SetTextureScaleMode(big, SDL_ScaleModeLinear);

        Audio audio;
        // musique et bruitages Atari : pilote d'origine (pack/atari), sortie audio séparée des voix
        AtariMusic music(pack_dir / "atari", pack);
        if (!music.ok()) std::fprintf(stderr, "Son Atari indisponible : %s\n", music.error().c_str());
        Jukebox jukebox(music);
        MediaBrowser media(pack, pack_dir / "atari", music);
        int page = 0;   // 0 lieux (visionneuse), 1 musiques, 2 bruitages, 3 sons, 4 sprites, 5 personnages, 6 objets, 7 documents
        // Variantes de voix (tools/tts/variants.py) : voix dans l'ordre, et pour chaque voix
        // ses propres styles (ils dépendent du moteur de synthèse).
        const auto variants = load_voice_variants(pack_dir);
        std::vector<std::string> voice_names;
        for (const auto& vv : variants)
            if (index_of(voice_names, vv.voice) < 0) voice_names.push_back(vv.voice);
        auto styles_of = [&](int voice_idx) {
            std::vector<const VoiceVariant*> out;
            for (const auto& vv : variants)
                if (vv.voice == voice_names[voice_idx]) out.push_back(&vv);
            return out;
        };
        auto current = [&]() -> const VoiceVariant* {
            if (voice_names.empty()) return nullptr;
            const auto s = styles_of(v.voice_idx);
            return s[std::min<size_t>(v.style_idx, s.size() - 1)];
        };
        // Voix des personnages (tools/tts/generate_characters.py) : pack/speakers.txt donne, pour chaque
        // réplique (texte 1138 + k), les personnages qui peuvent la dire ; un fichier par couple dans
        // voix/personnages/<n>_<nom>/<k>.ogg (ou .wav). Sans fichier : son de secours « voix manquante ».
        static const char* kNames[9] = {"Maguy", "Sue", "Anita", "Bruce", "Roy", "Chris", "Bob", "Anton", "Juste"};
        std::map<int, std::vector<int>> who;
        {
            std::ifstream f(speakers_file());
            std::string line;
            while (std::getline(f, line)) {
                const auto semi = line.find(';');
                if (semi == std::string::npos) continue;
                std::vector<int> cs;
                std::istringstream ss(line.substr(semi + 1));
                std::string tok;
                while (std::getline(ss, tok, ',')) cs.push_back(std::stoi(tok));
                who[std::stoi(line.substr(0, semi))] = cs;
            }
        }
        bool chars_mode = !who.empty() && fs::exists(voices_dir());
        int speaker_pos = 0, last_text = -1;
        auto speakers_of = [&](int text) -> const std::vector<int>* {
            auto it = who.find(text - 1138);
            return (text >= 1138 && it != who.end()) ? &it->second : nullptr;
        };
        auto char_voice = [&](int text) -> fs::path {      // fichier du personnage choisi pour ce texte
            const auto* sp = speakers_of(text);
            if (!sp || sp->empty()) return {};
            const int c = (*sp)[std::min<size_t>(speaker_pos, sp->size() - 1)];
            std::string dir = std::to_string(c) + "_" + kNames[c];
            for (auto& ch : dir) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            char name[16];
            std::snprintf(name, sizeof name, "%03d.ogg", text - 1138);
            return voices_dir() / dir / name;
        };
        if (chars_mode) v.text = 1138;
        else if (!variants.empty()) v.text = 1379;   // textes de démonstration du POC
        auto speak = [&](int text) {
            if (chars_mode) {
                if (text < 1138 || text > 1587) return false;     // interface, narrateur... : muet
                const fs::path f = char_voice(text);
                if (!f.empty() && audio.play(f)) return true;
                return audio.play(missing_voice());
            }
            char name[16];
            std::snprintf(name, sizeof name, "%04d.wav", text);
            bool ok = current() ? audio.play(pack_dir / "voices" / current()->dir / name)
                                : audio.play(pack_dir / "voice" / name);
            // réplique parlée (textes 1138-1587) sans fichier de voix : son de secours
            if (!ok && text >= 1138 && text <= 1587) ok = audio.play(missing_voice());
            return ok;
        };
        int spoken = -1;
        bool play_now = false;
        Toolbar toolbar;
        SDL_Rect dst{0, 0, 1, 1};
        auto apply = [&](Action a) {
            const int nv = std::max<int>(1, static_cast<int>(voice_names.size()));
            const int ns = voice_names.empty() ? 1 : static_cast<int>(styles_of(v.voice_idx).size());
            const int nt = static_cast<int>(pack.texts().size());
            // en changeant de voix, garder le même style s'il existe pour la nouvelle voix
            auto set_voice = [&](int idx) {
                const std::string style = current() ? current()->style : std::string();
                v.voice_idx = idx;
                const auto s = styles_of(idx);
                v.style_idx = 0;
                for (size_t k = 0; k < s.size(); ++k)
                    if (s[k]->style == style) v.style_idx = static_cast<int>(k);
                play_now = true;
            };
            switch (a) {
            case Action::TextPrev: v.text = (v.text + nt - 1) % nt; break;
            case Action::TextNext: v.text = (v.text + 1) % nt; break;
            case Action::VoicePrev:
            case Action::VoiceNext:
                if (chars_mode) {                                  // personnage suivant/précédent pour ce texte
                    if (const auto* sp = speakers_of(v.text); sp && !sp->empty()) {
                        const int n = static_cast<int>(sp->size());
                        speaker_pos = (speaker_pos + (a == Action::VoiceNext ? 1 : n - 1)) % n;
                        play_now = true;
                    }
                } else if (!voice_names.empty()) {
                    set_voice((v.voice_idx + (a == Action::VoiceNext ? 1 : nv - 1)) % nv);
                }
                break;
            case Action::StylePrev: v.style_idx = (v.style_idx + ns - 1) % ns; play_now = true; break;
            case Action::StyleNext: v.style_idx = (v.style_idx + 1) % ns; play_now = true; break;
            case Action::Play: play_now = true; break;
            case Action::None: break;
            }
        };

        const int nrooms = static_cast<int>(pack.rooms().size());
        const int ntexts = static_cast<int>(pack.texts().size());
        bool running = true, dirty = true, fullscreen = SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP;

        // Démarrage du jeu (comme l'original : maup.exe passe la main à la logique, qui lance une
        // nouvelle partie — service 40, état de départ (GameState) — dessine le lieu de départ et l'interface,
        // fait un fondu (0x25D5) puis lance la musique du lieu). L'écran titre Atari précède.
        bool waiting_title = !viewer_only && !test_start.wanted();
        // générique Atari (src/intro.cpp) ; à défaut, image fixe du titre
        std::unique_ptr<Intro> intro;
        Uint32 intro_clock = 0;
        if (waiting_title) {
            v.title = true;
            v.toolbar = false;
            spoken = v.text;                       // écran titre : aucune réplique lue
            intro = std::make_unique<Intro>(pack, pack_dir / "atari");
            if (!intro->ok()) {
                intro.reset();
                if (voices_given || test_mode) music.title();       // musique du titre (sinon après l'écran de choix)
            } else {                               // le générique lance la musique après l'apparition de l'image
                intro->start_music = [&music]() { music.title(); };
                if (music.ok()) {
                    intro->score_position = [&music]() { return music.score_position(); };
                    intro->title_over = [&music]() { return !music.busy(0); };
                }
            }
            intro_clock = SDL_GetTicks();
        }
        // écran de choix des voix, avant le générique
        std::unique_ptr<ModeChoice> choice;
        if (waiting_title && !voices_given && !test_mode)
            choice = std::make_unique<ModeChoice>(pack, &music, ModeChoice::last(kEditionFile));
        // partie (src/game.cpp) ; à défaut, démarrage simplifié
        std::unique_ptr<Game> game;
        Uint32 game_clock = 0;
        bool fresh_game = false;                    // touche N sur l'écran titre : nouvelle partie
        // `prepare` règle la partie avant son démarrage (mode de test)
        const PhoneticScript phonetics(pack_dir / "atari");      // voix de l'original
        bool voice_found = false;                      // la réplique en cours a sa voix (sinon : son de secours)
        auto new_game = [&](const std::function<void(Game&)>& prepare = {}) {
            const bool stopped = game && game->clock_stopped;
            audio.stop();
            music.freeze(false);
            game = std::make_unique<Game>(pack, pack_dir, &music);
            game->original_voice = original_voices;
            game->load_save = !fresh_game;
            if (!save_file.empty()) game->save_file = save_file;
            game->clock_stopped = stopped;
            game->host().seed(static_cast<uint32_t>(SDL_GetPerformanceCounter()));
            if (prepare) prepare(*game);
            // voix des personnages : le service 30 donne la hauteur de voix (w[2], signée) ; on prend le
            // locuteur possible de cette réplique qui a cette hauteur (table de maup.exe, ordre du menu)
            game->on_voice = [&](int k, const std::vector<uint16_t>& w) {
                const int pitch = w.size() > 2 ? static_cast<int16_t>(w[2]) : 99;
                if (game->original_voice) {
                    voice_found = false;
                    play_original(audio, phonetics, k, w.size() > 2 ? pitch : 0);
                    return;
                }
                const auto* sp = speakers_of(1138 + k);
                fs::path f;
                if (sp && !sp->empty()) {
                    int c = (*sp)[0];
                    for (int cand : *sp)
                        if (cand >= 0 && cand < 9 && kVoicePitch[static_cast<size_t>(cand)] == pitch) { c = cand; break; }
                    // personnage interrogé (service 26) : prioritaire s'il peut dire la réplique
                    for (int cand : *sp)
                        if (cand == game->interlocutor_ && (pitch == 99 || kVoicePitch[static_cast<size_t>(cand)] == pitch)) c = cand;
                    // en interrogatoire, c'est lui qui parle : s'il manque dans la table, jamais la voix d'un autre
                    if (const auto& t = game->talk(); t.active && t.person >= 0 && t.person < 9 && kVoicePitch[static_cast<size_t>(t.person)] == pitch) c = t.person;
                    std::string dir = std::to_string(c) + "_" + kNames[c];
                    for (auto& ch : dir) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    char name[16];
                    std::snprintf(name, sizeof name, "%03d.ogg", k);
                    f = voices_dir() / dir / name;
                }
                voice_found = !f.empty() && audio.play(f);
                if (!voice_found) audio.play(missing_voice());
            };
            game->voice_busy = [&]() { return audio.playing(); };
            game->voice_shape = [&]() -> const VoiceShape* { return voice_found ? &audio.shape() : nullptr; };
            game->voice_position = [&]() { return audio.position(); };
            if (!game->ok() || !game->start()) {
                std::fprintf(stderr, "Partie impossible : %s\n", game->error().c_str());
                game.reset();
                start_game(v, pack);
                if (const int bank = music.bank_for_room(v.room); bank >= 0) music.music(bank);
            }
            v.title = false;
            v.toolbar = false;
            game_clock = SDL_GetTicks();
            waiting_title = false;
            intro.reset();
            spoken = v.text;                                       // texte d'interface : muet
            dirty = true;
        };
        // fenêtre de test (F9), créée à la première ouverture
        DebugPanel panel(pack);
        Screen panel_scr(DebugPanel::kWidth, DebugPanel::kHeight);
        SDL_Window* panel_win = nullptr;
        SDL_Renderer* panel_ren = nullptr;
        SDL_Texture* panel_tex = nullptr;
        bool panel_open = false;
        auto show_panel = [&](bool on) {
            if (on && !panel_win) {
                int x = 0, y = 0, w = 0, h = 0;
                SDL_GetWindowPosition(win, &x, &y);
                SDL_GetWindowSize(win, &w, &h);
                SDL_Rect area{0, 0, 1920, 1080};
                SDL_GetDisplayUsableBounds(std::max(0, SDL_GetWindowDisplayIndex(win)), &area);
                const int pw = DebugPanel::kWidth * 3 / 2, ph = DebugPanel::kHeight * 3 / 2;
                panel_win = SDL_CreateWindow((std::string(kWindowTitle) + " - test").c_str(), std::max(area.x, std::min(x + w + 8, area.x + area.w - pw)),
                                             std::max(area.y + 32, y), pw, ph, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
                if (panel_win) panel_ren = SDL_CreateRenderer(panel_win, -1, SDL_RENDERER_ACCELERATED);
                if (panel_ren) {
                    panel_tex = SDL_CreateTexture(panel_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                                  DebugPanel::kWidth, DebugPanel::kHeight);
                    SDL_RenderSetLogicalSize(panel_ren, DebugPanel::kWidth, DebugPanel::kHeight);
                }
                if (panel_tex) SDL_SetTextureScaleMode(panel_tex, SDL_ScaleModeLinear);
            }
            panel_open = on && panel_tex;
            if (panel_win) { if (panel_open) SDL_ShowWindow(panel_win); else SDL_HideWindow(panel_win); }
            dirty = true;
        };
        panel.restart = [&](const GameState& s, const std::vector<Game::Summon>& summons, int person) {
            new_game([&](Game& g) { g.save_file = kTestSave; g.from = s; g.summons = summons; g.interrogate = person; });
        };
        panel.set_voices = [&](bool original) {
            original_voices = original;
            if (std::getenv("MAUPITI_DEBUG")) std::fprintf(stderr, "voix %s\n", original ? "originales" : "améliorées");
        };
        panel.say = [&](int text, int person) {
            if (std::getenv("MAUPITI_DEBUG")) std::fprintf(stderr, "réplique %d, personnage %d, %s\n", text - 1137, person, original_voices ? "originale" : "améliorée");
            if (original_voices) { play_original(audio, phonetics, text - 1138, kVoicePitch[static_cast<size_t>(person)]); return; }
            std::string dir = std::to_string(person) + "_" + kNames[person];
            for (auto& ch : dir) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            char name[16];
            std::snprintf(name, sizeof name, "%03d.ogg", text - 1138);
            if (!audio.play(voices_dir() / dir / name)) audio.play(missing_voice());
        };
        if (test_start.wanted()) new_game([&](Game& g) { test_start.apply(g, pack); });
        if (test_mode) show_panel(true);
        // contrôle : MAUPITI_PANEL="x,y;x,y…" clique dans la fenêtre de test (repère 480x400), un clic toutes les 300 ms
        std::vector<std::array<int, 2>> auto_clicks;
        if (const char* e = std::getenv("MAUPITI_PANEL"))
            for (int x, y, n; std::sscanf(e, "%d,%d%n", &x, &y, &n) == 2; e += n + (e[n] == ';')) auto_clicks.push_back({x, y});
        size_t next_click = 0;
        auto logical = [&](int x, int y) {                  // fenêtre -> pixels du rendu -> écran logique 320x200
            int winw = 1, winh = 1, outw = 1, outh = 1;
            SDL_GetWindowSize(win, &winw, &winh);
            SDL_GetRendererOutputSize(ren, &outw, &outh);
            return std::array<int, 2>{static_cast<int>(std::floor((x * static_cast<double>(outw) / winw - dst.x) * kScreenW / dst.w)),
                                      static_cast<int>(std::floor((y * static_cast<double>(outh) / winh - dst.y) * kScreenH / dst.h))};
        };
        Uint32 choice_clock = SDL_GetTicks();
        while (running) {
            if (panel_open && next_click < auto_clicks.size() && SDL_GetTicks() > 1500 + 300 * next_click) {
                int w = 0, h = 0;
                SDL_GetWindowSize(panel_win, &w, &h);
                SDL_Event c{};
                c.type = SDL_MOUSEBUTTONDOWN;
                c.button.windowID = SDL_GetWindowID(panel_win);
                c.button.button = SDL_BUTTON_LEFT;
                c.button.x = auto_clicks[next_click][0] * w / DebugPanel::kWidth;
                c.button.y = auto_clicks[next_click][1] * h / DebugPanel::kHeight;
                ++next_click;
                SDL_PushEvent(&c);
            }
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT) running = false;
                // événements de la fenêtre de test (deux fenêtres : le système demande la fermeture de chacune)
                const Uint32 pid = panel_win ? SDL_GetWindowID(panel_win) : 0;
                if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE) {
                    if (pid && e.window.windowID == pid) show_panel(false);
                    else running = false;
                    continue;
                }
                if (pid && e.type == SDL_MOUSEMOTION && e.motion.windowID == pid) {
                    SDL_ShowCursor(SDL_ENABLE);
                    continue;
                }
                if (pid && e.type == SDL_MOUSEWHEEL && e.wheel.windowID == pid) { panel.wheel(e.wheel.y); continue; }
                if (pid && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) && e.button.windowID == pid) {
                    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {  // déjà en coordonnées logiques
                        panel.click(e.button.x, e.button.y);
                        dirty = true;
                    }
                    continue;
                }
                if (choice && (e.type == SDL_KEYDOWN || e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN)) {
                    const SDL_Keycode key = e.type == SDL_KEYDOWN ? e.key.keysym.sym : SDLK_UNKNOWN;
                    const bool window_key = key == SDLK_ESCAPE || key == SDLK_F11 || (key == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT));
                    if (!window_key) {
                        if (e.type == SDL_MOUSEMOTION) {
                            const auto at = logical(e.motion.x, e.motion.y);
                            choice->hover(at[0], at[1]);
                        } else if (e.type == SDL_MOUSEBUTTONDOWN) {
                            const auto at = logical(e.button.x, e.button.y);
                            if (e.button.button == SDL_BUTTON_LEFT) choice->click(at[0], at[1]);
                        } else if (!e.key.repeat) {
                            if (key == SDLK_UP || key == SDLK_DOWN) choice->other();
                            if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) choice->accept();
                        }
                        continue;
                    }
                }
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F9) { show_panel(!panel_open); continue; }
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F10) {
                    panel.show_zones = !panel.show_zones;
                    dirty = true;
                    continue;
                }
                const bool fkey = e.type == SDL_KEYDOWN && e.key.keysym.sym >= SDLK_F1 && e.key.keysym.sym <= SDLK_F8;
                if (fkey) {                                    // pages du navigateur de médias
                    page = static_cast<int>(e.key.keysym.sym - SDLK_F1);
                    dirty = true;
                    continue;
                }
                if (page > 0 && e.type == SDL_KEYDOWN && e.key.keysym.sym != SDLK_ESCAPE &&
                    e.key.keysym.sym != SDLK_F11) {
                    if (MediaBrowser::handles(page) ? media.key(e.key.keysym.sym, page)
                                                    : jukebox.key(e.key.keysym.sym, page))
                        dirty = true;
                    continue;
                }
                if (waiting_title && page == 0 && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_n) fresh_game = true;
                if (waiting_title && page == 0 &&
                    ((e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym != SDLK_ESCAPE &&
                      e.key.keysym.sym != SDLK_F11 && !(e.key.keysym.mod & KMOD_ALT)) ||
                     e.type == SDL_MOUSEBUTTONDOWN)) {
                    new_game();
                    continue;
                }
                if (game && page == 0) {                       // partie : clics transmis à la logique
                    if (e.type == SDL_MOUSEMOTION) {           // curseur du jeu dessiné à la position de la souris
                        int winw = 1, winh = 1, outw = 1, outh = 1;
                        SDL_GetWindowSize(win, &winw, &winh);
                        SDL_GetRendererOutputSize(ren, &outw, &outh);
                        const double px = e.motion.x * static_cast<double>(outw) / winw;
                        const double py = e.motion.y * static_cast<double>(outh) / winh;
                        const int sx = static_cast<int>(std::floor((px - dst.x) * kScreenW / dst.w));
                        const int sy = static_cast<int>(std::floor((py - dst.y) * kScreenH / dst.h));
                        const bool inside = sx >= 0 && sy >= 0 && sx < kScreenW && sy < kScreenH;
                        game->mouse(inside ? sx : -1, inside ? sy : -1);
                        SDL_ShowCursor(inside ? SDL_DISABLE : SDL_ENABLE);
                        dirty = true;
                        continue;
                    }
                    if (e.type == SDL_MOUSEBUTTONDOWN) {
                        int winw = 1, winh = 1, outw = 1, outh = 1;
                        SDL_GetWindowSize(win, &winw, &winh);
                        SDL_GetRendererOutputSize(ren, &outw, &outh);
                        const double px = e.button.x * static_cast<double>(outw) / winw;
                        const double py = e.button.y * static_cast<double>(outh) / winh;
                        const int sx = static_cast<int>((px - dst.x) * kScreenW / dst.w);
                        const int sy = static_cast<int>((py - dst.y) * kScreenH / dst.h);
                        if (sx >= 0 && sy >= 0 && sx < kScreenW && sy < kScreenH)
                            game->click(sx, sy, e.button.button == SDL_BUTTON_LEFT ? 1 : 2);
                        continue;
                    }
                    if (e.type == SDL_KEYDOWN && e.key.keysym.sym != SDLK_ESCAPE && e.key.keysym.sym != SDLK_F11 &&
                        e.key.keysym.sym != SDLK_RETURN)
                        continue;
                }
                if (e.type == SDL_KEYDOWN) {
                    dirty = true;
                    switch (e.key.keysym.sym) {
                    case SDLK_ESCAPE: running = false; break;
                    case SDLK_RIGHT: v.room = (v.room + 1) % nrooms; break;
                    case SDLK_LEFT: v.room = (v.room + nrooms - 1) % nrooms; break;
                    case SDLK_1: v.lighting = 0; break;
                    case SDLK_2: v.lighting = 1; break;
                    case SDLK_3: v.lighting = 2; break;
                    case SDLK_UP: v.text = (v.text + ntexts - 1) % ntexts; break;
                    case SDLK_DOWN: v.text = (v.text + 1) % ntexts; break;
                    case SDLK_s: v.sprites = (v.sprites + 1) % 4; break;
                    case SDLK_n: v.anims = !v.anims; break;
                    case SDLK_t: v.title = !v.title; break;
                    case SDLK_a: v.aspect = !v.aspect; break;
                    case SDLK_v: v.voice = !v.voice; if (!v.voice) audio.stop(); spoken = -1; break;
                    case SDLK_r: spoken = -1; break;
                    case SDLK_SPACE: apply(Action::Play); break;
                    case SDLK_TAB: apply((e.key.keysym.mod & KMOD_SHIFT) ? Action::VoicePrev : Action::VoiceNext); break;
                    case SDLK_e: apply(Action::StyleNext); break;
                    case SDLK_h: v.toolbar = !v.toolbar; break;
                    case SDLK_b:   // voix des personnages <-> variantes de test (POC)
                        if (!who.empty() && !variants.empty() && fs::exists(voices_dir())) {
                            chars_mode = !chars_mode;
                            v.text = chars_mode ? 1138 : 1379;
                            speaker_pos = 0;
                            spoken = -1;
                        }
                        break;
                    case SDLK_PAGEUP: v.text = (v.text + ntexts - 10) % ntexts; break;
                    case SDLK_PAGEDOWN: v.text = (v.text + 10) % ntexts; break;
                    case SDLK_F11:
                    case SDLK_RETURN:
                        if (e.key.keysym.sym == SDLK_F11 || (e.key.keysym.mod & KMOD_ALT)) {
                            fullscreen = !fullscreen;
                            SDL_SetWindowFullscreen(win, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                        }
                        break;
                    default: dirty = false; break;
                    }
                }
                if (e.type == SDL_WINDOWEVENT) dirty = true;
                if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
                    (page > 0 || (v.toolbar && !v.title))) {
                    // fenêtre -> pixels du rendu -> écran logique 320x200
                    int winw = 1, winh = 1, outw = 1, outh = 1;
                    SDL_GetWindowSize(win, &winw, &winh);
                    SDL_GetRendererOutputSize(ren, &outw, &outh);
                    const double px = e.button.x * static_cast<double>(outw) / winw;
                    const double py = e.button.y * static_cast<double>(outh) / winh;
                    const int sx = static_cast<int>((px - dst.x) * kScreenW / dst.w);
                    const int sy = static_cast<int>((py - dst.y) * kScreenH / dst.h);
                    if (page > 0) {
                        if (MediaBrowser::handles(page) ? media.click(sx, sy, page) : jukebox.click(sx, sy, page))
                            dirty = true;
                        continue;
                    }
                    const Action a = toolbar.hit(sx, sy);
                    if (a != Action::None) { apply(a); dirty = true; }
                }
            }
            if (v.text != last_text) { speaker_pos = 0; last_text = v.text; }
            if (play_now || (v.voice && spoken != v.text)) {
                if (!speak(v.text)) audio.stop();   // pas de voix pour ce texte
                spoken = v.text;
                play_now = false;
            }
            if (page == 0 && v.anims && !v.title && !pack.rooms()[v.room].anims.empty()) {   // animations : 10 images/s
                static Uint32 last_anim = 0;
                if (SDL_GetTicks() - last_anim >= 100) {
                    last_anim = SDL_GetTicks();
                    ++v.anim_tick;
                    dirty = true;
                }
            }
            if (!(game && page == 0) && SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE)
                SDL_ShowCursor(SDL_ENABLE);                    // hors partie : curseur du système
            if (game && page == 0) {                           // partie : horloge, tranche de logique, affichage
                const Uint32 now = SDL_GetTicks();
                panel.tick(*game);
                game->update(now - game_clock);
                game_clock = now;
                if (game->changed() || dirty) {
                    game->render(scr);
                    if (panel_open || panel.show_zones) panel.overlay(scr, *game);
                    SDL_UpdateTexture(tex, nullptr, scr.pixels().data(), kScreenW * 4);
                    SDL_SetWindowTitle(win, kWindowTitle);
                    dirty = false;
                }
            }
            if (choice) {
                const Uint32 now = SDL_GetTicks();
                choice->update(now - choice_clock);
                choice_clock = now;
                if (choice->changed() || dirty) {
                    choice->render(scr);
                    SDL_UpdateTexture(tex, nullptr, scr.pixels().data(), kScreenW * 4);
                    dirty = false;
                }
                if (choice->done()) {                       // écran noir : le générique commence
                    original_voices = choice->selected() == Edition::Original;
                    ModeChoice::remember(kEditionFile, choice->selected());
                    choice.reset();
                    if (!intro) music.title();
                    intro_clock = SDL_GetTicks();
                    dirty = true;
                }
            }
            if (!choice && intro && waiting_title && page == 0) {        // générique : une touche ou un clic l'interrompt
                const Uint32 now = SDL_GetTicks();
                intro->update(now - intro_clock);
                intro_clock = now;
                if (intro->finished()) {                    // musique du titre finie : la partie démarre
                    new_game();
                } else if (intro->changed() || dirty) {
                    intro->render(scr);
                    SDL_UpdateTexture(tex, nullptr, scr.pixels().data(), kScreenW * 4);
                    SDL_SetWindowTitle(win, kWindowTitle);
                    dirty = false;
                }
            }
            if (page > 0 && (MediaBrowser::handles(page) ? media.tick(page) : jukebox.tick())) dirty = true;
            if (dirty && page > 0) {
                if (MediaBrowser::handles(page)) media.draw(scr, pack.font8(), page);
                else jukebox.draw(scr, pack.font8(), page);
                SDL_UpdateTexture(tex, nullptr, scr.pixels().data(), kScreenW * 4);
                SDL_SetWindowTitle(win, (std::string(kWindowTitle) + " — navigateur de médias (Atari)").c_str());
                dirty = false;
            }
            if (dirty && !(game && page == 0)) {
                compose(scr, pack, v);
                std::pair<std::string, std::string> chars_label{current() ? current()->voice : "voix unique",
                                                                current() ? current()->style : "-"};
                if (chars_mode) {
                    const auto* sp = speakers_of(v.text);
                    if (sp && !sp->empty()) {
                        const int c = (*sp)[std::min<size_t>(speaker_pos, sp->size() - 1)];
                        const fs::path f = char_voice(v.text);
                        chars_label = {std::string(kNames[c]) + " (" + std::to_string(speaker_pos + 1) + "/" +
                                           std::to_string(sp->size()) + ")",
                                       fs::exists(f) ? "Qwen" : "manquante"};
                    } else {
                        chars_label = {v.text >= 1138 && v.text <= 1587 ? "sans locuteur" : "muet", "-"};
                    }
                }
                if (v.toolbar && !v.title)
                    toolbar.draw(scr, pack.font8(), v.text,
                                 chars_label.first, chars_label.second);
                SDL_UpdateTexture(tex, nullptr, scr.pixels().data(), kScreenW * 4);
                char title[256];
                const auto& r = pack.rooms()[v.room];
                std::snprintf(title, sizeof title, "%s — lieu %d/%d (archive %02d) — palette %c — texte %d — voix %s", kWindowTitle,
                              v.room + 1, nrooms, r.atari_archive, "ABC"[v.lighting], v.text,
                              v.voice ? (audio.ok() ? "oui" : "indisponible") : "non");
                SDL_SetWindowTitle(win, title);
                dirty = false;
            }
            SDL_SetRenderTarget(ren, big);
            SDL_RenderCopy(ren, tex, nullptr, nullptr);
            SDL_SetRenderTarget(ren, nullptr);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            int ww = 0, wh = 0;
            SDL_GetRendererOutputSize(ren, &ww, &wh);
            // proportions affichées : 4:3 (pixels 1:1,2 comme sur moniteur) ou pixels carrés (16:10)
            const double ratio = v.aspect ? 4.0 / 3.0 : static_cast<double>(kScreenW) / kScreenH;
            int dw = ww, dh = static_cast<int>(ww / ratio);
            if (dh > wh) { dh = wh; dw = static_cast<int>(wh * ratio); }
            dst = SDL_Rect{(ww - dw) / 2, (wh - dh) / 2, dw, dh};
            SDL_RenderCopy(ren, big, nullptr, &dst);
            SDL_RenderPresent(ren);
            if (panel_open) {
                static Uint32 last_panel = 0;
                if (const Uint32 now = SDL_GetTicks(); now - last_panel >= 100) {      // 10 fois par seconde
                    last_panel = now;
                    panel.draw(panel_scr, game.get());
                    SDL_UpdateTexture(panel_tex, nullptr, panel_scr.pixels().data(), DebugPanel::kWidth * 4);
                    SDL_SetRenderDrawColor(panel_ren, 16, 22, 30, 255);
                    SDL_RenderClear(panel_ren);
                    SDL_RenderCopy(panel_ren, panel_tex, nullptr, nullptr);
                    SDL_RenderPresent(panel_ren);
                }
            }
        }
        if (panel_tex) SDL_DestroyTexture(panel_tex);
        if (panel_ren) SDL_DestroyRenderer(panel_ren);
        if (panel_win) SDL_DestroyWindow(panel_win);
        SDL_DestroyTexture(big);
        SDL_DestroyTexture(tex);
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Erreur : %s\n", ex.what());
        maupiti::crash_note(std::string("erreur : ") + ex.what());
        return 1;
    }
    return 0;
}
