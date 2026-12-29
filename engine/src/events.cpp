// Suites des actions : passages secrets, coffre, documents, et l'énigme des trois bénitiers de la crypte.
// Même déroulement que la version Atari (fonction 0x767F et ses auxiliaires de la version PC).
#include <algorithm>

#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {

constexpr int kPutDown = 0xDA, kNoWay = 0xF9, kJarEmpty = 0x150, kTooFar = 0x1B5, kReading = 0x1B6, kProbeThem = 0x1D7,
              kJarFull = 0x1DC;
constexpr int kTelescope = 0x2A, kRope = 0x42;

// Énigme des bénitiers. Objets 0xA6 à 0xAB : bénitier 1 (5 litres) plein, vide, 2 (3 litres), 3 (8 litres).
constexpr int kFirstJar = 0xA6, kCapacity[3] = {5, 3, 8};
int jar_of(int object) { return object >= kFirstJar && object <= kFirstJar + 5 ? (object - kFirstJar) / 2 : -1; }
bool is_full(int object) { return jar_of(object) >= 0 && (object - kFirstJar) % 2 == 0; }

// Emplacements d'origine : zones du bénitier plein et du bénitier vide, objets visibles correspondants, zone du
// support vide où on peut le reposer
struct Home { int full_zone, empty_zone, full_item, empty_item, bare_zone, full_on, empty_on, bare_on; };
constexpr Home kHome[3] = {{0, 0x18, 0x2E, 0x2D, 0x14, 0x7C, 0x7D, 0x86},
                           {1, 0x19, 0x30, 0x2F, 0x15, 0x7E, 0x7F, 0x87},
                           {4, 0x1B, 0x32, 0x31, 0x17, 0x80, 0x81, 0x88}};
// Supports de l'énigme : zone libre, zone occupée, objet visible, rangs dans zone_on
struct Stand { int bare_zone, zone, item, on, bare_on; };
constexpr Stand kStand[3] = {{0x0A, 0x1D, 0x33, 0x82, 0x89}, {0x0B, 0x1E, 0x35, 0x84, 0x8B}, {0x1C, 0x06, 0x36, 0x85, 0x8C}};
constexpr int kFountain = 8;

int home_at(int zone, bool empty_too) {
    for (int k = 0; k < 3; ++k)
        if (zone == kHome[k].full_zone || (empty_too && zone == kHome[k].empty_zone)) return k;
    return -1;
}
int stand_at(int zone) {
    for (int k = 0; k < 3; ++k)
        if (zone == kStand[k].zone) return k;
    return -1;
}

// Verse le bénitier tenu (from) dans un autre ; celui qui est tenu se vide, ou garde ce qui déborde
void pour(GameState& s, int to, int from) {
    s.jars[to] = static_cast<int16_t>(s.jars[to] + s.jars[from]);
    if (s.jars[to] > kCapacity[to]) {
        s.jars[from] = static_cast<int16_t>(s.jars[to] - kCapacity[to]);
        s.jars[to] = static_cast<int16_t>(kCapacity[to]);
    } else {
        s.jars[from] = 0;
        if (is_full(s.hand)) ++s.hand;
    }
}

// Heures où la longue-vue montre quelque chose : de 4 h à 5 h et de 16 h à 17 h
bool lookout_hour(int h) { return h % 24 == 8 || h % 24 == 9; }

}  // namespace

// Redessine un bénitier à cet endroit ; vrai si l'image existe
bool Game::draw_jar(int zone) {
    const LogicTables& t = pack_.tables();
    for (const auto& i : t.takeables(live().room))
        if (i.zone == zone) {
            if (!slice(0x132, i.id).size) return false;
            show_placed(i.id);
            return true;
        }
    return false;
}

