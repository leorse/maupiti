// Interrogatoires : accueil du personnage, questions, réponses, mémoire (« Noter », « Opposer »…) et moyens de
// pression. Même déroulement que la version Atari (archive 6, $26158 pour l'accueil et les questions, $23534 pour
// l'échange, $1FFFA pour les règles ; fonctions 0xADD4, 0x8A43 et 0x63A3 de la version PC, que ce code remplace).
#include <algorithm>
#include <cstdlib>

#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {

// répliques (valeurs de la logique)
enum Reply {
    kNoIdea = 0x8D, kNothingNoticed = 0x121, kFollowingMe = 0x128, kNoAnswer = 0x129, kNightVisit = 0x12A,
    kTooLittle = 0x12B, kNotForSale = 0x12C, kNothingNew = 0x154, kNiceGift = 0x17C, kUselessGift = 0x164,
    kCrying = 0x166, kGroaning = 0x167, kVisit = 0x168, kBribed = 0x169, kNotAgain = 0x16A, kThief = 0x16B, kWhy = 0x16C,
    kInMyRoom = 0x16D, kYouAgain = 0x16F, kGreeting = 0x170, kChangedMind = 0x177, kNoContradiction = 0x179,
    kPunchBack = 0x17A, kReconciled = 0x17B, kRefusal = 0x17D
};
enum Title { kRepeat, kAsk, kArgue, kStop };
enum Argument { kNone = -1, kNote = 1, kOppose, kRecite, kGive, kShow, kBribe, kThreaten };
// ce qui met fin à un échange
enum Outcome { kNothingYet = 0, kNextQuestion = 2, kBeaten = 4, kTimeOut = 5 };
constexpr int kObliged = 0x3E7;                     // a reçu un cadeau, de l'argent ou des coups : répond
constexpr int kJustBeaten = 0x63;
constexpr int kPatience = 300;                      // temps sans clic avant que le personnage s'en aille
constexpr int kChris = 5;
constexpr int kSlots = 9;
// cadre des questions et des réponses
constexpr int kLeft = 0x77, kTop = 0x0D, kRight = 0x13B, kBottom = 0xC3;
constexpr int kNoTimeOut = 0;

}  // namespace

// --- rectangles gardés, listes de lignes ---

// (comme l'original, par colonnes de 16 points)
Game::Patch Game::keep(int x1, int y1, int x2, int y2) const {
    Patch p{x1 & 0x1F0, y1, std::min((x2 & 0x1F0) + 15, kScreenW - 1), std::min(y2, kScreenH - 1), {}};
    for (int y = p.y1; y <= p.y2; ++y)
        p.pixels.insert(p.pixels.end(), work_.begin() + y * kScreenW + p.x1, work_.begin() + y * kScreenW + p.x2 + 1);
    return p;
}

void Game::put_back(const Patch& p, bool shown) {
    const int width = p.x2 - p.x1 + 1;
    for (int y = p.y1; y <= p.y2; ++y)
        std::copy_n(p.pixels.begin() + (y - p.y1) * width, width, work_.begin() + y * kScreenW + p.x1);
    changed_ = true;
    if (shown) flip(p.x1, p.y1, p.x2, p.y2);
}

void Game::label(const Line& l, int width) {
    if (l.id >= 0) label(l.id, true, width, l.x, l.y);
}

// Attend un clic sur une ligne : son rang ; -2 : ailleurs, -3 : trop tard (`since` : début de l'échange, 0 : sans limite)
logic::Task<int> Game::pick_line(const std::vector<Line>& lines, int width, int since) {
    logic::Host::Input in;
    while (true) {
        in = host_.read_input();
        if (since != kNoTimeOut && host_.be16(ds32(kTicks)) - since > kPatience) co_return -3;
        if (in.button) break;
        co_await runner_.next_slice();
    }
    for (size_t k = 0; k < lines.size(); ++k) {
        const Line& l = lines[k];
        if (l.id >= 0 && in.x >= l.x && in.x <= l.x + width && in.y >= l.y && in.y <= l.y + 8) co_return static_cast<int>(k);
    }
    co_return -2;
}

