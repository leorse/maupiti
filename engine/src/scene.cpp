// Dessin des lieux et de tout ce qui les entoure : décor, objets visibles, cadre, panneau de droite, ligne de texte,
// objets montrés en grand, portraits. Même déroulement que la version Atari ($1DB3E et voisines ; 0x41CB, 0x4B61,
// 0x0AE7, 0x01A5, 0x25D5, 0x51CE… de la version PC).
#include <algorithm>

#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {
constexpr int kRoomTexts = 0x1C6;                   // nom de chaque lieu
constexpr int kEnding = 30, kJarRoom = 30, kStorm = 16;      // écran de fin (décor), salle des bénitiers, puits
constexpr int kObjects = 1;                         // archive des objets en grand
constexpr int kGroundPanel = 9, kFirstPiece = 5, kLastPiece = 13, kSearchTop = 12, kSearchDial = 7;     // images de l'interface
constexpr int kNoText = 0x13F;
// tables de couleurs (n° de bloc) : un objet en grand prend celles du lieu, un document celles du papier
constexpr int kObjectColours = 0xBF, kPaperColours = 0xF2, kGreys = 0xC9;
}  // namespace

// --- ligne de texte, transitions ---

// Montre un rectangle de l'écran de travail. mode 2 et 3 : tout l'écran, 4 et 5 : ce rectangle, les autres la palette
// seule ; effect -1 : un des six premiers effets, -2 : un des six suivants
void Game::transition(int with_cursor, int mode, int effect, int x1, int y1, int x2, int y2) {
    if (with_cursor) call_service(22, {});
    if ((mode == 4 || mode == 5) && effect < 0) effect = effect == -1 ? host_.random(0, 5) : host_.random(6, 11);
    const uint32_t palette = ds32(kShownPalette), work = ds32(kWork), screen = ds32(kScreen);
    call_service(18, {0, mode, 0, effect, hi(palette), lo(palette), hi(work), lo(work), hi(screen), lo(screen), 0, x1, 0, y1, 0, x2, 0, y2});
    if (with_cursor) call_service(37, {});
}

void Game::erase(int x1, int y1, int x2, int y2) {
    const uint32_t work = ds32(kWork);
    call_service(13, {hi(work), lo(work), 0, x1, 0, y1, 0, x2, 0, y2});
}

// Écrit dans la ligne du bas ; cursor : forme du curseur ensuite, -1 : ne pas y toucher
void Game::say(int cursor, TextGroup group, int id, bool shown) {
    if (cursor != -1) call_service(22, {});
    erase(3, 0xB3, 0x104, 0xC4);
    text(text_base(ds32(kTextTables) + group) + id - 1, 4, 0xB3, 0x102, 1, vga_color(15), 8);
    if (shown) transition(1, 5, 0, 4, 0xB4, 0x103, 0xC3);
    if (cursor != -1) {
        set_cursor(cursor, 5);
        call_service(37, {});
    }
    // ce que le texte apprend au joueur (les tables numérotent les groupes : 2 narration, 4 objets)
    const int kind = group == kNarration ? 2 : group == kObjectNames ? 4 : 1;
    GameState s = live();
    s.learn(pack_.tables(), 0x1C6, id, kind);
    s.read_text(pack_.tables(), id, kind);
    set_live(s);
}

void Game::message(int id) { say(3, kNarration, id, true); }

void Game::clear_text() {
    call_service(22, {});
    erase(3, 0xB3, 0x104, 0xC4);
    transition(1, 5, 0, 4, 0xB4, 0x103, 0xC3);
    call_service(37, {});
}