logic::Task<bool> Game::put_jar(int zone, int object) {
    const int jar = jar_of(object);
    if (jar < 0) co_return true;
    GameState s = live();
    const Home& h = kHome[jar];
    if (zone == h.bare_zone) {                      // là où il était
        const bool full = is_full(object);
        s.change(full ? h.full_on : h.empty_on, h.bare_on, full ? h.full_item : h.empty_item, -1);
        set_live(s);
        const bool shown = draw_jar(full ? h.full_zone : h.empty_zone);
        s = live();
        s.hand = -1;
        set_live(s);
        if (shown) { message(kPutDown); co_return false; }
    } else if (zone == kHome[0].bare_zone || zone == kHome[1].bare_zone || zone == kHome[2].bare_zone) {
        message(kNoWay);
    }
    for (int k = 0; k < 3; ++k) {                   // sur un support libre
        const Stand& p = kStand[k];
        if (zone != p.bare_zone) continue;
        message(kPutDown);
        s = live();
        s.change(p.on, p.bare_on, p.item, -1);
        set_live(s);
        draw_jar(p.zone);
        s = live();
        s.jars_at[k] = s.hand;
        s.hand = -1;
        set_live(s);
        co_return false;
    }
    co_return co_await pour_jar(zone, object);
}

logic::Task<bool> Game::pour_jar(int zone, int object) {
    const int from = jar_of(object);
    if (const int k = stand_at(zone); k >= 0) {     // dans un bénitier posé sur un support
        message(kProbeThem);
        GameState s = live();
        const int to = jar_of(s.jars_at[k]);
        if (to >= 0 && from >= 0) {
            pour(s, to, from);
            if (s.jars[to] && !is_full(s.jars_at[k])) --s.jars_at[k];
            set_live(s);
        }
        co_return false;
    }
    if (const int to = home_at(zone, true); to >= 0 && from >= 0) {    // dans un bénitier resté à sa place
        message(kProbeThem);
        GameState s = live();
        pour(s, to, from);
        const Home& h = kHome[to];
        const bool filled = s.jars[to] && zone == h.empty_zone;
        if (filled) s.change(h.full_on, h.empty_on, h.full_item, h.empty_item);
        set_live(s);
        if (filled) draw_jar(h.full_zone);
        co_return false;
    }
    if (zone == kFountain) {
        message(kJarFull);
        GameState s = live();
        if (from >= 0 && !is_full(object)) s.hand = static_cast<int16_t>(object - 1);
        if (is_full(s.hand)) s.jars[jar_of(s.hand)] = static_cast<int16_t>(kCapacity[jar_of(s.hand)]);
        set_live(s);
        co_return false;
    }
    co_return true;
}

logic::Task<bool> Game::turn_jar(int zone) {        // renversé : il se vide
    GameState s = live();
    if (const int k = home_at(zone, false); k >= 0) {
        const Home& h = kHome[k];
        s.jars[k] = 0;
        s.change(-1, -1, h.empty_item, h.full_item);
        set_live(s);
        co_return !draw_jar(h.empty_zone);
    }
    const int k = stand_at(zone), jar = k >= 0 ? jar_of(s.jars_at[k]) : -1;
    if (jar < 0) co_return true;
    s.jars[jar] = 0;
    if (is_full(s.jars_at[k])) ++s.jars_at[k];
    set_live(s);
    co_return false;
}

logic::Task<bool> Game::probe_jar(int zone) {
    static constexpr int kLevel[9] = {kJarEmpty, 0x145, 0x1B1, 0x1B2, 0x1B3, 0x1B4, 0x1C4, 0x1C5, 0x120};
    const GameState s = live();
    int jar = home_at(zone, false);
    if (jar < 0 && home_at(zone, true) >= 0) { message(kJarEmpty); co_return false; }
    if (const int k = stand_at(zone); k >= 0) jar = jar_of(s.jars_at[k]);
    if (jar < 0) co_return true;
    message(kLevel[std::clamp<int>(s.jars[jar], 0, 8)]);
    co_return false;
}