void Game::draw_panel(int style, int x, int y, int width) {
    call_service(10, {0, style, 0, width, 0, y, 0, x, 0, 0, 0, 0});
}

// --- petites fenêtres : calepin, objets, somme ---

// Une des neuf déclarations du calepin ; négatif : aucune
logic::Task<int> Game::pick_note() {
    const LogicTables& t = pack_.tables();
    constexpr int x = 0x8E, y = 0x46, width = 0x87;
    std::vector<Line> lines;
    for (int k = 0; k < kSlots; ++k) lines.push_back({x + 3 + 15 * k, 0x52, t.word(0xFF, k)});
    const Patch behind = keep(x - 5, y - 5, x + width + 0x14, y + 0x28);
    draw_panel(1, x - 10, y - 5, width + 0x14);
    call_service(22, {});
    for (const Line& l : lines) label(l, 8);
    label({x, y, 0xC1}, width);
    const GameState s = live();
    for (int k = 0; k < kSlots; ++k) {              // un point sous les cases déjà remplies
        if (s.note_person[k] == -1) continue;
        const int px = lines[k].x + 3, py = lines[k].y + 9;
        fill(px + 1, py + 1, px + 2, py + 2, vga_color(0));
        fill(px, py + 1, px + 1, py + 2, vga_color(0));
        fill(px, py, px + 1, py + 1, vga_color(15));
    }
    transition(1, 5, 6, x - 5, y - 5, x + width + 0x14, y + 0x28);
    call_service(37, {});
    const int slot = co_await pick_line(lines, 8, kNoTimeOut);
    call_service(22, {});
    put_back(behind, true);
    call_service(37, {});
    co_return slot;
}

// Un des objets portés ; -1 : aucun. `give` : le joueur s'en sépare
logic::Task<int> Game::pick_carried(int since, bool give) {
    GameState s = live();
    struct Item { int object, name; };
    std::vector<Item> items;
    for (int k = 0; k < 5; ++k)
        if (s.bag[k] != -1) items.push_back({s.bag[k], host_.be16(ds32(kBagNames) + 2 * k)});
    if (s.hand != -1) items.push_back({s.hand, host_.be16(ds32(kHandName))});
    if (items.empty()) co_return -1;

    constexpr int x = 0x94, y = 0x5D, width = 0x87;
    const std::vector<Line> buttons{{0xA0, 0x69, 0xEB}, {0xDC, 0x69, 0xEA}};    // autre, d'accord
    call_service(22, {});
    const Patch behind = keep(0x93, 0x54, 0x11B, 0x7D);
    draw_panel(1, x, 0x55, width);
    for (const Line& l : buttons) label(l, 0x3C);
    const Patch blank = keep(x - 1, y - 1, x + width, y + 8);
    label(items[0].name, true, width, x, y, kObjectNames);
    transition(0, 5, 6, 0x93, 0x54, 0x11B, 0x7D);
    call_service(37, {});
    size_t shown = 0;
    int choice = 0;
    while ((choice = co_await pick_line(buttons, 0x3C, since)) == 0) {
        shown = (shown + 1) % items.size();
        call_service(22, {});
        put_back(blank, false);
        label(items[shown].name, true, width, x, y, kObjectNames);
        flip(blank.x1, blank.y1, blank.x2, blank.y2);
        call_service(37, {});
    }
    int object = -1;
    if (choice > 0) {
        object = items[shown].object;
        if (give) {
            s = live();
            if (s.hand == object) s.hand = -1;
            else {
                const auto it = std::find(s.bag.begin(), s.bag.end(), static_cast<int16_t>(object));
                std::rotate(it, it + 1, s.bag.end());
                s.bag.back() = -1;
            }
            set_live(s);
        }
    }
    call_service(22, {});
    put_back(behind, false);
    transition(0, 5, 6, 0x93, 0x54, 0x11B, 0x7D);
    call_service(37, {});
    co_return object;
}

