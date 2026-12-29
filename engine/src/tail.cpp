// Filatures : suivre un personnage de lieu en lieu sur la carte de l'île, une demi-heure par étape. Même déroulement
// que la version Atari (archive 6, $27D2E ; fonction 0xC5CD de la version PC, que ce code remplace).
#include <algorithm>

#include "game.hpp"
#include "logic/legacy.hpp"

namespace maupiti {

using namespace legacy;

namespace {

constexpr int kTooDark = 0x1C3;                     // narration
constexpr int kFirstPlace = 0x91, kLostHim = 0x8F, kLostHer = 0x90;     // groupe de textes de l'interface
constexpr int kLeft = 8, kRight = 0x77, kPersonTop = 0x4D, kPersonBottom = 0x64, kPlayerTop = 0xA8, kPlayerBottom = 0xBE;
enum Marker { kPersonMarker, kPlayerMarker };
enum Choice { kContinue = 1, kGiveUp = 2 };

// sur la grève et les sentiers, on ne suit personne dans le noir
bool outdoors(int room) { return room > 8 && room < 16; }
bool dark(int hour) { return hour > 20 || hour < 6; }

}  // namespace

// Pose un marqueur sur un lieu, ou l'y fait aller depuis le précédent ; rend le n° du lieu sur la carte
int Game::mark(int marker, int room, bool moving) {
    const int place = room - (room > 18) - (room > 23);
    const LogicTables& t = pack_.tables();
    const int x = 7 * marker + t.byte(0x101, 2 * (place - 1)), y = 2 * marker + t.byte(0x101, 2 * (place - 1) + 1);
    const int from_x = moving ? -1 : x, from_y = moving ? -1 : y;
    call_service(17, {0, marker, 0, 0, from_x < 0 ? -1 : 0, from_x, from_y < 0 ? -1 : 0, from_y, 0, x, 0, y});
    return place;
}

void Game::hide_marks() {
    for (const int marker : {kPersonMarker, kPlayerMarker}) call_service(17, {0, marker, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0});
}

// Le personnage se retourne : de plus en plus probable à mesure que la filature dure
bool Game::turns_round(int steps) {
    if (steps == 1) return host_.random(1, 6) == 5;
    if (steps >= 5) return host_.random(1, steps) != steps;
    const int roll = host_.random(1, 5);
    return (steps == 2 && roll == 5) || (steps == 3 && roll > 3) || (steps == 4 && roll > 2);
}

// « Continuer » ou « Arrêter » ; le bouton droit répète le dernier choix
logic::Task<int> Game::tail_choice() {
    const LogicTables& t = pack_.tables();
    set_ds16(kTailChoice, 0);
    while (true) {
        const auto in = host_.read_input();
        set_ds16(kMouseX, in.x);
        set_ds16(kMouseY, in.y);
        if (in.button == 2 && ds16(kLastTailChoice)) co_return kContinue;
        if (in.button && in.y < 0x0C)
            for (const int k : {kContinue, kGiveUp}) {
                const int left = t.word(0xF6, 2 * (k - 1));
                if (in.x > left && in.x < left + t.word(0xF6, 2 * (k - 1) + 1)) co_return k;
            }
        co_await bridge_.next_slice();
    }
}

logic::Task<Game::Tail> Game::tail(int person) {
    const LogicTables& t = pack_.tables();
    if (person == ds16(kSuspicious)) co_return Tail::Suspicious;
    GameState s = live();
    const int start = s.room;
    if (dark(ds16(kHour)) && outdoors(start)) {
        effect_sound(0x3F);
        call_service(22, {});
        leave_hiding();
        message(kTooDark);
        call_service(37, {});
        co_return Tail::Over;
    }

    // la carte
    call_service(22, {});
    const int mouse_x = host_.read_input().x;
    clear_text();
    leave_hiding();
    s = live();
    s.last_visit[start - 1] = s.half_hour;
    set_live(s);
    const int time = ticks();
    const uint32_t work = ds32(kWork);
    clear_menu_bar();
    call_service(13, {hi(work), lo(work), 0, 3, 0, 0x0B, 0, 0x104, 0, 0xC4});
    call_service(47, {});
    draw_map(person);
    call_service(46, {0, s.half_hour});
    mouse_bounds(mouse_x, 0, 0, 0, 0x12E, 0x0C);
    const auto map = work_;         // fond des deux noms de lieux
    auto erase = [&](int top, int bottom) {
        for (int y = top; y <= bottom; ++y)
            std::copy_n(map.begin() + y * kScreenW + kLeft, kRight - kLeft + 1, work_.begin() + y * kScreenW + kLeft);
    };
    call_service(37, {});
    mark(kPersonMarker, start, false);
    mark(kPlayerMarker, start, false);
    set_ds16(kLastTailChoice, 0);

    bool caught = false, ended = false, stayed = true;    // stayed : ni l'un ni l'autre n'a encore quitté le lieu
    int there = start, place = 0;
    for (int steps = 0;;) {
        caught |= turns_round(steps);
        if (stayed) caught = false;
        s = live();
        ++s.half_hour;
        set_live(s);
        clock({.now = true, .hourly = true});
        if (ds8(kEnd)) break;
        erase(kPersonTop, kPersonBottom);
        erase(kPlayerTop, kPlayerBottom);
        s = live();
        there = person_room(s.half_hour, person);
        stayed &= there == start;
        if (dark(ds16(kHour)) && outdoors(there)) caught = true;
        call_service(22, {});
        place = mark(kPersonMarker, there, true);
        if (!caught) {
            label(kFirstPlace + place, false, 0x6E, 9, kPersonTop);
            transition(1, 5, 0, kLeft, kPersonTop, kRight, kPersonBottom);
        }
        s.room = static_cast<int16_t>(t.lookout(there));
        set_live(s);
        stayed &= s.room == start;
        if (dark(ds16(kHour)) && outdoors(s.room)) caught = true;
        place = mark(kPlayerMarker, s.room, true);
        label(kFirstPlace + place, false, 0x6E, 9, kPlayerTop);
        transition(1, 5, 0, kLeft, kPlayerTop, kRight, kPlayerBottom);
        call_service(37, {});
        if (caught) break;
        clock({.now = true, .hourly = true, .full_dial = true, .shown = true, .energy = true, .energy_shown = true});
        if (ds8(kEnd)) caught = ended = true;
        if (++steps == 1) show_titles(Titles::Tail);
        const int choice = ds8(kEnd) ? 0 : co_await tail_choice();
        set_ds16(kTailChoice, choice);
        set_ds16(kLastTailChoice, choice);
        if (caught || choice == kGiveUp) break;
    }

    Tail result = Tail::Over;
    if (caught) {
        erase(kPersonTop, kPersonBottom);
        const int room = live().room;
        if ((ds16(kHour) < 21 && there != room && outdoors(there)) || ended) {      // perdu de vue
            clear_menu_bar();
            call_service(17, {0, kPersonMarker, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0});
            label(person < 3 ? kLostHer : kLostHim, false, 0x6E, 9, kPersonTop);
            transition(1, 5, 0, kLeft, kPersonTop, kRight, 0x5B);
            co_await wait_click(true);
        } else {
            label(kFirstPlace + place, false, 0x6E, 9, kPersonTop);
            transition(1, 5, 0, kLeft, kPersonTop, kRight, kPersonBottom);
            set_ds16(kSuspicious, person);
            s = live();
            s.confidence -= 2;
            set_live(s);
            result = Tail::Caught;
        }
    }
    hide_marks();
    call_service(51, {0, 5});
    if (result == Tail::Over || ds8(kEnd)) leave_map();
    set_ticks(time);
    co_return result;
}

// Retour au décor du lieu où la filature a mené
void Game::leave_map() {
    call_service(22, {});
    draw_frame(true);
    draw_room(Reveal::None);
    set_ds16(kShownDay, -1);
    clock({.now = true, .hourly = true, .full_dial = true, .energy = true, .extras = true});
    free_mouse();
    if (ds8(kEnd)) empty_panel();
    else call_service(47, {});
    open_screen();
    if (!ds8(kEnd)) call_service(46, {0, live().half_hour});
    set_cursor(3, 5);
    set_ds8(kOwnerHere, 0);
    call_service(37, {});
}

logic::Task<> Game::tail_from_menu(int person, uint32_t result) {
    const Tail r = co_await tail(person);
    host_.cpu().ww(result, static_cast<uint16_t>(r));   // 1 : il vous interpelle, 2 : il se méfie déjà
}

}  // namespace maupiti
