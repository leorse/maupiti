// Déplacements : menu « Aller », choix sur écran, durée et fatigue du trajet, portes fermées à clef, et ce qui a
// changé dans un lieu depuis la dernière visite. Même déroulement que la version Atari (archive 6, $CDC2 ;
// fonction 0x97CE de la version PC, que ce code remplace).
#include <algorithm>

#include "game.hpp"

namespace maupiti {

namespace {

// fonctions de la logique d'origine encore appelées
constexpr uint16_t kLeaveHiding = 0x24C4;           // sort de sa cachette
constexpr uint16_t kClearText = 0x0BCB;             // efface la ligne de texte
constexpr uint16_t kEnergy = 0x069E;                // change la forme (et son texte dans le panneau)
constexpr uint16_t kClock = 0x38DE;                 // fait avancer l'heure : événements, présents, panneau
constexpr uint16_t kDrawRoom = 0x41CB;
constexpr uint16_t kMessage = 0x0AE7;
constexpr uint16_t kClueAt = 0x03B4;                // question ou sujet découvert en regardant un endroit

// variables de la logique d'origine (DS)
constexpr int kMouseX = 0x6E, kMouseY = 0x70, kLastX = 0x72, kLastY = 0x74, kFurniture = 0x78, kScenery = 0x7A;
constexpr int kClockDebt = 0x6C;                    // temps à ajouter à l'horloge, 60 = 5 minutes
constexpr int kCursor = 0x8A;
constexpr int kRightClickUsed = 0x130, kEnd = 0x133, kGameOver = 0x134, kKnockedOut = 0x135;
constexpr int kOwnerHere = 0x137;                   // le joueur est chez quelqu'un, qui est là
constexpr int kEndText = 0x76, kEndKind = 0x86;

constexpr int kDrowned = 0x40, kThiefCaught = 0x3A;  // fins de partie (textes)
constexpr int kDoorLocked = 0x67;
constexpr int kKeepCursor = 0xFFFF;

}  // namespace

int Game::person_room(int half_hour, int person) const {
    for (const auto& s : summons)
        if (s.half_hour == half_hour && s.person == person) return s.room;
    return pack_.tables().person_room(half_hour, person);
}

// Fin de la partie (1, 2) ou perte de connaissance (3 et plus)
void Game::end_with(int kind, int text) {
    set_ds8(kOwnerHere, 0);
    set_ds8(kEnd, 1);
    set_ds16(kEndText, text);
    set_ds16(kEndKind, kind);
    set_ds8(kind < 3 ? kGameOver : kKnockedOut, 1);
}

void Game::set_cursor(int shape, int speed) {
    set_ds16(kCursor, shape);
    call_service(12, {0, shape, 0, speed});
}

logic::Task<> Game::message(int text) {
    co_await bridge_.call(kMessage, {3, 2, text, 1});
}

// Attend que le joueur montre un endroit du décor ; le temps passe pendant ce temps
logic::Task<> Game::pick_zone() {
    set_cursor(1, 5);
    logic::Host::Input in;
    while (true) {
        in = host_.read_input();
        if (in.button == 2 && ds8(kRightClickUsed)) in.button = 0;
        set_ds16(kMouseX, in.x);
        set_ds16(kMouseY, in.y);
        co_await bridge_.call(kClock, {0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0});
        if (in.button || ds8(kEnd)) break;
        co_await bridge_.next_slice();
    }
    if (ds8(kEnd)) co_return;
    if (in.button == 2) { in.x = ds16(kLastX); in.y = ds16(kLastY); }       // bouton droit : même endroit
    set_ds16(kMouseX, in.x);
    set_ds16(kMouseY, in.y);
    const GameState s = live();
    const int zone = s.zone_at(pack_.tables(), in.x, in.y, false);
    set_ds16(kFurniture, zone);
    set_ds16(kScenery, zone < 0 ? s.zone_at(pack_.tables(), in.x, in.y, true) : -1);
    co_await bridge_.call(kClueAt, {s.room, zone, 0x1CB});
    set_ds16(kLastX, in.x);
    set_ds16(kLastY, in.y);
}

// Ce que le départ déclenche : la herse du puits retombe, la marée noie, les bénitiers se remettent en place
void Game::leave_room(GameState& s, int to) {
    if (s.room == 16 && to == 10 && s.exits_open[15] == 2) {
        call_service(50, {1});
        call_service(51, {10});
        s.exits_open[15] = 1;
    }
    if (s.room == 10 && to == 16 && !low_tide(s.half_hour)) end_with(1, kDrowned);
    if (s.room == 30 && to == 16)
        for (int jar : {1, 2}) s.reset_jar(jar);
}

logic::Task<> Game::travel(int exit) {
    const LogicTables& tables = pack_.tables();
    co_await bridge_.call(kLeaveHiding);
    if (ds8(kOwnerHere)) co_return;

    GameState s = live();
    const LogicTables::Exit way = tables.exit(s.room, exit);
    s.last_visit[s.room - 1] = s.half_hour;
    // (l'original module la durée selon la forme, mais son calcul entier donne toujours la durée de la table)
    set_ds16(kClockDebt, ds16(kClockDebt) + way.duration);
    leave_room(s, way.room);
    if (way.kind == LogicTables::Exit::Room) s.room = static_cast<int16_t>(way.room);
    set_live(s);

    if (way.kind == LogicTables::Exit::Room) set_cursor(5, 4);
    else if (way.kind == LogicTables::Exit::Death) end_with(1, way.room);
    else if (way.kind == LogicTables::Exit::OnScreen) {
        call_service(51, {15});
        co_await pick_zone();
        if (ds8(kEnd)) co_return;
        s = live();
        const int zone = ds16(kFurniture);
        const int key = tables.door_key(s.room, s.reachable(tables, s.room, zone), s.half_hour);
        if (key >= 0 && !s.carries(key)) { co_await message(kDoorLocked); co_return; }
        const LogicTables::ScreenExit to = tables.screen_exit(s.room, zone);
        if (to.room < 0) { co_await message(to.text); co_return; }
        s.room = static_cast<int16_t>(to.room);
        set_live(s);
    }
    if (ds8(kEnd)) co_return;

    call_service(22, {});                           // cache le curseur
    co_await bridge_.call(kClearText);
    co_await bridge_.call(kEnergy, {-(way.duration / 96), 0, 0, 1, 0});
    s = live();
    const int missing = s.enter_room(tables);
    set_live(s);
    for (int k = 0; k < missing; ++k) end_with(1, kThiefCaught + host_.random(0, 2));
    if (!ds8(kEnd)) {
        co_await bridge_.call(kClock, {1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0});
        s = live();
        s.set_tide();
        set_live(s);
    }
    if (!ds8(kEnd)) set_cursor(5, 4);
    call_service(37, {});
    if (ds8(kEnd)) co_return;

    // quelqu'un est passé depuis la dernière visite : il a refermé ce que le joueur avait laissé ouvert, et s'en
    // souviendra
    s = live();
    if (s.room != 28) {
        bool visited = false;
        for (int h = s.last_visit[s.room - 1]; h <= s.half_hour && !visited; ++h)
            for (int p = 0; p < LogicTables::kPersons; ++p) visited |= person_room(h, p) == s.room;
        if (visited) {
            if (s.room == 3) s.exits_open[2] = 3;   // le passage secret est refermé
            s.confidence = static_cast<int16_t>(s.confidence - 2 * s.close_all(tables));
            set_live(s);
        }
    }
    co_await bridge_.call(kDrawRoom, {s.room - 1, 0, 0, ds8(kOwnerHere) ? kKeepCursor : 0, 0, 1, 1});
}

}  // namespace maupiti
