// Déplacements : menu « Aller », choix sur écran, durée et fatigue du trajet, portes fermées à clef, et ce qui a
// changé dans un lieu depuis la dernière visite. Même déroulement que la version Atari (archive 6, $CDC2 ;
// fonction 0x97CE de la version PC, que ce code remplace).
#include <algorithm>

#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {

constexpr int kDrowned = 0x40, kThiefCaught = 0x3A;  // fins de partie (textes)
constexpr int kDoorLocked = 0x67;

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

// Attend que le joueur montre un endroit du décor ; le temps passe pendant ce temps. Rend vrai si c'est le coin de
// l'écran où sont posés les objets.
logic::Task<bool> Game::pick_zone(Pick what) {
    if (what == Pick::Lens) set_cursor(2, 50);
    else set_cursor(1, 5);
    logic::Host::Input in;
    while (true) {
        in = host_.read_input();
        if (in.button == 2 && ds8(kRightClickUsed)) in.button = 0;
        set_ds16(kMouseX, in.x);
        set_ds16(kMouseY, in.y);
        co_await clock_and_noises({.hourly = true, .full_dial = true, .shown = true, .energy = true, .energy_shown = true,
                                   .extras = true});
        if (in.button || ds8(kEnd)) break;
        co_await runner_.next_slice();
    }
    if (ds8(kEnd)) co_return false;
    if (what == Pick::Lens) { in.x += 6; in.y += 6; }                       // centre de la loupe
    if (in.button == 2) { in.x = ds16(kLastX); in.y = ds16(kLastY); }       // bouton droit : même endroit
    set_ds16(kMouseX, in.x);
    set_ds16(kMouseY, in.y);
    const GameState s = live();
    const bool furniture = what != Pick::Background;
    const int zone = furniture ? s.zone_at(pack_.tables(), in.x, in.y, false) : -1;
    set_ds16(kFurniture, zone);
    set_ds16(kScenery, zone < 0 ? s.zone_at(pack_.tables(), in.x, in.y, true) : -1);
    if (furniture) {
        GameState seen = s;
        seen.learn(pack_.tables(), 0x1CB, s.room, zone);
        set_live(seen);
    }
    set_ds16(kLastX, in.x);
    set_ds16(kLastY, in.y);
    co_return in.x > 0x109 && in.y > 0xB4;
}

// Ce que le départ déclenche : la herse du puits retombe, la marée noie, les bénitiers se remettent en place
logic::Task<> Game::leave_room(GameState& s, int to) {
    if (s.room == 16 && to == 10 && s.exits_open[15] == 2) {
        call_service(50, {0, 1});
        co_await pause(10);
        s.exits_open[15] = 1;
    }
    if (s.room == 10 && to == 16 && !low_tide(s.half_hour)) end_with(1, kDrowned);
    if (s.room == 30 && to == 16)
        for (int jar : {1, 2}) s.reset_jar(jar);
}

logic::Task<> Game::travel(int exit) {
    const LogicTables& tables = pack_.tables();
    leave_hiding();
    if (ds8(kOwnerHere)) co_return;

    GameState s = live();
    const LogicTables::Exit way = tables.exit(s.room, exit);
    s.last_visit[s.room - 1] = s.half_hour;
    // (l'original module la durée selon la forme, mais son calcul entier donne toujours la durée de la table)
    set_ds16(kClockDebt, ds16(kClockDebt) + way.duration);
    co_await leave_room(s, way.room);
    if (way.kind == LogicTables::Exit::Room) s.room = static_cast<int16_t>(way.room);
    set_live(s);

    if (way.kind == LogicTables::Exit::Room) set_cursor(5, 4);
    else if (way.kind == LogicTables::Exit::Death) end_with(1, way.room);
    else if (way.kind == LogicTables::Exit::OnScreen) {
        co_await pause(15);
        co_await pick_zone();
        if (ds8(kEnd)) co_return;
        s = live();
        const int zone = ds16(kFurniture);
        const int key = tables.door_key(s.room, s.reachable(tables, s.room, zone), s.half_hour);
        if (key >= 0 && !s.carries(key)) { message(kDoorLocked); co_return; }
        const LogicTables::ScreenExit to = tables.screen_exit(s.room, zone);
        if (to.room < 0) { message(to.text); co_return; }
        s.room = static_cast<int16_t>(to.room);
        set_live(s);
    }
    if (ds8(kEnd)) co_return;

    call_service(22, {});                           // cache le curseur
    clear_text();
    change_energy(-(way.duration / 96), true);
    s = live();
    const int missing = s.enter_room(tables);
    set_live(s);
    for (int k = 0; k < missing; ++k) end_with(1, kThiefCaught + host_.random(0, 2));
    if (!ds8(kEnd)) {
        clock({.now = true, .full_dial = true});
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
    draw_room(ds8(kOwnerHere) ? Reveal::None : Reveal::Room);
}

}  // namespace maupiti