logic::Task<bool> Game::read_document(int zone) {
    const GameState s = live();
    int image = -1;
    if (s.room == 17 && zone == 1) image = 6;
    if (s.room == 11 && zone == 5 && lookout_hour(s.half_hour)) {
        if (!s.carries(kTelescope)) { message(kTooFar); co_return false; }
        image = 7;
    }
    if (image < 0) co_return true;
    const int start = ticks();
    call_service(22, {});
    load_image(3, image);
    draw_logic_image(ds32(kLoaded));
    transition(0, 4, -2, 4, 0x0C, 0x103, 0xAE);
    bank_sound(host_.random(0x48, 0x49));
    message(kReading);
    call_service(37, {});
    co_await wait_click(false);
    draw_room(Reveal::Room, false);
    set_ticks(start);
    co_return false;
}

logic::Task<bool> Game::event(Event kind, int zone, int extra) {
    GameState s = live();
    auto at = [&](int room, int z) { return s.room == room && zone == z; };
    auto lines = [&](int room, int count) { s.exits_open[room - 1] = static_cast<int16_t>(count); set_live(s); };
    auto passage = [&](int door) { call_service(50, {0, door}); };
    switch (kind) {
    case Event::Open:
        if (at(2, 0x0E) && s.takeables[1]) co_return false;
        if (at(3, 0x15)) lines(3, 4);               // le passage secret de la bibliothèque
        break;
    case Event::Close:
        if (at(3, 0x15)) lines(3, 3);
        if (at(28, 0) && s.lids[0] == 1) { s.lids[0] = 0; set_live(s); passage(0); }
        if (at(28, 3) && s.lids[1] == 1) { s.lids[1] = 0; set_live(s); passage(1); }
        break;
    case Event::TurnScenery:
        if (at(2, 0x0E)) set_ds8(kPianoReady, 1);
        break;
    case Event::Turn:
        if (s.room == 30 && zone == 0x1F && s.jars_at[0] == 0xA6 && s.jars_at[1] == 0xA8 && s.jars[0] == 2 && s.jars[1] == 2) {
            co_await open_gate();                   // la grille : questionnaire final
            co_return false;
        }
        if (s.room == 30) co_return co_await turn_jar(zone);
        if (at(20, 0x14) || at(12, 5)) passage(0);
        if (at(28, 3) && s.lids[1] == 0) { s.lids[1] = 1; set_live(s); passage(1); }
        break;
    case Event::Put:
        if (at(10, 0x11) && extra == kRope) lines(10, 6);              // la corde du puits
        break;
    case Event::Give:
        if (at(2, 0x10) && extra == 0x0E) { co_await play_piano(); co_return false; }      // une pièce dans le piano
        break;
    case Event::PutJar:
        if (s.room == 30) co_return co_await put_jar(zone, extra);
        break;
    case Event::PressScenery:
        if (at(1, 0x17) || at(26, 0)) passage(0);
        if (at(16, 6)) {                            // la herse du puits
            passage(0);
            if (s.zone_on[0x3B]) { passage(1); lines(16, s.exits_open[15] == 2 ? 1 : 2); }
        }
        break;
    case Event::Press:
        if (at(28, 0) && s.lids[0] == 0) { s.lids[0] = 1; set_live(s); passage(0); }
        break;
    case Event::Read:
        co_return co_await read_document(zone);
    case Event::Drop:                               // `zone` est ici l'objet
        if (const int jar = jar_of(zone); s.room == 30 && jar >= 0) {
            const Home& h = kHome[jar];
            const bool full = is_full(zone);
            s.change(full ? h.full_on : h.empty_on, h.bare_on, full ? h.full_item : h.empty_item, -1);
            set_live(s);
        }
        break;
    case Event::Probe:
        if (s.room == 30) co_return co_await probe_jar(zone);
        break;
    case Event::Take:
        if (at(10, 0x0E)) lines(10, 5);
        if (s.room == 30 && zone > 0xFA) {          // bénitier repris sur un support
            message(kPutDown);
            const int k = zone - 0xFB;
            s = live();
            s.hand = s.jars_at[k];
            s.jars_at[k] = -1;
            s.change(kStand[k].bare_on, kStand[k].on, -1, kStand[k].item);
            set_live(s);
            name_hand();
            co_return false;
        }
        break;
    }
    co_return true;
}

}  // namespace maupiti
