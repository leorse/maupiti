// Emploi du temps : l'horloge, ce que chaque demi-heure déclenche, et le panneau de droite (présents, forme,
// cadran). Même déroulement que la version Atari (archive 6, $D066 ; fonction 0x38DE de la version PC, que ce code
// remplace).
#include <algorithm>

#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {

// fins de partie (textes)
constexpr int kExhausted = 0x34, kVisitorCaught = 0x38, kThiefCaught = 0x3A, kDismissed = 0x3D, kDistrusted = 0x3E;
constexpr int kLastHalfHour = 0x5D, kFullEnergy = 99;
constexpr int kDiningRoom = 2, kCabin = 26;
// groupe de textes du panneau
constexpr int kNobody = 0x24, kEnergyText = 0x25, kNames = 0x4F, kMorning = 0x8D, kAfternoon = 0x8E, kDate = 0xE5;
constexpr int kEnergyImage = 5, kDialImage = 6, kDateImage = 8;      // images de l'interface
constexpr int kExtrasResource = 2;

}  // namespace

// Texte du panneau, ombré de noir en bas à droite
void Game::label(int id, bool centred, int width, int x, int y, TextGroup group, int line_height) {
    const int text_id = text_base(ds32(kTextTables) + group) + id - 1;
    text(text_id, x + 1, y + 1, width, centred, vga_color(0), line_height);
    text(text_id, x, y + 1, width, centred, vga_color(0), line_height);
    text(text_id, x, y, width, centred, vga_color(15), line_height);
}

void Game::label_number(int value, int x, int y) {
    std::vector<uint8_t> digits;
    for (const char c : std::to_string(value)) digits.push_back(static_cast<uint8_t>(0x35 + (c - '0')));     // glyphes '0'…'9'
    glyph_text(digits, x + 1, y + 1, kScreenW, 0, vga_color(0), 8);
    glyph_text(digits, x, y + 1, kScreenW, 0, vga_color(0), 8);
    glyph_text(digits, x, y, kScreenW, 0, vga_color(15), 8);
}

void Game::draw_interface(int k, int down) { draw_logic_image(ds32(kInterface) + slice(0xEC, k).offset, 0, down); }

void Game::change_energy(int gain, bool drawn, bool shown) {
    GameState s = live();
    s.energy = static_cast<int16_t>(std::min(s.energy + gain, kFullEnergy));
    set_live(s);
    if (s.energy <= 0 || !drawn) return;
    draw_interface(kEnergyImage);
    label(kEnergyText + s.energy / 20, true, 0x32, 0x109, 0x6E);
    if (shown) transition(1, 5, 0, 0x109, 0x6D, 0x13B, 0x76);
}

// Les personnages présents ; note au passage que le joueur est dans une chambre dont l'occupant est là
void Game::show_present(bool shown) {
    const GameState s = live();
    draw_interface(s.room > 16 ? 2 : s.room > 8 ? 1 : 0);
    line(0x13C, 0x0B, 0x13C, 0x67, vga_color(0));
    set_ds8(kOwnerHere, 0);
    int count = 0;
    for (int k = 0; k < LogicTables::kPersons; ++k) {
        if (person_room(s.half_hour, k) != s.room) continue;
        if (s.room == LogicTables::kBedroom[k]) set_ds8(kOwnerHere, 1);
        ++count;
        label(kNames + k, true, 0x23, 0x112, 8 * k + 0x16);
    }
    if (!count) label(kNobody, true, 0x1E, 0x114, 0x32);
    set_ds16(kPresent, count);
    if (shown) transition(1, 5, 0, 0x109, 0x0C, 0x13B, 0x67);
}

