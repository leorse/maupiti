// Barre de menus : titres et listes, choix du joueur, sauvegarde. D'après l'Atari (archive 6, $29D6C, $29D20, $178D8,
// $179BC, $17ABE) ; mêmes fonctions dans la version PC (0xE220, 0xE1DC, 0xF230, 0xF2EC, 0xF409).
#include <algorithm>
#include <cstdio>
#include <fstream>

#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {
constexpr int kBarHeight = 12, kRow = 12;
constexpr int kActionColumn = 0x4E;                 // seconde colonne du menu « Actions »
constexpr int kInk = 0, kHandInk = 15;
constexpr int kNothingChosen = 0;
}  // namespace

// --- dessin ---

// Liste de textes, une barre de bois par ligne. Les `on_left` premières finissent en x, les suivantes en partent.
void Game::menu_list(const std::vector<int>& texts, TextGroup group, int x, int y, int on_left, int style, uint8_t ink) {
    dirty_ = {kScreenW, kScreenH, -1, -1};
    menu_lines(texts, text_base(ds32(kTextTables) + group) - 1, x, y, on_left, style, ink);
    if (dirty_[2] >= 0) flip(dirty_[0], dirty_[1], dirty_[2], dirty_[3]);
}

// Bord d'une planche : un des huit, selon l'instant (toujours le même dans les contrôles, où cet instant varie)
int Game::edge_tile(int place) const { return static_cast<int>(((quick_speech ? 0 : ticks_) + static_cast<uint32_t>(place)) & 7); }

void Game::menu_lines(const std::vector<int>& texts, int base, int x, int y, int on_left, int style, uint8_t ink) {
    for (int k = 0; k < static_cast<int>(texts.size()); ++k) {
        const int id = base + texts[static_cast<size_t>(k)], width = text_width(id, 8);
        const bool left = k < on_left;
        const int at = left ? x - 0x1A - width : x, top = y + kRow * (left ? k : k - on_left);
        menu_bar(at, top, width, style, edge_tile(x + top));
        text(id, at + 0x0A, top + 2, kScreenW, false, ink, 8);
    }
}

void Game::menu_number(int value, int x, int y, int style, uint8_t ink) {
    std::vector<uint8_t> digits;
    for (const char c : std::to_string(value)) digits.push_back(static_cast<uint8_t>(0x35 + (c - '0')));     // glyphes '0'…'9'
    const Font& f = text_font();
    int width = 0;
    for (const uint8_t g : digits)
        if (g <= f.glyphs.size()) width += f.glyphs[g - 1].advance;
    menu_bar(x, y, width, style, edge_tile(x + y));
    glyph_text(digits, x + 0x0A, y + 2, kScreenW, 0, ink, 8);
}

// Textes d'un bloc des tables : des mots, dont l'octet bas est le numéro
std::vector<int> Game::menu_texts(int block, int first, int count) const {
    std::vector<int> out;
    for (int k = first; k < first + count; ++k) out.push_back(pack_.tables().beyond(block, 2 * k + 1));
    return out;
}

void Game::show_titles(Titles which) {
    static constexpr struct { int places, texts, count, style; } kBars[] = {
        {0xF3, 0x104, 5, 0}, {0x10E, 0x10F, 4, 1}, {0xF6, 0x110, 2, 1}, {0x10C, 0x10D, 3, 0}, {0x14F, 0x150, 3, 0}};
    const auto& bar = kBars[static_cast<int>(which)];
    clear_menu_bar();
    for (int k = 0; k < bar.count; ++k)
        menu_list(menu_texts(bar.texts, k, 1), kInterfaceTexts, pack_.tables().word(bar.places, 2 * k), 0, 0, bar.style);
}

// À la place des titres : l'objet en main et l'argent
void Game::show_hand() {
    const LogicTables& t = pack_.tables();
    const GameState s = live();
    clear_menu_bar();
    if (s.hand != -1) menu_list({t.beyond(0xC6, s.hand)}, kObjectNames, t.word(0x10B, 0), 0);
    if (!s.money) return;
    dirty_ = {kScreenW, kScreenH, -1, -1};
    menu_number(s.money, t.word(0x10B, 1), 0, 0, kInk);
    flip(dirty_[0], dirty_[1], dirty_[2], dirty_[3]);
}

