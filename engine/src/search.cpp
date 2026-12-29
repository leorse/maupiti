// Fouille : meubles, cachettes du décor et objets posés par terre, un objet à la fois (« Continuer, Agir, Arrêter »).
// Même déroulement que la version Atari (fonctions 0x849C, 0x8613, 0x5B5C et 0x4D04 de la version PC).
#include <algorithm>

#include "game.hpp"
#include "logic/legacy.hpp"

namespace maupiti {

using namespace legacy;

namespace {
constexpr int kNothingFound = 2, kDone = 4, kGroundBag = 8, kHandsFull = 0x13D;
constexpr int kContinue = 0, kAct = 1, kStop = 2;
constexpr int kRead = 1, kTake = 2, kLook = 3, kSmell = 4, kTouch = 5;
// objets à regarder de plus près, et objets dont une suite de pressions ouvre une cachette (n° de bloc)
constexpr int kLetter = 0x18, kEnvelope = 0x20, kCasket = 0x28, kStatuette = 0x31;
constexpr int kCasketMarks = 0x1E0, kStatuetteMarks = 0x1E5;
}  // namespace

int16_t& Game::place(GameState& s, Place where, int index, int slot) const {
    return where == Place::Container ? s.containers[index][slot] : where == Place::Hideout ? s.hideouts[index][slot]
                                                                                            : s.ground[index][slot];
}

logic::Task<> Game::search_zone(int zone, bool scenery) {
    const LogicTables& t = pack_.tables();
    GameState s = live();
    const auto answer = t.reply(Verb::Search, scenery, s.room, zone);
    const auto boxes = t.containers(s.room, scenery);
    const auto box = std::find_if(boxes.begin(), boxes.end(), [&](const auto& c) { return c.zone == zone; });
    if (answer.index < 0 || box == boxes.end()) { say(0, kNarration, answer.text, true); co_return; }
    set_ds16(kContainer, box->index);
    const Place where = scenery ? Place::Hideout : Place::Container;
    bool found = false;
    for (int slot = 0; slot < 5 && (slot == 0 || !ds8(kOwnerHere)); ++slot) {
        s = live();
        const int object = place(s, where, box->index, slot);
        set_ds16(kFound + 2 * slot, object);
        if (object == -1) continue;
        call_service(22, {});
        if (!found) {
            effect_sound(host_.random(0x43, 0x44));
            search_sound_ = true;
            panel(answer.text, true);
            found = true;
        }
        show_item(object, true);
        call_service(37, {});
        if (co_await object_dialog(where, box->index, slot) == kStop) break;
    }
    if (ds8(kOwnerHere)) co_return;
    if (found) close_panel();
    else say(-1, kNarration, kNothingFound, true);
}

logic::Task<> Game::search_ground() {
    const int room = live().room;
    bool found = false;
    for (int slot = 0; slot < 5; ++slot) {
        const int object = live().ground[room - 1][slot];
        if (object == -1) continue;
        call_service(22, {});
        if (!found) panel(kGroundBag, true);
        found = true;
        show_item(object, true);
        call_service(37, {});
        if (co_await object_dialog(Place::Ground, room - 1, slot) == kStop) break;
    }
    if (found) close_panel();
    else message(kNothingFound);
}

logic::Task<int> Game::object_dialog(Place where, int index, int slot) {
    const LogicTables& t = pack_.tables();
    int left[3], right[3];
    for (int k = 0; k < 3; ++k) {
        left[k] = t.word(0x10C, 2 * k);
        right[k] = left[k] + t.word(0x10C, 2 * k + 1);
    }
    const int menu_x = left[kAct], menu_right = menu_x + t.byte(0x102, 0x0A), menu_top = 0x0C, menu_bottom = 0x48;
    Patch behind;                                   // fond du menu « Agir » déroulé
    auto restore = [&]() { put_back(behind, true); };
    int choice = -1, step = 0;
    while (true) {
        set_ds16(kButton, -1);
        set_ds16(kAction, -1);
        logic::Host::Input in;
        while (true) {
            clock({.hourly = true, .shown = true, .extras = true, .noises = true});
            if (!ds8(kEnd)) {
                in = host_.read_input();
                set_ds16(kMouseX, in.x);
                set_ds16(kMouseY, in.y);
                int over = -1;
                if (in.y < 0x0C)
                    for (int k = 2; k >= 0; --k)
                        if (in.x > left[k] && in.x < right[k]) over = k;
                if (over >= 0) {
                    if (over == kAct && ds16(kButton) != kAct) {
                        behind = keep(menu_x, menu_top, menu_right, menu_bottom);
                        menu_list(menu_texts(0xF8, 0, 5), kInterfaceTexts, menu_x, menu_top);
                    } else if (over != kAct && ds16(kButton) == kAct) {
                        restore();
                    }
                    set_ds16(kButton, over);
                }
            }
            if (in.button || ds8(kEnd) || ds8(kOwnerHere)) break;
            co_await bridge_.next_slice();
        }
        if (ds16(kButton) == kAct) restore();
        if (ds8(kEnd) || ds8(kOwnerHere)) co_return choice;

        if (in.button == 2) {                       // bouton droit : comme la fois précédente
            if (ds16(kLastButton) != -1) set_ds16(kButton, ds16(kLastButton));
            if (ds16(kLastAction) != -1) set_ds16(kAction, ds16(kLastAction));
        }
        choice = ds16(kButton);
        if (choice == kAct) {
            if (in.button != 2) {
                if (in.x >= menu_x && in.x <= menu_right && in.y >= menu_top)
                    for (int k = 5; k >= 1; --k)
                        if (in.y >= 12 * k && in.y <= 12 * k + 12) set_ds16(kAction, k);
                if (ds16(kAction) != -1) set_ds16(kLastAction, ds16(kAction));
            }
            const int action = ds16(kAction);
            GameState s = live();
            const int object = place(s, where, index, slot);
            s.find_clues(t, object);
            set_live(s);
            if (action == kRead && co_await read_object(object, true)) {
                call_service(22, {});
                show_item(object, false);
                redraw_room(false);
                show_titles(Titles::Search);
                call_service(37, {});
            }
            if (action == kTake) {
                s = live();
                const int money = t.money(object);
                if (!money && !s.free_hand()) {
                    s.confidence = static_cast<int16_t>(s.confidence - 2);
                    set_live(s);
                    message(kHandsFull);
                } else {
                    if (money) {
                        --s.confidence;
                        s.money = static_cast<int16_t>(s.money + money);
                    } else {
                        s.hand = static_cast<int16_t>(object);
                        s.learn(t, 0x1C2, object);
                    }
                    place(s, where, index, slot) = -1;
                    set_live(s);
                    if (!money) name_hand();
                    choice = kContinue;
                    message(kDone);
                }
            }
            if (action == kLook) {
                const int text = t.description(LogicTables::Look, object);
                const bool closer = object == kLetter || object == kEnvelope;
                say(3, kNarration, text, !closer);
                if (closer) co_await look_closer(object);
            }
            if (action == kSmell) message(t.description(LogicTables::Smell, object));
            if (action == kTouch) {
                call_service(51, {0, 10});
                const int start = ticks();
                set_cursor(6, 5);
                mouse_bounds(0x113, 0xAF, 0xFB, 0x95, 0x12D, 0xC3);
                do {
                    in = host_.read_input();
                    set_ds16(kMouseX, in.x);
                    set_ds16(kMouseY, in.y);
                    if (in.button != 1) co_await bridge_.next_slice();
                } while (in.button != 1);
                set_ds16(kMouseX, in.x + 14);       // bout du doigt
                call_service(22, {});
                if (!ds8(kEnd)) {
                    say(-1, kNarration, t.description(LogicTables::Touch, object), true);
                    if (object == kCasket) touch_mark(kCasketMarks, where, index, slot, object, step);
                    else if (object == kStatuette) touch_mark(kStatuetteMarks, where, index, slot, object, step);
                }
                set_cursor(3, 5);
                mouse_bounds(0xC8, 0x64, 0, 0, 0x131, 0xC7);
                call_service(37, {});
                set_ticks(start);
            }
        }
        set_ds16(kLastButton, ds16(kButton));
        if (choice == kContinue || choice == kStop || ds8(kEnd) || ds8(kOwnerHere)) co_return choice;
    }
}

// Objet à secret : presser ses marques dans l'ordre l'ouvre, il devient un autre objet
void Game::touch_mark(int marks, Place where, int index, int slot, int object, int& step) {
    // [largeur][hauteur][marques - 1][longueur - 1][nouvel objet] [x] [y] [suite] [textes]
    const LogicTables& t = pack_.tables();
    const int width = t.byte(marks, 0), height = t.byte(marks, 1), last_mark = t.byte(marks, 2), last = t.byte(marks, 3);
    const int inside = t.byte(marks, 4), cell = t.byte(0xC5, object);
    const int x0 = (5 - cell % 6) * 0x33 + 10, y0 = (3 - cell % 24 / 6) * 0x2F + 8;     // case de l'objet sur sa planche
    const int x = ds16(kMouseX), y = ds16(kMouseY);
    auto on = [&](int mark) {
        const int mx = x0 + t.word(marks + 1, mark), my = y0 + t.byte(marks + 2, mark);
        return x >= mx && x <= mx + width && y >= my && y <= my + height;
    };
    if (on(t.byte(marks + 3, step))) ++step;
    else
        for (int m = 0; m <= last_mark; ++m)
            if (on(m)) step = 0;
    if (step <= last) return;
    bank_sound(host_.random(0x48, 0x49));
    GameState s = live();
    place(s, where, index, slot) = static_cast<int16_t>(inside);
    set_live(s);
    show_item(inside, true);
    say(-1, kNarration, t.word(marks + 4, last), true);
    s = live();
    s.find_clues(t, inside);
    set_live(s);
}

logic::Task<> Game::look_closer(int object) {
    const int start = ticks();
    call_service(22, {});
    show_item_on_paper(object, false);
    load_image(3, object == kLetter ? 4 : 5);
    clear_menu_bar();
    draw_logic_image(ds32(kLoaded));
    call_service(48, {});
    transition(0, 4, -1, 4, 0x0C, 0x13B, 0xC2);
    call_service(37, {});
    co_await wait_click(false);
    call_service(45, {});
    call_service(22, {});
    show_item(object, false);
    redraw_room(false);
    show_titles(Titles::Search);
    call_service(37, {});
    set_ticks(start);
}

}  // namespace maupiti
