// Actions du joueur (menu « Actions »), objets portés et menu « Self ». Même déroulement que la version Atari
// (archive 6, $D4A0 et suivantes ; fonctions 0x9D70 à 0xD801 de la version PC, que ce code remplace).
#include <algorithm>
#include <cstdlib>

#include "game.hpp"
#include "jukebox.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {

// textes de narration (valeurs de la logique)
enum Text {
    kNothingFound = 2, kDone = 4, kGroundBag = 8, kAlreadyTaken = 0x43, kLocked = 0x67, kPutDown = 0xDA, kNoWay = 0xF9,
    kGoingRound = 0xFD, kNoEffect = 0x100, kCannotHide = 0x117, kGroundFull = 0x13C, kHandsFull = 0x13D,
    kBoxFull = 0x13E, kNothingInHand = 0x140, kJarEmpty = 0x150, kYourHand = 0x1B9, kMealsPlace = 0x1C0,
    kSleepElsewhere = 0x1C1, kMealsHours = 0x1C2
};
constexpr int kDiningRoom = 2, kCabin = 26, kFonts = 30;
constexpr int kFirstArchive = 30;                   // archives d'images : après les 30 lieux
constexpr int kFirstJarPlace = 0xFA;                // objets 0xFB à 0xFD : le bénitier posé sur le support 1 à 3

}  // namespace

// --- outils ---

void Game::bank_sound(int n) {
    sound([n](AtariMusic& m) { m.call(0x148, static_cast<unsigned>(n)); });
}

void Game::effect_sound(int n) {
    sound([n](AtariMusic& m) { m.call(0x144, static_cast<unsigned>(n)); });
}

void Game::begin_action(bool redraw_line) {
    call_service(22, {});
    clear_text();
    if (redraw_line) show_action();
    leave_hiding();
    call_service(37, {});
}

logic::Task<> Game::clock_half_hour() {
    set_ds16(0x168, ds16(0x168) + 1);
    co_await clock_and_noises(kWholeClock);
}

// Redessine le lieu après une image plein écran ; la plupart restent alors sans musique
void Game::redraw_room(bool ground) {
    const int room = live().room;
    draw_room(Reveal::Room, room == 9 || room == 10, ground);
}

void Game::load_image(int resource, int image) {
    host_.load_resource(kFirstArchive + resource, image, ds32(kLoaded));
}

// Attend un clic ; `briefly` : pas plus d'une minute de l'horloge des actions
logic::Task<> Game::wait_click(bool briefly) {
    set_cursor(4, 5);
    const int start = ticks();
    while (true) {
        const auto in = host_.read_input();
        if (in.button || (briefly && static_cast<uint16_t>(ticks() - start) > 30)) co_return;
        co_await runner_.next_slice();
    }
}

int Game::reply(Verb v, bool scenery, int zone, bool open_changes) {
    // un meuble ouvert ne répond plus que par le texte ordinaire
    const LogicTables& t = pack_.tables();
    const GameState s = live();
    const auto zones = t.openables(s.room);
    const auto it = std::find(zones.begin(), zones.end(), zone);
    const bool opened = open_changes && it != zones.end() && s.open[s.room - 1][it - zones.begin()];
    return t.reply(v, scenery, s.room, opened ? -1 : zone).text;
}

logic::Task<bool> Game::refuse(LogicTables::Refusal action, int zone) {
    const int text = pack_.tables().refusal(action, live().room, zone);
    if (text >= 0) message(text);
    co_return text >= 0;
}

bool Game::locked() {
    const LogicTables& t = pack_.tables();
    const GameState s = live();
    const int key = t.box_key(s.room, s.reachable(t, s.room, ds16(kFurniture)), s.half_hour);
    if (key < 0 || (key != 0xFF && s.carries(key))) return false;
    if (key != 0xFF) bank_sound(0x34);
    return true;
}

void Game::apply_effects(LogicTables::Effect effect, int zone) {
    GameState s = live();
    s.apply(pack_.tables(), pack_.tables().effects(effect, s.room, zone));
    set_live(s);
}

void Game::draw_logic_image(uint32_t at, int right, int down, uint32_t colours) {
    const uint32_t buffer = ds32(kBuffer), work = ds32(kWork);
    call_service(14, {hi(colours), lo(colours), hi(buffer), lo(buffer), hi(at), lo(at), right < 0 ? -1 : 0, right, down < 0 ? -1 : 0, down,
                      hi(work), lo(work)});
}