// L'action choisie reste affichée à droite de la barre
void Game::show_action() {
    menu_list(menu_texts(0xF9, ds16(kMenuLine) - 1, 1), kInterfaceTexts, pack_.tables().word(0x10B, 2), 0);
}

// --- choix ---

// Attend un choix, puis l'exécute. Un menu s'ouvre au survol de son titre et se referme au clic ; le bouton droit refait
// l'action précédente (sauf « Aller » et « Fichier »). Sous « Vous-même » et « Fichier », l'heure n'avance pas.
logic::Task<> Game::main_menu() {
    enum { kNone, kGo, kBag, kAct, kYourself, kFile };
    const LogicTables& t = pack_.tables();
    struct Column { int title_left, title_right, left, right; std::vector<int> texts; } columns[6];
    GameState s = live();
    for (int k = kGo; k <= kFile; ++k) {
        Column& c = columns[k];
        c.title_left = c.left = t.word(0xF3, 2 * (k - 1));
        c.title_right = c.title_left + t.word(0xF3, 2 * (k - 1) + 1);
        c.right = c.left + t.byte(0x102, k - 1);
    }
    columns[kAct].left -= 50;                       // deux colonnes
    columns[kAct].right += 50;
    columns[kFile].left -= 20;                      // tient dans l'écran
    columns[kFile].right -= 20;
    columns[kGo].texts = menu_texts(6, 6 * (s.room - 1), s.exits_open[static_cast<size_t>(s.room - 1)]);
    for (const int object : s.bag)
        if (object != -1) columns[kBag].texts.push_back(t.beyond(0xC6, object));
    columns[kAct].texts = menu_texts(0xF9, 0, 16);
    columns[kYourself].texts = menu_texts(0xFA, 0, 4);
    columns[kFile].texts = menu_texts(0xFB, 0, 1);
    const int panel_left = t.word(0xF7, 0), panel_top = t.word(0xF7, 1), panel_right = panel_left + t.word(0xF7, 2);
    const int clues_top = t.word(0xF7, 4);

    int menu = kNone, line = kNothingChosen;
    Patch behind;                                   // fond du menu ouvert
    bool titles = false;
    int stopped = 0;                                // heure des actions à l'ouverture d'un menu qui l'arrête (0 : aucune)
    auto resume_time = [&]() { if (stopped) set_ticks(stopped); stopped = 0; };
    auto busy = [&]() { return ds8(kOwnerHere) && !ds8(kHidden); };      // l'occupant du lieu prend la parole
    set_ds16(kMenu, kNone);
    set_ds16(kMenuLine, kNothingChosen);

    do {
        if (menu != kYourself && menu != kFile) {
            resume_time();
            co_await clock_and_noises({.hourly = true, .full_dial = true, .shown = true, .energy = true, .energy_shown = true,
                                       .extras = true});
        }
        if (ds8(kEnd)) break;
        if (interrogate >= 0 && host_.idle()) {     // mode de test : un clic sur le nom de la personne
            const auto at = t.person_click(interrogate);
            host_.click(at[0], at[1]);
        }
        const auto in = host_.read_input();
        set_ds16(kMouseX, in.x);
        set_ds16(kMouseY, in.y);
        if (in.y < kBarHeight) {                    // survol de la barre
            if (!titles) show_titles(Titles::Main);
            titles = true;
            int over = kGo;
            while (over <= kFile && !(in.x > columns[over].title_left && in.x < columns[over].title_right)) ++over;
            if (over <= kFile && over != menu) {
                if (menu != kNone) put_back(behind, true);
                menu = over;
                const Column& c = columns[menu];
                if (menu == kYourself || menu == kFile) {
                    resume_time();
                    stopped = ticks();
                }
                const int rows = static_cast<int>(c.texts.size()) / (menu == kAct ? 2 : 1);
                const int bottom = kBarHeight + kRow * (rows + (menu == kBag));        // sac : l'objet en main, dessous
                behind = keep(c.left, kBarHeight, c.right, bottom);
                if (menu == kBag) {
                    menu_list(c.texts, kObjectNames, c.left, kBarHeight);
                    if (const int hand = live().hand; hand != -1)
                        menu_list({t.beyond(0xC6, hand)}, kObjectNames, c.left, bottom - kRow, 0, 0, kHandInk);
                } else if (menu == kAct) {
                    menu_list(c.texts, kInterfaceTexts, c.left + kActionColumn, kBarHeight, rows);
                } else {
                    menu_list(c.texts, kInterfaceTexts, c.left, kBarHeight);
                }
            }
        }
        if (in.button == 2) {
            if (const int last = ds16(kLastMenu); last > kGo && last < kFile) {
                if (menu != kNone) put_back(behind, true);
                set_ds8(kRightClickUsed, 1);
                menu = last;
                line = ds16(kLastMenuLine);
                show_hand();
                resume_time();
            }
        } else if (in.button) {
            set_ds8(kRightClickUsed, 0);
            const Column& c = columns[menu];
            if (menu != kNone) {
                const int rows = std::max(static_cast<int>(c.texts.size()) / (menu == kAct ? 2 : 1), 1);
                for (int k = 1; k <= rows && !line; ++k)
                    if (in.y >= kRow * k && in.y <= kRow * k + kRow && in.x > c.left && in.x < c.right) line = k;
                if (menu == kFile) show_hand();
                put_back(behind, true);
                if (menu == kFile) {
                    if (line) save_game();
                    line = kNothingChosen;
                    menu = kNone;
                } else if (!line) {
                    menu = kNone;
                }
            }
            if (menu == kNone && &c != &columns[kFile])            // le panneau de droite : les présents, les indices
                for (int k = 1; k <= 10 && !line; ++k) {
                    const int top = k < 10 ? panel_top + 8 * (k - 1) : clues_top, bottom = top + (k < 10 ? 8 : 10);
                    if (in.x > panel_left && in.x < panel_right && in.y >= top && in.y <= bottom) line = k;
                }
            titles = false;
            if (menu == kAct && in.x > (c.left + c.right) / 2) line += 8;
            if (menu != kBag) show_hand();
            resume_time();
        }
        set_ds16(kMenu, menu);
        if (!line && !ds8(kEnd) && !busy()) co_await runner_.next_slice();
    } while (!line && !ds8(kEnd) && !busy());

    set_ds16(kMenuLine, line);
    set_ds16(kMenu, ds8(kEnd) ? -1 : menu);
    if (!ds8(kEnd)) {
        if (!busy()) {
            set_ds16(kLastMenuLine, line);
            set_ds16(kLastMenu, menu);
        } else if (menu != kNone) {
            put_back(behind, true);
        }
    }
    co_await act();
}