// Une somme, d'abord la moitié de ce que le joueur possède ; négatif : il renonce
logic::Task<int> Game::pick_amount(int since) {
    const int money = live().money;
    int amount = money / 2;
    constexpr int x = 0xC8, y = 0x64, left = 0x94, top = 0x55, right = 0x127, bottom = 0x82;
    const std::vector<Line> buttons{{0xA0, 0x5A, 0xAE}, {0xE1, 0x5A, 0xAF}, {0xBE, 0x6E, 0xEA}};     // plus, moins, d'accord
    call_service(22, {});
    const Patch behind = keep(left, top, right, bottom);
    draw_panel(1, left, 0x55, 0x87);
    for (const Line& l : buttons) label(l, 0x28);
    const Patch blank = keep(x - 1, y - 1, x + 0x14, y + 8);
    label_number(amount, x, y);
    transition(1, 5, 6, left, top, right, bottom);
    call_service(37, {});
    int choice = 0;
    while (true) {
        choice = co_await pick_line(buttons, 0x28, since);
        if (choice != 0 && choice != 1) break;
        amount = choice == 0 ? std::min(amount + 1, money) : std::max(amount - 1, 0);
        call_service(22, {});
        put_back(blank, false);
        label_number(amount, x, y);
        flip(blank.x1, blank.y1, blank.x2, blank.y2);
        call_service(37, {});
    }
    call_service(22, {});
    put_back(behind, false);
    transition(0, 5, 6, left, top, right, bottom);
    call_service(37, {});
    co_return choice < 0 ? choice : amount;
}

// --- paroles ---

// Dit une réplique : texte (sauf sous-titres coupés) et voix ; rend la main quand elle est finie.
// on_screen : elle vient du personnage affiché, dont le visage s'anime
logic::Task<> Game::speak(int reply, int person, bool on_screen) {
    const int voice = host_.memory().rb(ds32(kVoiceOption)), subtitles = host_.memory().rb(ds32(kSubtitleOption));
    call_service(22, {});
    Patch behind;
    if (subtitles == 0) {
        behind = keep(kLeft, kTop, kRight, kBottom);
        label(reply, true, 0xC3, kLeft, 0x4B, kReplyTexts);
        transition(1, 5, 6, kLeft, kTop, kRight, kBottom);
    }
    if (voice == 0 || (voice == 0xFF && subtitles == 0xFF)) {
        const int expressions = host_.random(0, 3); // suite d'expressions du visage
        expressions_ = on_screen ? expressions : -1;
        const int pitch = kVoicePitch[static_cast<size_t>(person)];
        call_service(30, {pitch < 0 ? -1 : 0, pitch, reply < 0 ? -1 : 0, reply});
        co_await runner_.next_slice();              // reprend quand la réplique est finie
    } else if (voice == 0xFF && subtitles == 0) {
        co_await pause(250);                        // texte seul : cinq secondes pour le lire
    }
    if (subtitles == 0) {
        put_back(behind, false);
        transition(1, 5, 6, kLeft, kTop, kRight, kBottom);
    }
    call_service(37, {});
}