// Montre l'écran de travail en entier, par l'un des deux effets d'ouverture
void Game::open_screen() {
    call_service(22, {});
    if (ds16(kOpening) == -1) set_ds16(kOpening, host_.random(0, 1));
    if (ds16(kOpening) != 1) {
        transition(0, 3, 1, 0, 0, 0x13F, 0xC7);
        transition(0, 6, 2, 0, 0, 0, 0);
        transition(0, 2, 2, 0, 0, 0x13F, 0xC7);
    } else {
        transition(0, 1, 0, 0, 0, 0x13F, 0xC7);
        flip(0, 0, 0x13F, 0xC7);
        transition(0, 0, 0, 0, 0, 0x13F, 0xC7);
    }
    call_service(37, {});
}

// --- souris ---

// Place la souris et la borne à un rectangle
void Game::mouse_bounds(int x, int y, int x1, int y1, int x2, int y2) {
    const uint32_t input = ds32(kInput);
    for (const auto& [at, v] : {std::pair{2, x}, {4, y}, {0x0C, x1}, {0x0E, y1}, {0x10, x2}, {0x12, y2}})
        host_.set_be16(input + static_cast<uint32_t>(at), static_cast<uint16_t>(v));
}

void Game::free_mouse() { mouse_bounds(0x83, 0x55, 0, 0, 0x130, 0xC6); }

// La sort de l'écran par le haut, à la même colonne
void Game::mouse_up() {
    const int x = host_.read_input().x;
    mouse_bounds(x, -4, x, -4, x, -4);
}

// --- cadre, panneau de droite ---

bool Game::ground_used() {
    const GameState s = live();
    const auto& ground = s.ground[static_cast<size_t>(s.room - 1)];
    return std::any_of(ground.begin(), ground.end(), [](int o) { return o != -1; });
}

// Le coin des objets posés par terre
void Game::draw_ground() {
    if (ground_used()) draw_logic_image(ds32(kGroundImage));
    else draw_interface(kGroundPanel);
}

void Game::draw_frame(bool whole) {
    if (whole) erase(0, 0, 0x13F, 0xC7);
    const auto shown = screen_;                     // la barre ne se redessine que dans l'écran de travail
    show_hand();
    screen_ = shown;
    for (int k = kFirstPiece; k <= kLastPiece; ++k)
        if (k != 8 && slice(0xEC, k).size) draw_interface(k);
    if (ground_used()) draw_logic_image(ds32(kGroundImage));
}

// Panneau de la fouille : ce qu'on trouve, puis « Continuer, Agir, Arrêter » si `menu`
void Game::panel(int id, bool menu) {
    say(-1, kNarration, id, true);
    if (menu) show_titles(Titles::Search);
    erase(0x108, 0x6C, 0x13C, 0xC3);
    draw_interface(kSearchTop, -0x1F);
    draw_interface(kSearchDial, -0x0F);
    show_dial(false, false);
    transition(1, 5, -1, 0x108, 0x6C, 0x13B, 0xC3);
    set_ds16(kLastButton, -1);
    set_ds16(kLastAction, -1);
}

void Game::close_panel() {
    call_service(22, {});
    show_hand();
    say(3, kNarration, kNoText, true);
    erase(0x108, 0x6C, 0x13C, 0xC3);
    draw_frame(false);
    set_ds16(kShownDay, -1);
    clock({.now = true, .full_dial = true, .energy = true, .extras = true});
    transition(1, 5, -1, 0x108, 0x6C, 0x13B, 0xC3);
    set_ds8(kOwnerHere, 0);
    call_service(37, {});
    if (search_sound_) stop_effects();
    search_sound_ = false;
}

// Le joueur sort de sa cachette : le coin des objets remplace son image
void Game::leave_hiding() {
    if (!ds8(kHidden)) return;
    set_ds8(kHidden, 0);
    draw_ground();
    transition(1, 5, 0, 0x109, 0xB4, 0x13B, 0xC3);
}

// --- lieux ---

void Game::set_palette() {
    const GameState s = live();
    const uint32_t palette = ds32(kShownPalette), loaded = ds32(kLoaded);
    call_service(42, {0, s.step, 0, s.half_hour, 0, s.room, hi(palette), lo(palette), hi(loaded), lo(loaded)});
}