// Jour, heure et minutes du cadran ; les tranches horaires déjà vécues entrent dans les questions
void Game::update_date() {
    GameState s = live();
    const int hour = s.half_hour % 48 / 2, day = s.half_hour / 48;
    set_ds16(kHour, hour);
    set_ds16(kDay, day);
    set_ds16(kMinutes, s.half_hour % 2 * 30 + s.step * 5);
    for (int k = 1; k <= day * 24 + hour - 10 && k <= static_cast<int>(s.slots.size()); ++k) s.slots[k - 1] = 1;
    set_live(s);
}

// Cadran, plus haut et sans date pendant un interrogatoire
void Game::show_dial(bool full, bool shown) {
    static constexpr int kMinute[12][2] = {{6, -12}, {12, -6}, {12, 0}, {12, 6}, {6, 12}, {0, 12},
                                           {-6, 12}, {-12, 6}, {-12, 0}, {-12, -6}, {-6, -12}, {0, -12}};
    static constexpr int kHourHand[12][2] = {{4, -8}, {8, -4}, {8, 0}, {8, 4}, {4, 8}, {0, 8},
                                             {-4, 8}, {-8, 4}, {-8, 0}, {-8, -4}, {-4, -8}, {0, -8}};
    const int x = 0x122, y = full ? 0x8D : 0x7E;
    draw_interface(kDialImage, full ? 0 : -15);
    const int day = ds16(kDay), hour = ds16(kHour);
    // la date se redessine au changement de jour, puis une fois à midi
    if (full && (ds16(kShownDay) != day || (hour > 11 && ds16(kNoonShown) == 1))) {
        set_ds16(kNoonShown, 2);
        draw_interface(kDateImage);
        label(hour > 11 ? kAfternoon : kMorning, false, 0x14, 0x10E, 0xA4);
        if (ds16(kShownDay) != day) {
            set_ds16(kShownDay, day);
            set_ds16(kNoonShown, 1);
        }
        label(kDate + (day ? 1 : 0), false, 0x1E, 0x11E, 0xA4);
        if (shown) transition(0, 5, 0, 0x108, 0xA0, 0x13C, 0xAF);
    }
    const int five = ds16(kMinutes) / 5;                            // la petite aiguille avance dès la demie passée
    const auto& m = kMinute[(five + 11) % 12];
    const auto& h = kHourHand[(hour + (five > 6 ? 1 : 0) + 11) % 12];
    line(x + 1 + m[0], y + 1 + m[1], x + 1, y + 1, vga_color(0));
    line(x + 1 + h[0], y + 1 + h[1], x + 1, y + 1, vga_color(0));
    line(x + m[0], y + m[1], x, y, vga_color(15));
    line(x + h[0], y + h[1], x, y, vga_color(15));
    if (shown) flip(0x108, 0x6D, 0x13E, 0xB2);
}

// Ce que l'heure ajoute au décor du lieu ; `once` : seulement ce qu'on n'a pas encore vu, et à l'écran.
// `free` : début de la place libre dans le tampon des images
void Game::show_extras(bool once) {
    const LogicTables& t = pack_.tables();
    const GameState s = live();
    const auto [first, count] = t.extras(s.room);
    bool drawn = false;
    for (int k = 0, id = first; k < count; ++k, ++id) {
        const auto e = t.extra(id);
        if (s.half_hour < e.from || s.half_hour > e.to) continue;
        if (s.threat != 0 && s.room == kDiningRoom) id = 0;
        if (!once || !ds8(kExtrasSeen + id)) {
            if (once && !drawn) call_service(22, {});
            load_image(kExtrasResource, t.extra(id).image);
            draw_logic_image(ds32(kLoaded));
            drawn |= once;
        }
        set_ds8(kExtrasSeen + id, 1);
    }
    if (!drawn) return;
    transition(0, 5, 0, 4, 0x0C, 0x103, 0xAE);
    call_service(37, {});
}