// Ce qu'une règle change à la réponse : `against` (opposition d'une déclaration notée) ou la seule contrainte.
// 0 : rien ne convient à une question qui n'en est pas une ; kNothingNew : aucune règle ne s'applique
int Game::apply_rule(const Exchange& e, Means means, const Statement& against, int pressure) {
    if (!e.question) return means == Means::Statement ? kNoContradiction : 0;
    const LogicTables& t = pack_.tables();
    GameState s = live();
    for (const auto& r : t.rules_of(e.question, e.key)) {
        uint8_t& stage = s.rule_stage[r];
        const auto step = t.rule_step(e.question, r, stage);
        if (!step) continue;
        if (means == Means::Statement &&
            (step->type != against.question || (against.question && (step->key != against.key || step->said != against.reply))))
            continue;
        const int total = s.rule_pressure[r] + pressure;
        if (total < step->pressure) return kNothingNew;
        s.rule_pressure[r] = static_cast<int16_t>(total);
        ++stage;
        if (const int k = t.question_rank(e.question, e.key); k >= 0) s.rule_reply[k] = static_cast<int16_t>(step->reply);
        set_live(s);
        return step->reply;
    }
    return kNothingNew;
}

void Game::add_pressure(int n) { set_ds16(kPressure, ds16(kPressure) + n); }

void Game::lose_confidence(int n) {
    GameState s = live();
    s.confidence = static_cast<int16_t>(s.confidence - n);
    set_live(s);
}

// Réponse à une question déjà posée si une règle l'a changée, sinon `usual`
int Game::known_answer(int question, int key, int usual) {
    const int k = pack_.tables().question_rank(question, key);
    const int changed = k >= 0 ? live().rule_reply[k] : 0;
    return changed ? changed : usual;
}

// --- moyens de pression : chacun rend la réplique du personnage (0 : il se tait) ---

logic::Task<int> Game::give(Exchange& e) {
    const int object = co_await pick_carried(e.since, true);
    e.obliged = object;
    if (object < 0) co_return kChangedMind;
    if (!pack_.tables().likes(e.person, object)) co_return kUselessGift;
    e.obliged = kObliged;
    int reply = 0;
    if (!e.refuses) {
        add_pressure(4);
        reply = apply_rule(e, Means::Pressure, {}, ds16(kPressure));
        add_pressure(1);
    }
    co_return reply ? reply : kNiceGift;
}

logic::Task<int> Game::show_object(Exchange& e) {
    lose_confidence(2);
    const int object = co_await pick_carried(e.since, false);
    e.obliged = object;
    if (object < 0) co_return kChangedMind;
    co_return pack_.tables().word(0x87, object * LogicTables::kPersons + e.person);
}

logic::Task<int> Game::bribe(Exchange& e) {
    lose_confidence(1);
    if (e.person == kChris) co_return kNotForSale;
    const int amount = co_await pick_amount(e.since);
    e.obliged = amount;
    if (amount < 0) co_return kChangedMind;
    if (amount < pack_.tables().price(e.person) + 3 * (e.mood - 1)) {
        e.can_refuse = false;
        co_return e.refuses ? kNotForSale : kTooLittle;
    }
    GameState s = live();
    s.money = static_cast<int16_t>(s.money - amount);
    set_live(s);
    e.obliged = kObliged;
    int reply = e.refuses == 1 ? kReconciled : kBribed;
    if (!e.refuses) {
        add_pressure(2);
        reply = apply_rule(e, Means::Pressure, {}, ds16(kPressure));
        add_pressure(1);
        if (!reply) reply = kChangedMind;
    }
    e.refuses = 0;
    co_return reply;
}

logic::Task<int> Game::threaten(Exchange& e) {
    static constexpr int kStrength[LogicTables::kPersons] = {30, 20, 40, 60, 60, 90, 90, 80, 40};
    lose_confidence(ds16(kPresent) == 1 ? 10 : 40);
    GameState s = live();
    const int needed = kStrength[e.person] + e.mood;
    const bool woman = e.person < 3;
    if (needed > s.energy) {                        // plus fort que le joueur
        e.obliged = 0;
        e.hostile = kJustBeaten;
        change_energy(-std::max((needed - s.energy) * s.energy / 100, 15), false);
        co_return woman ? kGroaning : kPunchBack;
    }
    s.beaten[e.person] = 1;
    set_live(s);
    const uint32_t buffer = ds32(kBuffer);
    call_service(19, {hi(buffer), lo(buffer)});
    e.obliged = kObliged;
    add_pressure(1);
    change_energy(-10, false);
    int reply = e.refuses > 1 ? kBribed : apply_rule(e, Means::Pressure, {}, ds16(kPressure));
    add_pressure(1);
    if (!reply) reply = woman ? kCrying : kGroaning;
    co_return reply;
}