// Le décor passe en gris derrière un portrait ou un texte
void Game::grey_room() {
    const int room = live().room;
    const uint32_t greys = block_at(kGreys) + 16 * static_cast<uint32_t>(room - 1), work = ds32(kWork);
    call_service(34, {hi(greys), lo(greys), 0, 0xC4, 0, 0x13C, 0, 0x0B, 0, 3, hi(work), lo(work), hi(work), lo(work)});
    const bool outside = (room > 8 && room < 19 && room != 17) || room == 29;
    const uint32_t from = block_at(outside ? 0xC7 : 0xC8), to = ds32(kShownPalette);
    for (uint32_t k = 0; k < 16; ++k) host_.set_be16(to + 2 * k, host_.be16(from + 2 * k));
}

void Game::prepare_screen(bool shown) {
    const auto before = screen_;
    clear_menu_bar();
    if (!shown) screen_ = before;
    set_cursor(5, 4);
    mouse_up();
}

// `entering` : images du décor rechargées, musique du lieu, heure qui sonne ; `ground` : coin des objets redessiné ;
// place : autre décor que celui du lieu
void Game::draw_room(Reveal reveal, bool entering, bool ground, int place) {
    const int room = live().room;
    if (place < 0) place = room - 1;
    prepare_screen(reveal != Reveal::Later);
    const uint32_t buffer = ds32(kBuffer), images = entering ? ds32(kOpenImages) : 0;
    call_service(24, {hi(buffer), lo(buffer), hi(images), lo(images), 0, place});
    set_palette();
    if (place < kEnding) say(5, kNarration, place + kRoomTexts, false);
    if (ground) draw_ground();
    if (place < kEnding) {
        place_images(place);
        draw_openables();
        draw_takeables(place);
        show_extras(false);
    }
    if (reveal == Reveal::Room) {
        if (entering) call_service(47, {});
        transition(1, 4, -1, 3, 0x0B, 0x13F, 0xC7);
        if (entering) {
            call_service(46, {0, live().half_hour});
            show_hand();
        }
        set_cursor(3, 5);
        if (room == kStorm) effect_sound(0x3E);
    }
    if (reveal != Reveal::None) free_mouse();
}

// Où se trouvent, dans la mémoire des images du lieu, celles des meubles ouverts, fermés, des objets à leur place, pris,
// et des reflets : elles se suivent dans cet ordre
void Game::place_images(int place) {
    const LogicTables& t = pack_.tables();
    uint32_t at = ds32(kOpenImages);
    for (const int p : {kClosedImages, kPlacedImages, kTakenImages, kGlints}) set_ds32(p, at);
    auto follow = [&](int sizes, int first, int count, int base, int next) {
        const uint32_t start = slice(sizes, first).offset;
        set_ds32(base, start);
        if (next) set_ds32(next, at += slice(sizes, first + count).offset - start);
    };
    const auto [openable, openables] = t.section(0x129, place);
    set_ds16(kFirstOpenable, openable);
    if (openables) {
        follow(0x12B, openable, openables, kOpenBase, kClosedImages);
        follow(0x12C, openable, openables, kClosedBase, kPlacedImages);
    }
    const auto [takeable, takeables] = t.section(0xC0, place);
    if (takeables) {
        follow(0x132, takeable, takeables, kPlacedBase, kTakenImages);
        follow(0x133, takeable, takeables, kTakenBase, kGlints);
        follow(0x134, takeable, takeables, kGlintBase, 0);
    }
}

void Game::draw_openables() {
    const LogicTables& t = pack_.tables();
    const GameState s = live();
    const auto zones = t.openables(s.room);
    for (int k = 0; k < static_cast<int>(zones.size()); ++k) {
        const int zone = zones[static_cast<size_t>(k)], id = ds16(kFirstOpenable) + k;
        if (!s.zone_active(t, s.room, zone) && s.reachable(t, s.room, zone) == zone) continue;     // hors d'atteinte
        const bool open = s.open[static_cast<size_t>(s.room - 1)][static_cast<size_t>(k)];
        draw_logic_image(open ? ds32(kOpenImages) + slice(0x12B, id).offset - ds32(kOpenBase)
                              : ds32(kClosedImages) + slice(0x12C, id).offset - ds32(kClosedBase));
    }
}