uint32_t Game::block_at(int n) { return ds32(kTables) + host_.be16(ds32(kTables) + 2 * static_cast<uint32_t>(n)); }

Game::Slice Game::slice(int sizes, int k) {
    const uint32_t table = ds32(kTables), at = table + host_.be16(table + 2 * sizes);
    Slice s{0, host_.be16(at + 2 * k)};
    for (int i = 0; i < k; ++i) s.offset += host_.be16(at + 2 * i);
    return s;
}

void Game::show_scene() { flip(4, 0x0C, 0x103, 0xAE); }

void Game::open_zone(int zone, LogicTables::Effect effect) {
    const LogicTables& t = pack_.tables();
    GameState s = live();
    const int k = t.openable(s.room, zone);
    if (k < 0) return;
    s.open[s.room - 1][k] = 1;
    set_live(s);
    draw_logic_image(ds32(kOpenImages) + slice(0x12B, k + ds16(kFirstOpenable)).offset - ds32(kOpenBase));
    show_scene();
    apply_effects(effect, zone);
}

void Game::name_bag() {
    const GameState s = live();
    for (int k = 0; k < static_cast<int>(s.bag.size()); ++k)
        host_.set_be16(ds32(kBagNames) + 2 * k, static_cast<uint16_t>(pack_.tables().byte(0xC6, s.bag[k])));
    name_hand();
}

void Game::name_hand() { host_.set_be16(ds32(kHandName), static_cast<uint16_t>(pack_.tables().beyond(0xC6, live().hand))); }

// Reflet animé d'un objet visible : image et position (-1 : aucun)
void Game::set_glint(int slot, int takeable) {
    const LogicTables& t = pack_.tables();
    uint32_t image = 0xFFFFFFFF;
    if (takeable >= 0) {
        const auto s = slice(0x134, takeable);
        if (!s.size) return;
        image = ds32(kGlints) + s.offset - ds32(kGlintBase);
        host_.set_be16(ds32(kGlintX) + 2 * slot, static_cast<uint16_t>(t.word(0x135, takeable)));
        host_.set_be16(ds32(kGlintY) + 2 * slot, static_cast<uint16_t>(t.word(0x136, takeable)));
    }
    host_.set_be16(ds32(kGlintImage) + 4 * slot, static_cast<uint16_t>(hi(image)));
    host_.set_be16(ds32(kGlintImage) + 4 * slot + 2, static_cast<uint16_t>(lo(image)));
}

void Game::show_placed(int takeable) {
    const LogicTables& t = pack_.tables();
    const int first = t.first_takeable(live().room);
    draw_logic_image(ds32(kPlacedImages) + slice(0x132, takeable).offset - slice(0x132, first).offset);
    show_scene();
}

// --- actions sur le décor ---

logic::Task<> Game::press() {
    begin_action();
    co_await pick_zone();
    if (ds8(kEnd)) co_return;
    if (const int zone = ds16(kScenery); zone >= 0) {
        message(reply(Verb::Press, true, zone));
        co_await event(Event::PressScenery, zone);
        co_return;
    }
    const int zone = ds16(kFurniture);
    int text = kLocked;
    if (!locked()) {
        text = reply(Verb::Press, false, zone, true);
        if (pack_.tables().opened_by(Verb::Press, live().room, zone)) {
            const int sound = host_.random(0x49, 0x4B);
            bank_sound(sound == 0x49 ? 0x48 : sound);
            open_zone(zone, LogicTables::OnPress);
        }
        co_await event(Event::Press, zone);
    }
    message(text);
}

logic::Task<> Game::lift() {
    begin_action();
    co_await pick_zone();
    if (ds8(kEnd)) co_return;
    if (const int zone = ds16(kScenery); zone >= 0) {
        message(reply(Verb::Lift, true, zone));
        co_return;
    }
    const int zone = ds16(kFurniture);
    int text = kLocked;
    if (!locked()) {
        text = reply(Verb::Lift, false, zone, true);
        if (pack_.tables().opened_by(Verb::Lift, live().room, zone)) {
            const int sound = host_.random(0x49, 0x4B);
            bank_sound(sound == 0x49 ? 0x48 : sound);
            open_zone(zone, LogicTables::OnLift);
        }
    }
    message(text);
}