// --- l'échange ---

// Une réplique, puis le menu « Répéter, Questionner, Argumenter, Stop » jusqu'à la question suivante ou au départ
logic::Task<int> Game::exchange(Exchange& e, int outcome) {
    const LogicTables& t = pack_.tables();
    int left[4], right[4];
    for (int k = 0; k < 4; ++k) {
        left[k] = t.word(0x10E, 2 * k);
        right[k] = left[k] + t.word(0x10E, 2 * k + 1);
    }
    auto row = [](int argument) { return 12 * argument; };
    show_titles(Titles::Talk);
    Patch behind;                                   // fond du menu « Argumenter » quand il est déroulé
    bool talking = true, fresh = true, on_title = false;
    e.can_refuse = true;
    auto follow = [&]() {                           // pour la fenêtre de test
        talk_ = {true, e.refuses != 0 && e.mood > 3 && e.obliged < kObliged, e.person, e.question,
                 e.question ? e.key % LogicTables::kStride[e.question] : 0, e.reply > 0 ? LogicTables::kReplies + e.reply : -1,
                 e.mood, ds16(kPressure)};
    };
    do {
        if (talking) {
            if ((!e.refuses && e.mood > 3 && e.obliged < kObliged && e.can_refuse) || e.hostile == 1) {
                e.reply = kRefusal + host_.random(0, 1);
                e.refuses = 1;
            } else if (fresh && !e.refuses) {       // la contrainte déjà subie peut suffire à le faire parler
                if (ds16(kPressure))
                    if (const int reply = apply_rule(e, Means::Pressure, {}, ds16(kPressure)); reply && reply != kNothingNew) e.reply = reply;
                fresh = false;
            }
            set_ds16(kPressure, std::max(ds16(kPressure) - 1, 0));
            follow();
            if (e.reply) {
                co_await speak(e.reply, e.person);
                GameState s = live();
                s.learn(t, 0x1BE, e.reply);
                s.hear(t, e.reply);
                set_live(s);
            }
            if (e.hostile == kJustBeaten) e.hostile = 1;
        }
        talking = false;
        if (outcome != kTimeOut) outcome = kNothingYet;
        set_ds16(kTitle, -1);
        set_ds16(kArgument, kNone);
        host_.set_be16(host_.input, 0);             // oublie un clic pendant la réplique
        follow();
        logic::Host::Input in;
        while (true) {
            in = host_.read_input();
            set_ds16(kMouseX, in.x);
            set_ds16(kMouseY, in.y);
            if (in.y < 0x0C) {
                int over = 0;
                while (over < 4 && !(in.x > left[over] && in.x < right[over])) ++over;
                on_title = over < 4;
                if (on_title) {
                    if (over == kArgue && ds16(kTitle) != kArgue) {
                        behind = keep(left[kArgue], 0x0C, right[kArgue], row(7) + 12);
                        menu_list(menu_texts(0xFE, 0, 7), kInterfaceTexts, left[kArgue], 0x0C, 0, 1);
                    } else if (over != kArgue && ds16(kTitle) == kArgue) {
                        put_back(behind, true);
                    }
                    set_ds16(kTitle, over);
                }
            }
            if (static_cast<int16_t>(ticks() - e.since) > kPatience && outcome != kTimeOut) {
                if (ds16(kTitle) == kArgue) put_back(behind, true);
                outcome = kTimeOut;
                co_await speak(kNoAnswer, e.person);
            }
            if (in.button || outcome == kTimeOut) break;
            co_await runner_.next_slice();
        }
        if (in.button && ds16(kTitle) == kArgue) put_back(behind, true);
        if (outcome == kTimeOut) break;
        const bool again = in.button == 2;          // bouton droit : comme la fois précédente
        if (again && ds16(kLastTitle) != -1) {
            set_ds16(kTitle, ds16(kLastTitle));
            set_ds16(kArgument, ds16(kLastArgument));
            on_title = true;
        }
        if (!on_title) continue;
        const int title = ds16(kTitle);
        if (title != kArgue) {
            if (in.y >= 0x0C && !again) continue;
            talking = title == kRepeat;
            set_ds16(kLastTitle, title);
            outcome = title + 1;
            continue;
        }
        if (!again) {
            for (int k = kNote; k <= kThreaten && ds16(kArgument) == kNone; ++k)
                if (in.y >= row(k) && in.y <= row(k) + 12 && in.x >= left[kArgue] && in.x <= right[kArgue]) set_ds16(kArgument, k);
            if (ds16(kArgument) != kNone) {
                set_ds16(kLastArgument, ds16(kArgument));
                set_ds16(kLastTitle, title);
            }
        }
        switch (ds16(kArgument)) {
        case kNote:
            if (const int k = co_await pick_note(); k >= 0) {
                GameState s = live();
                s.note_person[k] = static_cast<int16_t>(e.person);
                s.note_reply[k] = static_cast<int16_t>(e.reply);
                s.note_type[k] = static_cast<int16_t>(e.question);
                s.note_key[k] = static_cast<int16_t>(e.key);
                set_live(s);
            }
            break;
        case kOppose:
            if (const int k = co_await pick_note(); k >= 0) {
                const GameState s = live();
                if (s.note_person[k] == -1) break;
                e.reply = apply_rule(e, Means::Statement, {s.note_type[k], s.note_key[k], s.note_reply[k]}, 8);
                talking = true;
            }
            break;
        case kRecite:
            if (const int k = co_await pick_note(); k >= 0) {
                const GameState s = live();
                if (s.note_person[k] != -1) co_await speak(s.note_reply[k], s.note_person[k], false);
            }
            break;
        case kGive: e.reply = co_await give(e); talking = true; break;
        case kShow: e.reply = co_await show_object(e); talking = true; break;
        case kBribe: e.reply = co_await bribe(e); talking = true; break;
        case kThreaten:
            e.reply = co_await threaten(e);
            talking = true;
            if (live().energy < 0) outcome = kBeaten;
            break;
        default: break;
        }
    } while (outcome != kNextQuestion && outcome <= 3);
    clear_menu_bar();
    co_return outcome;
}