// --- sauvegarde ---

// Même contenu et même ordre que le fichier de l'Atari. L'ancien n'est remplacé qu'une fois le nouveau écrit en entier.
bool Game::save_game() {
    namespace fs = std::filesystem;
    const auto data = live().to_atari();
    std::error_code ec;
    if (save_file.has_parent_path()) fs::create_directories(save_file.parent_path(), ec);
    fs::path draft = save_file;
    draft += ".tmp";
    {
        std::ofstream f(draft, std::ios::binary);
        f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        f.close();
        if (!f) ec = std::make_error_code(std::errc::io_error);
    }
    if (!ec) fs::rename(draft, save_file, ec);
    if (ec) std::fprintf(stderr, "partie non sauvegardée (%s) : %s\n", save_file.string().c_str(), ec.message().c_str());
    return !ec;
}

bool Game::load_game() {
    if (from || !load_save || !std::filesystem::exists(save_file)) return false;
    std::ifstream f(save_file, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const std::span<const uint8_t> data(reinterpret_cast<const uint8_t*>(raw.data()), raw.size());
    try {
        // les premières sauvegardes de ce moteur étaient la copie de travail de la logique PC, plus courte
        set_live(data.size() < GameState::kAtariSize ? GameState::from_logic(data) : GameState::from_atari(data));
        return true;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "sauvegarde illisible (%s) : %s\n", save_file.string().c_str(), e.what());
        return false;
    }
}

}  // namespace maupiti