logic::Task<> Game::turn() {
    begin_action();
    co_await pick_zone();
    if (ds8(kEnd)) co_return;
    if (const int zone = ds16(kScenery); zone >= 0) {
        message(reply(Verb::Turn, true, zone));
        co_await event(Event::TurnScenery, zone);
        co_return;
    }
    const int zone = ds16(kFurniture);
    int text = kLocked;
    if (live().room == kFonts) {                    // vider un bénitier
        apply_effects(LogicTables::OnTurn, zone);
        text = co_await event(Event::Turn, zone) ? kGoingRound : kJarEmpty;
        if (ds8(kWon)) co_return;
    } else if (!locked()) {
        text = reply(Verb::Turn, false, zone, true);
        if (pack_.tables().opened_by(Verb::Turn, live().room, zone)) {
            const int sound = host_.random(0x49, 0x4B);
            bank_sound(sound == 0x49 ? 0x48 : sound);
            open_zone(zone, LogicTables::OnTurn);
        }
        co_await event(Event::Turn, zone);
    }
    message(text);
}

logic::Task<> Game::open() {
    begin_action();
    co_await pick_zone();
    if (ds8(kEnd)) co_return;
    const LogicTables& t = pack_.tables();
    const int zone = ds16(kFurniture);
    const GameState s = live();
    const int k = t.openable(s.room, zone);
    int text = reply(Verb::Open, false, zone);
    if (k >= 0) {
        if (s.open[s.room - 1][k] && co_await refuse(LogicTables::AlreadyOpen, zone)) co_return;
        if (locked()) text = kLocked;
        else if (!t.opened_by(Verb::Press, s.room, zone) && !t.opened_by(Verb::Lift, s.room, zone) &&
                 !t.opened_by(Verb::Turn, s.room, zone)) {
            if (co_await event(Event::Open, zone)) open_zone(zone, LogicTables::OnOpen);
            else text = kNoEffect;
        }
    }
    message(text);
}

logic::Task<> Game::close() {
    begin_action();
    co_await pick_zone();
    if (ds8(kEnd)) co_return;
    const LogicTables& t = pack_.tables();
    const int zone = ds16(kFurniture);
    GameState s = live();
    if (const int k = t.openable(s.room, zone); k >= 0) {
        if (!s.open[s.room - 1][k] && co_await refuse(LogicTables::AlreadyClosed, zone)) co_return;
        s = live();
        s.open[s.room - 1][k] = 0;
        set_live(s);
        draw_logic_image(ds32(kClosedImages) + slice(0x12C, k + ds16(kFirstOpenable)).offset - ds32(kClosedBase));
        show_scene();
        co_await event(Event::Close, zone);
        apply_effects(LogicTables::OnClose, zone);
    }
    message(reply(Verb::Close, false, zone));
}

logic::Task<> Game::search() {
    begin_action();
    const bool ground = co_await pick_zone();
    if (ds8(kEnd)) co_return;
    GameState s = live();                           // on se méfie de qui fouille devant témoin, plus encore chez lui
    s.confidence = static_cast<int16_t>(s.confidence - (ds8(kOwnerHere) ? 3 : ds16(kPresent) ? 1 : 0));
    set_live(s);
    if (ground) { co_await search_ground(); co_return; }
    if (const int zone = ds16(kScenery); zone >= 0) {
        if (!co_await refuse(LogicTables::SearchRefused, zone)) co_await search_zone(zone, true);
        co_return;
    }
    const int zone = ds16(kFurniture), k = pack_.tables().openable(s.room, zone);
    const bool closed = k >= 0 && !s.open[s.room - 1][k] && co_await refuse(LogicTables::SearchClosed, zone);
    if (!closed) co_await search_zone(zone, false);
    apply_effects(LogicTables::OnSearch, zone);
}

logic::Task<> Game::read() {
    begin_action();
    co_await pick_zone(Pick::Background);
    if (ds8(kEnd)) co_return;
    const LogicTables& t = pack_.tables();
    const int zone = ds16(kScenery), text = reply(Verb::Read, true, zone);
    if (zone >= 0) {
        if (!co_await event(Event::Read, zone)) co_return;
        if (const auto doc = t.document(live().room, zone); doc.image >= 0) {
            const int start = ticks();
            load_image(3, doc.image);
            call_service(22, {});
            show_hand();
            draw_logic_image(ds32(kLoaded));
            if (doc.text >= 0) {
                const int group = text_base(ds32(kTextTables) + kEndTexts);
                this->text(group + doc.text - 1, 0x1E, 0x1E, 0xC2, 1, vga_color(0), 0x0A);
            }
            transition(1, 4, -2, 4, 0x0C, 0x13B, 0xAE);
            call_service(37, {});
            co_await wait_click(false);
            redraw_room(true);
            set_ticks(start);
        }
    }
    message(text);
}