// --- les questions ---

// Choix dans une liste, à la place de la précédente ; `behind` : fond du cadre
logic::Task<int> Game::pick_question(const std::vector<Line>& lines, int width, const std::vector<Line>& titles, int title_width,
                                     const Line& heading, int heading_width, int since, bool with_cursor) {
    call_service(22, {});
    for (const Line& l : lines) label(l, width);
    for (const Line& l : titles) label(l, title_width);
    label(heading, heading_width);
    transition(with_cursor, 5, 6, kLeft, kTop, kRight, kBottom);
    call_service(37, {});
    co_return co_await pick_line(lines, width, since);
}

// Tranches horaires vécues : le 31 à gauche, le 1er à droite
std::vector<Game::Line> Game::hour_lines(std::vector<Line>& days) const {
    const LogicTables& t = pack_.tables();
    const GameState s = const_cast<Game*>(this)->live();
    std::vector<Line> lines;
    for (int k = 0; k < 38; ++k) {
        const int column = k < 17 ? 0x73 : 0xD7, rank = k >= 17 ? k - 17 : k < 2 ? k : k < 16 ? k + 2 : k + 4;
        lines.push_back({column, 8 * (rank + 2) + 0x0D, k < 2 || s.slots[k - 2] ? t.byte(0x107, k) : -1});
    }
    days = {{0x73, 0x33, s.slots[0] ? 0x89 : -1}, {0x73, 0xB3, s.slots[14] ? 0x8A : -1}};
    return lines;
}