// Ce qui arrive à chaque demi-heure
void Game::half_hour_events(const Clock& c) {
    const LogicTables& t = pack_.tables();
    GameState s = live();
    if (s.half_hour > kLastHalfHour) end_with(2, kDismissed);
    if (s.threat > 0 && --s.threat == 0) {
        bool witness = false;
        for (int k = 0; k < LogicTables::kPersons; ++k) witness |= person_room(s.half_hour, k) == s.room;
        if (witness || !c.noises) ++s.threat;       // devant témoin, il attend
        else {
            set_live(s);
            show_present(true);
            end_with(1, kThiefCaught + host_.random(0, 2));
        }
    }
    set_live(s);
    if (ds8(kGameOver)) return;

    const int missing = s.move_items(t);            // le personnage ne retrouve pas ce qu'il vient chercher
    set_live(s);
    for (int k = 0; k < missing; ++k) end_with(1, kThiefCaught + host_.random(0, 2));
    if (!ds8(kEnd) && c.extras) show_extras(true);
    if (ds8(kGameOver)) return;

    s = live();
    s.set_tide();
    for (const auto& v : t.visit_changes(s.room))   // quelqu'un vient ici déplacer un objet : le joueur le dérange
        if (v.half_hour == s.half_hour && !s.visits_done[v.id] && s.takeables[v.takeable] != (v.disappears ? 1 : 0) &&
            !ds8(kEnd))
            end_with(3, kVisitorCaught);
    s.apply(t, t.zone_changes(s.half_hour));
    set_live(s);
}

// Bruits entendus de certains lieux à cette demi-heure
logic::Task<> Game::hear_noises() {
    const GameState s = live();
    for (const auto& n : pack_.tables().noises(s.half_hour)) {
        if (std::find(n.rooms.begin(), n.rooms.end(), s.room) == n.rooms.end()) continue;
        bank_sound(0x3D);
        say(ds16(kCursor), kNarration, n.text, true);
        if (s.room == kCabin) co_await pause(110);
        co_await wait_tune();                       // le jeu reprend quand le bruit est fini
    }
}

bool Game::clock(Clock c) {
    GameState s = live();
    if (s.energy < 0) end_with(1, kExhausted + host_.random(0, 1));
    if (!ds8(kEnd) && s.confidence < 0) end_with(2, kDistrusted + host_.random(0, 1));
    if (ds8(kEnd)) return false;
    const int elapsed = ds16(kClockDebt) + ticks();
    if (elapsed < 60 && !c.now) return false;
    set_ds16(kClockDebt, elapsed % 60);
    s.step = static_cast<int16_t>(s.step + elapsed / 60);
    if (s.step > 5 || c.now) {
        const int passed = s.step / 6;
        s.half_hour = static_cast<int16_t>(s.half_hour + passed);
        if (passed) {
            set_ds8(kNoisesHeard, 0);
            c.hourly = true;
        }
        s.step %= 6;
        if (c.hourly && s.half_hour % 2 == 0) s.clues_shown = s.clues;
        if (c.again) set_ds8(kNoisesHeard, 0);
        set_live(s);
        change_energy(-passed, c.energy, c.energy_shown);
        const auto dangers = pack_.tables().dangers(s.room);
        const auto d = std::find_if(dangers.begin(), dangers.end(), [&](const auto& x) { return x.half_hour == s.half_hour; });
        if (d != dangers.end()) end_with(d->knocked ? 4 : 1, d->text - LogicTables::kEndings);
        if (c.hourly) half_hour_events(c);
        if (!ds8(kEnd)) show_present(c.shown);
    } else {
        set_live(s);
    }
    update_date();
    show_dial(c.full_dial, c.shown);
    s = live();
    if (c.shown && !ds8(kGameOver)) call_service(41, {0, s.step, 0, s.half_hour, 0, s.room});
    set_ticks(0);
    if (!c.noises || ds8(kGameOver) || ds8(kNoisesHeard)) return false;
    set_ds8(kNoisesHeard, 1);
    return true;
}

logic::Task<> Game::clock_and_noises(Clock c) {
    c.noises = true;
    if (clock(c)) co_await hear_noises();
}

}  // namespace maupiti