logic::Task<> Game::observe() {
    const LogicTables& t = pack_.tables();
    const GameState s = live();
    int text = ds8(kHidden) ? t.observation(s.room, s.half_hour, true) : -1;
    if (text < 0) text = t.observation(s.room, s.half_hour, false);
    if (text < 0) text = host_.random(0x62, 0x67);
    say(3, kObservations, text, true);
    co_return;
}

logic::Task<> Game::smell() {
    begin_action();
    co_await pick_zone();
    if (!ds8(kEnd)) message(reply(Verb::Smell, false, ds16(kFurniture)));
}

logic::Task<> Game::probe() {
    begin_action();
    co_await pick_zone();
    if (ds8(kEnd)) co_return;
    if (const int zone = ds16(kScenery); zone >= 0) {
        message(reply(Verb::Probe, true, zone));
    } else if (const int seat = ds16(kFurniture); co_await event(Event::Probe, seat)) {
        message(reply(Verb::Probe, false, seat, true));
        apply_effects(LogicTables::OnProbe, seat);
    }
}

// Regarder à la loupe : le voisinage du point montré, deux fois plus grand, dans un cadre
logic::Task<> Game::look() {
    begin_action();
    co_await pick_zone(Pick::Lens);
    if (ds8(kEnd)) co_return;
    const int scenery = ds16(kScenery), x = ds16(kMouseX), y = ds16(kMouseY);
    const int text = scenery >= 0 ? reply(Verb::Look, true, scenery) : reply(Verb::Look, false, ds16(kFurniture), true);
    if (x <= 4 || x >= 0x103 || y <= 0x0C || y >= 0xAF) { message(text); co_return; }

    call_service(22, {});
    say(-1, kNarration, text, true);
    // 30 x 16 points autour du point, ramenés dans le décor
    const int left = std::max(x - 15, 4) + std::min(0, 0x103 - x - 15), right = std::min(x + 15, 0x103) + std::max(0, 15 - (x - 4));
    const int top = std::max(y - 8, 0x0C) + std::min(0, 0xAF - y - 8), bottom = std::min(y + 8, 0xAF) + std::max(0, 8 - (y - 0x0C));
    const int at_x = std::clamp(left - 15, 2, 0xC6), at_y = std::clamp(top - 7, 0x0C, 0x8A);
    const int x1 = at_x - 2, y1 = at_y - 2, x2 = at_x + 0x5A, y2 = at_y + 0x3C;
    const uint32_t buffer = ds32(kBuffer), work = ds32(kWork), lens = ds32(kLens);
    const uint32_t free = buffer + call_service(36, {0, 0, hi(work), lo(work), hi(buffer), lo(buffer), 0, x1, 0, y1, 0, x2, 0, y2});
    call_service(20, {0, at_y, 0, at_x, 0, bottom, 0, right, 0, top, 0, left, hi(free), lo(free), hi(work), lo(work)});
    call_service(14, {0, 0, hi(free), lo(free), hi(lens), lo(lens), 0, x1, 0, y1, hi(work), lo(work)});
    transition(1, 5, 0, x1, y1, x2, y2);
    call_service(37, {});
    co_await wait_click(true);
    call_service(22, {});
    call_service(36, {0, 1, hi(buffer), lo(buffer), hi(work), lo(work), 0, x1, 0, y1, 0, x2, 0, y2});
    transition(1, 5, 0, x1, y1, x2, y2);
    call_service(36, {0, 1, hi(buffer), lo(buffer), 0, 0, 0, x1, 0, y1, 0, x2, 0, y2});
    call_service(37, {});
}

// --- objets ---