void Game::draw_takeables(int place) {
    const GameState s = live();
    for (int slot = 0; slot < 5; ++slot) {
        set_glint(slot, -1);
        for (const int at : {kGlintX, kGlintY}) host_.set_be16(ds32(at) + 2 * static_cast<uint32_t>(slot), 0xFFFF);
    }
    const auto [first, count] = pack_.tables().section(0xC0, place);
    for (int slot = 0; slot < count; ++slot) {
        const int id = first + slot;
        const bool placed = s.takeables[static_cast<size_t>(id)] == 0;
        if (placed) set_glint(slot, id);
        const auto image = slice(placed ? 0x132 : 0x133, id);
        if (image.size || s.room == kJarRoom)
            draw_logic_image(placed ? ds32(kPlacedImages) + image.offset - ds32(kPlacedBase)
                                    : ds32(kTakenImages) + image.offset - ds32(kTakenBase));
        // bénitier à sa place : l'image suivante est celle de son double, retourné
        if (s.room == kJarRoom && placed && (id == 0x2D || id == 0x2F || id == 0x31)) ++slot;
    }
}

// --- objets en grand, personnages ---

// Case de l'objet dans les planches de 6 × 4
std::array<int, 2> Game::item_corner(int object) const {
    const int cell = pack_.tables().byte(0xC5, object);
    return {(5 - cell % 6) * 0x33 + 0x0A, (3 - cell % 24 / 6) * 0x2F + 8};
}

void Game::draw_item(int object, uint32_t colours) {
    const auto [x, y] = item_corner(object);
    load_image(kObjects, pack_.tables().byte(0xC5, object));
    draw_logic_image(ds32(kLoaded), x, y, colours);
}

// L'objet dans le panneau de droite, aux couleurs du lieu, et son nom dessous
void Game::show_item(int object, bool shown) {
    call_service(22, {});
    say(-1, kObjectNames, pack_.tables().byte(0xC6, object), false);
    draw_item(object, block_at(kObjectColours) + 16 * static_cast<uint32_t>(live().room - 1));
    line(0x13C, 0x94, 0x13C, 0xC4, vga_color(0));
    if (shown) {
        transition(1, 5, -1, 4, 0x91, 0x13B, 0xC3);
        set_cursor(3, 5);
        const auto in = host_.read_input();
        mouse_bounds(in.x, in.y, 0, 0, 0x130, 0xC6);
    }
    call_service(37, {});
}

// Le même posé sur un document
void Game::show_item_on_paper(int object, bool page) {
    call_service(22, {});
    draw_item(object, block_at(kPaperColours) + (page ? 0 : 16));
    call_service(37, {});
}

void Game::reveal_screen() {
    set_ds16(kOpening, -1);
    open_screen();
    set_cursor(0, 5);
    free_mouse();
}

void Game::draw_portrait(int person) {
    prepare_screen(true);
    const uint32_t loaded = ds32(kLoaded), buffer = ds32(kBuffer);
    call_service(26, {0, person, 0, live().beaten[static_cast<size_t>(person)] != 0, hi(loaded), lo(loaded), hi(buffer), lo(buffer), 0, 0});
    reveal_screen();
}

void Game::draw_map(int person) {
    prepare_screen(true);
    const uint32_t images = ds32(kOpenImages), buffer = ds32(kBuffer);
    call_service(27, {0, person, hi(buffer), lo(buffer), hi(images), lo(images)});
    set_palette();
    call_service(47, {});
    reveal_screen();
}

}  // namespace maupiti