// Le joueur choisit une question ; rend faux si le personnage a perdu patience ou si le joueur s'est ravisé
logic::Task<bool> Game::choose_question(Exchange& e) {
    const LogicTables& t = pack_.tables();
    const GameState s = live();
    const Patch behind = keep(kLeft, kTop, kRight, kBottom);
    std::vector<Line> lines;
    for (int k = 0; k < static_cast<int>(s.questions.size()); ++k)
        lines.push_back({0x93, 8 * (k < 4 ? k : k + 1) + 0x28, s.questions[k] ? t.byte(0x105, k) : -1});
    int choice = co_await pick_question(lines, 0x8C, {}, 0, {}, 0, e.since, true);
    const bool too_late = choice == -3, nothing = choice < 0;
    if (nothing) {
        e.reply = too_late ? kNoAnswer : kChangedMind;
        e.question = e.key = 0;
    } else if (choice <= 1) {                       // emploi du temps, ce qu'il a remarqué
        const bool noticed = choice == 1;
        e.question = choice + 1;
        std::vector<Line> days;
        lines = hour_lines(days);
        put_back(behind, false);
        choice = co_await pick_question(lines, 0x64, days, 0x64, {0x78, 0x0E, noticed ? 0x4C : 0x4B}, 0xC8, e.since, false);
        if (choice >= 0) {
            e.key = e.person * LogicTables::kStride[e.question] + choice;
            int usual = t.word(e.question, choice * LogicTables::kPersons + e.person);
            if (!usual && noticed) usual = kNothingNoticed + host_.random(0, 2);
            e.reply = known_answer(e.question, e.key, usual);
        } else {
            put_back(behind, true);
        }
    } else if (choice == 2) {                       // ce qu'il fait là
        e.question = LogicTables::WhyHere;
        const int slot = s.half_hour - GameTime::kFirst;
        e.key = e.person * LogicTables::kStride[e.question] + slot;
        e.reply = known_answer(e.question, e.key, t.word(3, slot * LogicTables::kPersons + e.person));
        if (!e.reply) e.reply = kNoIdea + host_.random(0, 2);
    } else if (choice == 3) {                       // son avis sur un sujet
        e.question = LogicTables::Subject;
        lines.clear();
        for (int k = 0; k < static_cast<int>(s.subjects.size()); ++k)
            lines.push_back({0x72, 8 * (k + 2) + 0x10, s.subjects[k] ? t.byte(0x106, k) : -1});
        put_back(behind, false);
        choice = co_await pick_question(lines, 0xC5, {{0x72, 0x11, 0x4E}}, 0xC0, {}, 0, e.since, true);
        if (choice >= 0) {
            e.key = e.person * LogicTables::kStride[e.question] + choice + 2;
            e.reply = known_answer(e.question, e.key, t.word(5, (choice + 2) * LogicTables::kPersons + e.person));
        } else {
            put_back(behind, false);
        }
    } else {                                        // son avis sur une personne : les neuf autres, puis Marie et Jérôme
        const int who = choice - 4;
        const bool dead = who >= LogicTables::kPersons;
        e.question = dead ? LogicTables::Subject : LogicTables::Opinion;
        e.key = e.person * LogicTables::kStride[e.question] + (dead ? who - LogicTables::kPersons : who);
        e.reply = known_answer(e.question, e.key, dead ? t.word(5, (who - LogicTables::kPersons) * LogicTables::kPersons + e.person)
                                                       : t.word(4, e.key));
    }
    if (choice >= 0 || nothing) {
        call_service(22, {});
        put_back(behind, false);
        transition(1, 5, 6, kLeft, kTop, kRight, kBottom);
        call_service(37, {});
    }
    e.gone = too_late;
    co_return choice >= 0 || nothing;
}