logic::Task<> Game::take() {
    begin_action();
    co_await pick_zone();
    if (ds8(kEnd)) co_return;
    const LogicTables& t = pack_.tables();
    const int zone = ds16(kFurniture);
    GameState s = live();
    const auto answer = t.reply(Verb::Take, false, s.room, zone);
    const auto items = t.takeables(s.room);
    const auto it = std::find_if(items.begin(), items.end(), [&](const auto& k) { return k.zone == zone; });
    int text = answer.text;
    if (answer.index < 0 || it == items.end() || it->fixed) {
    } else if (s.takeables[it->id] != 0) {
        text = kAlreadyTaken;
    } else {
        const int first = t.first_takeable(s.room), id = it->id, object = it->object, money = t.money(object);
        bool taken = true, silent = false;
        if (money) {
            s.money = static_cast<int16_t>(s.money + money);
            set_live(s);
        } else if (!s.free_hand()) {
            text = kHandsFull;
            taken = false;
        } else {
            set_live(s);
            if (object > kFirstJarPlace) silent = !co_await event(Event::Take, object);
            if (!silent) {
                effect_sound(0x37);
                s = live();
                s.hand = static_cast<int16_t>(object);
                s.learn(t, 0x1C2, object);
                s.find_clues(t, object);
                s.apply(t, t.effects(LogicTables::OnTake, s.room, zone));
                set_live(s);
                name_hand();
            }
        }
        if (taken) {
            if (object < kFirstJarPlace) co_await event(Event::Take, zone);
            s = live();
            s.takeables[id] = 2;
            set_live(s);
            set_glint(id - first, -1);
            if (slice(0x133, id).size || s.room == kFonts) {
                draw_logic_image(ds32(kTakenImages) + slice(0x133, id).offset - slice(0x133, first).offset);
                show_scene();
            }
        }
        if (silent) text = -1;
    }
    show_hand();
    if (text >= 0) message(text);
}

logic::Task<> Game::put() {
    if (live().hand == -1) { message(kNothingInHand); co_return; }
    begin_action();
    co_await pick_zone();
    const LogicTables& t = pack_.tables();
    const int zone = ds16(kFurniture);
    GameState s = live();
    int text = -1;
    const int k = ds8(kEnd) ? -1 : t.openable(s.room, zone);
    if (ds8(kEnd)) {
    } else if (k >= 0 && !s.open[s.room - 1][k] && co_await refuse(LogicTables::PutClosed, zone)) {
    } else {
        const auto answer = t.reply(Verb::Put, false, s.room, zone);
        const auto boxes = t.containers(s.room, false);
        const auto box = std::find_if(boxes.begin(), boxes.end(), [&](const auto& c) { return c.zone == zone; });
        if (answer.index < 0) {
            text = answer.text;
        } else if (box != boxes.end()) {            // dans un meuble
            set_ds16(kContainer, box->index);
            auto& inside = s.containers[box->index];
            const auto room = std::find(inside.begin(), inside.end(), int16_t{-1});
            text = room == inside.end() ? static_cast<int>(kBoxFull) : answer.text;
            if (room != inside.end()) {
                *room = s.hand;
                s.hand = -1;
                set_live(s);
            }
        } else if (const int wanted = t.accepts(answer.index); wanted == LogicTables::Nothing) {
        } else if (wanted == t.category(s.hand)) {  // à sa place dans le décor
            if (co_await event(Event::Give, zone, wanted)) {
                const auto items = t.takeables(s.room);
                const auto it = std::find_if(items.begin(), items.end(), [&](const auto& i) { return i.object == s.hand; });
                text = kNoWay;
                if (it != items.end()) {
                    const int seat = s.reachable(t, s.room, it->zone);
                    if (t.toggle(s.room, seat) >= 0 && s.zone_active(t, s.room, seat)) apply_effects(LogicTables::OnPut, seat);
                    co_await event(Event::Put, zone, s.hand);
                    if (slice(0x132, it->id).size) {
                        text = -1;
                        bank_sound(host_.random(0x4A, 0x4B));
                        show_placed(it->id);
                        message(answer.text);
                        s = live();
                        s.hand = -1;
                        s.takeables[it->id] = 0;
                        set_live(s);
                        set_glint(it->id - t.first_takeable(s.room), it->id);
                        apply_effects(LogicTables::OnPut, zone);
                    }
                }
            }
        } else if (wanted != LogicTables::Jars || co_await event(Event::PutJar, zone, s.hand)) {
            text = kNoWay;
        }
    }
    if (text >= 0) message(text);
    show_hand();
}

logic::Task<> Game::drop() {
    GameState s = live();
    if (s.hand == -1) { message(kNothingInHand); show_hand(); co_return; }
    const LogicTables& t = pack_.tables();
    const auto items = t.takeables(s.room);
    const auto it = std::find_if(items.begin(), items.end(), [&](const auto& i) { return i.object == s.hand; });
    bool on_ground = true;
    if (it != items.end() && t.byte(0xC2, it->id) < 0xFE) {            // il était visible ici : il reprend sa place
        const int seat = s.reachable(t, s.room, it->zone);
        if (t.toggle(s.room, seat) >= 0 && s.zone_active(t, s.room, seat)) apply_effects(LogicTables::OnDrop, seat);
        if (slice(0x132, it->id).size) {
            on_ground = false;
            show_placed(it->id);
            co_await event(Event::Drop, s.hand);
            message(kPutDown);
            s = live();
            s.hand = -1;
            s.takeables[it->id] = 0;
            set_live(s);
            set_glint(it->id - t.first_takeable(s.room), it->id);
        }
    }
    if (on_ground) {
        s = live();
        auto& ground = s.ground[s.room - 1];
        const auto free = std::find(ground.begin(), ground.end(), int16_t{-1});
        if (free == ground.end()) {
            message(kGroundFull);
        } else {
            --s.confidence;
            *free = s.hand;
            s.hand = -1;
            set_live(s);
            message(kPutDown);
            draw_logic_image(ds32(kGroundImage));
            transition(1, 5, -1, 0x108, 0xB4, 0x13B, 0xC3);
        }
    }
    show_hand();
}

void Game::swap_bag() {
    GameState s = live();
    s.take_from_bag(ds16(kMenuLine) - 1);
    set_live(s);
    name_hand();
    show_hand();
    message(kDone);
}

logic::Task<> Game::examine_hand() {
    const int hand = live().hand;
    if (hand == -1) { message(kNothingInHand); co_return; }
    call_service(22, {});
    panel(kYourHand, false);
    show_item(hand, true);
    call_service(37, {});
    co_await wait_click(true);
    close_panel();
}

logic::Task<> Game::read_hand() {
    const int hand = live().hand;
    if (hand == -1) { message(kNothingInHand); co_return; }
    if (!co_await read_object(hand, false)) co_return;
    call_service(22, {});
    redraw_room(true);
    show_hand();
    call_service(37, {});
}

// --- le joueur ---

logic::Task<> Game::wait_action() {
    call_service(22, {});
    clear_text();
    show_action();
    set_ds16(0x168, ds16(0x168) + 1);
    change_energy(-1, true);
    co_await clock_and_noises(kWholeClock);
    if (!ds8(kEnd)) message(kDone);
    call_service(37, {});
    co_return;
}

logic::Task<> Game::sleep() {
    call_service(22, {});
    if (live().room != kCabin) {
        show_action();
        message(kSleepElsewhere);
    } else {
        clear_text();
        show_action();
        change_energy(6, false);
        co_await clock_half_hour();
        co_await clock_half_hour();
        if (!ds8(kEnd)) message(kDone);
    }
    call_service(37, {});
    co_return;
}

logic::Task<> Game::eat() {
    const GameState s = live();
    const int hour = ds16(0x68);
    if (s.room != kDiningRoom) {
        call_service(22, {});
        show_action();
        message(kMealsPlace);
        call_service(37, {});
    } else if (hour != 9 && hour != 13 && hour != 20) {
        message(kMealsHours);
    } else {
        call_service(22, {});
        clear_text();
        show_action();
        leave_hiding();
        const bool breakfast = hour == 9;           // une demi-heure ; une heure pour les autres repas
        set_ds16(0x168, ds16(0x168) + 1);
        change_energy(breakfast ? 7 : 14, false);
        co_await clock_and_noises(kWholeClock);
        if (!breakfast) co_await clock_half_hour();
        if (!ds8(kEnd)) message(kDone);
        call_service(37, {});
    }
    co_return;
}

logic::Task<> Game::hide_player() {
    begin_action(false);
    co_await pick_zone(Pick::Background);
    if (ds8(kEnd)) co_return;
    const int zone = ds16(kScenery);
    if (co_await refuse(LogicTables::HideRefused, zone)) co_return;
    int text = reply(Verb::Hide, true, zone);
    if (text != kCannotHide) {
        const GameState s = live();
        bool seen = false;
        for (int p = 0; p < LogicTables::kPersons; ++p) seen |= person_room(s.half_hour, p) == s.room;
        if (seen) {
            text = kCannotHide;
        } else {
            set_ds8(kHidden, 1);
            effect_sound(host_.random(0x40, 0x41));
            draw_logic_image(ds32(kHiddenImage));
            transition(1, 5, 0, 0x109, 0xB4, 0x13B, 0xC3);
        }
    }
    message(text);
}

}  // namespace maupiti