// --- l'accueil ---

// Humeur du personnage (1 aimable… 7 et plus furieux ; au-delà de 3 il refuse de répondre) et première réplique
Game::Exchange Game::welcome(int person, Reason reason, bool intruding) {
    Exchange e;
    e.person = person;
    const bool wary = person == ds16(kSuspicious), home = ds8(kOwnerHere) != 0;
    auto react = [&](int confidence, int mood, int reply) { lose_confidence(confidence); e.mood = mood; e.reply = reply; };
    if (home && (ds16(kHour) > 22 || ds16(kHour) < 8)) {
        if (wary) react(2, 7, kYouAgain);
        else react(1, 5, kNightVisit);
    }
    const bool blunt = host_.random(1, 5) > 2;
    if (reason == Reason::Tailed && blunt) react(0, 6, kFollowingMe);
    if (reason == Reason::Wary) react(2, 6, kNotAgain);
    if (intruding && blunt) react(3, 7, kThief);
    if (!e.mood) {
        if (home && wary) react(2, 4, kYouAgain);
        else if (home) react(1, 2, kVisit);
        else if (reason == Reason::Tailed) react(0, 3, kWhy);
        else if (intruding) react(2, 4, kInMyRoom);
        else react(0, 1, kGreeting + person);
    }
    if (person == ds16(kLastTalk)) {                // deux fois de suite
        e.mood += 2;
        e.reply = host_.random(0, 1) == 1 ? kYouAgain : kNotAgain;
    }
    e.refuses = e.mood;                             // ne compte que pour la première réplique
    return e;
}

logic::Task<> Game::interrogate_person(int person, Reason reason) {
    const LogicTables& t = pack_.tables();
    call_service(22, {});
    if (reason == Reason::Tailed) {
        draw_room(Reveal::None);
        free_mouse();
    }
    clear_menu_bar();
    leave_hiding();
    set_ds16(kPressure, 0);
    set_ds16(kLastTitle, -1);
    set_ds16(kLastArgument, -1);
    grey_room();
    bool intruding = false;
    if (person == -1) {                             // l'occupant de la chambre où se trouve le joueur
        const auto& bedrooms = LogicTables::kBedroom;
        person = static_cast<int>(std::find(bedrooms.begin(), bedrooms.end(), live().room) - bedrooms.begin());
        intruding = !ds8(kOwnerHere);
    }
    draw_border();
    draw_portrait(person);
    call_service(37, {});

    const int since = ticks();
    Exchange e = welcome(person, reason, intruding);
    e.since = since;
    int outcome = co_await exchange(e, kNothingYet);
    while (outcome <= 3) {
        const bool ask = co_await choose_question(e);
        if (ask) {
            e.refuses = 0;
            outcome = co_await exchange(e, e.gone ? kTimeOut : outcome);
        }
    }

    call_service(22, {});
    set_ds16(kLastTalk, person);
    clock({.now = true});
    if (!ds8(kGameOver)) {
        draw_frame(true);
        GameState s = live();
        if (ds8(kOwnerHere)) s.room = static_cast<int16_t>(t.byte(0x0D, s.room - 1));       // mis à la porte
        set_ds8(kOwnerHere, 0);
        s.last_visit[s.room - 1] = s.half_hour;
        set_live(s);
        draw_room(Reveal::None);
        set_ds16(kShownDay, -1);
        clock({.now = true, .hourly = true, .full_dial = true, .energy = true, .extras = true});
        if (ds8(kKnockedOut)) empty_panel();
        else call_service(47, {});
        open_screen();
        if (!ds8(kKnockedOut)) call_service(46, {0, live().half_hour});
    }
    free_mouse();
    set_cursor(3, 5);
    call_service(37, {});
}

}  // namespace maupiti
