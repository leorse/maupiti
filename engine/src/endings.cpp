// Déroulement d'une partie et ses fins : enchaînement des actions, perte de connaissance, écran de fin, feuille
// imprimée par le piano, questionnaire final. Même déroulement que la version Atari (archive 6, $2A822, $29500, $1EEF0
// et $22246 ; fonctions 0xEBC8, 0xD9D8, 0x5450 et 0x767F de la version PC, que ce code remplace).
#include <algorithm>
#include <span>

#include "game.hpp"
#include "jukebox.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {

constexpr int kEndRoom = 0x1E;                      // « lieu » de l'écran de fin
constexpr int kNobody = 0x24;                       // « Vous êtes seul »
constexpr int kLetter = 0x33, kEpilogue = 0x66;     // textes de fin : lettre de Marie, épilogue
constexpr int kGateOpens = 5, kReading = 0x1B6, kChooseTune = 0x17B;     // narration
constexpr int kDocuments = 3;                       // archive des documents ; image 0 : la lettre
constexpr int kGateDelay = 250;                     // trames, le temps que la grille s'ouvre
// questionnaire : consigne, échec, puis quatre avis selon le nombre de points
constexpr int kQuizIntro = 0x7D, kQuizFailed = 0x7E, kQuizVerdict = 0x84;
// ce que le piano imprime : la feuille est alors dans sa cache (meuble 23, dernière place)
constexpr int kPianoBox = 23, kPianoPlace = 4, kTunes = 15;

constexpr int kDead = 1, kThrownOut = 3;            // Game::end_with

}  // namespace

// --- outils ---

logic::Task<> Game::pause(int frames) {
    const uint64_t until = clock_ms_ + (quick_speech ? 0 : static_cast<uint64_t>(frames) * 20);
    if (std::getenv("MAUPITI_DEBUG")) std::fprintf(stderr, "pause de %d trames à %llu ms\n", frames, static_cast<unsigned long long>(clock_ms_));
    while (clock_ms_ < until) co_await runner_.next_slice();
}

// Attend la fin de l'air qu'on vient de lancer (Atari $B8D4)
logic::Task<> Game::wait_tune() {
    if (!music_ || !music_->ok()) co_return;
    const uint64_t start = clock_ms_;
    while (clock_ms_ - start < 500 && !music_->busy(0)) co_await runner_.next_slice();     // il démarre
    while (clock_ms_ - start < 30000 && music_->busy(0)) co_await runner_.next_slice();
    if (std::getenv("MAUPITI_DEBUG")) std::fprintf(stderr, "fin du son attendue %llu ms\n", static_cast<unsigned long long>(clock_ms_ - start));
}

logic::Task<> Game::swoon(bool waking) {
    const uint32_t palette = ds32(kShownPalette);
    call_service(16, {0, waking, hi(palette), lo(palette)});
    co_await runner_.next_slice();
}

void Game::draw_border() {
    for (const auto& [x1, y1, x2, y2] : {std::array{3, 0x0B, 0x13C, 0x0B}, {0x13C, 0x0B, 0x13C, 0xC4}, {3, 0xC4, 0x13C, 0xC4}, {3, 0x0B, 3, 0xC4}})
        line(x1, y1, x2, y2, vga_color(0));
}

void Game::clear_menu_bar() {
    const uint32_t tiles = ds32(kPageTiles);
    call_service(36, {0, 1, hi(tiles), lo(tiles), 0, 0, 0, 0, 0, 0, 0, 0x13F, 0, 0x0A});
}

// Panneau de droite sans personne
void Game::empty_panel() {
    draw_frame(false);
    const int room = live().room;
    draw_interface(room > 16 ? 2 : room > 8 ? 1 : 0);
    label(kNobody, true, 0x1E, 0x114, 0x32);
    set_ds16(kShownDay, -1);
    show_dial(true, false);
}

// Écran de fin : le texte sur son décor
void Game::end_screen(int text) {
    draw_border();
    draw_room(Reveal::None, true, false, kEndRoom);
    label(text, true, 0x12C, 0x0A, 0x64, kEndTexts);
    call_service(47, {});
    flip(0, 0, kScreenW - 1, kScreenH - 1);
    transition(0, 0, 0, 0, 0, 0x13F, 0xC7);
}

// --- étourdissement (service 16, Atari $FAA4) ---

// L'image et son double, un point sur deux, qui tourne autour d'elle : de plus en plus loin en s'évanouissant,
// de plus en plus près au réveil. La palette va vers le noir, ou en revient, une composante à la fois.
void Game::start_swoon(bool waking, const Palette& palette) {
    if (quick_speech) return;
    Swoon s;
    s.waking = waking;
    s.palette = palette;
    int dx = 0, dy = 0, fade = 0, wait = waking ? 0 : 26;
    // haut, haut droite, droite, bas droite, bas, bas gauche, gauche, haut gauche
    static constexpr int kWay[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
    double cost = 0;
    auto move = [&](int way) {
        dx += kWay[way & 7][0];
        dy += kWay[way & 7][1];
        if (kWay[way & 7][0]) cost += 49.5;         // le décalage d'un point du double : 396 000 cycles à 8 MHz
    };
    auto draw = [&]() { s.steps.push_back({dx, dy, fade, cost + 54}); cost = 0; };
    int radius = waking ? 3 : 1, way = waking ? 5 : 0;
    if (waking) { move(2); move(2); move(2); move(0); }
    else move(6);
    draw();
    int turn = radius, left = 8 * radius;
    while (true) {
        if (--wait <= 0) { ++fade; wait = 1; }
        move(way);
        draw();
        if (--turn <= 0) { ++way; turn = radius; }
        if (--left > 0) continue;
        if (!waking) {                              // tour suivant, plus large
            move(7);
            draw();
            way = 0;
            ++radius;
            turn = radius - 1;
            left = 8 * radius - 1;
            if (radius >= 4) break;
        } else {                                    // … plus étroit
            move(way);
            draw();
            way = 5;
            --radius;
            turn = radius;
            left = 8 * radius - 1;
            if (radius % 2 == 0) continue;
            --left;
            if (radius <= 0) break;
        }
    }
    s.steps.back().fade = waking ? 24 : s.steps.back().fade;
    sound([](AtariMusic& m) { m.stop(); });
    bank_sound(0x35);
    swoon_ = std::move(s);
    flip(0, 0, kScreenW - 1, kScreenH - 1);
    pal_ = swoon_palette();
}

// Couleurs à cette étape : rouge, vert et bleu avancent tour à tour, en huit pas
Palette Game::swoon_palette() const {
    const int fade = swoon_.steps[swoon_.at].fade;
    Palette out{};
    for (size_t k = 0; k < out.size(); ++k) {
        int c = 0;
        for (int part = 0; part < 3; ++part) {
            const int shift = 8 - 4 * part, done = std::min((fade + 2 - part) / 3, 8), v = swoon_.palette[k] >> shift & 7;
            c |= (v * (swoon_.waking ? done : 8 - done) / 8) << shift;
        }
        out[k] = static_cast<uint16_t>(c);
    }
    return out;
}

bool Game::swoon_step(uint32_t elapsed_ms) {        // vrai tant que l'effet dure
    if (swoon_.steps.empty()) return false;
    swoon_.elapsed += elapsed_ms;
    while (swoon_.elapsed >= swoon_.steps[swoon_.at].ms) {
        swoon_.elapsed -= swoon_.steps[swoon_.at].ms;
        if (swoon_.at + 1 == swoon_.steps.size()) {
            if (!swoon_.waking) std::fill(screen_.begin(), screen_.end(), uint8_t{0});
            lit_ = pal_ = swoon_.waking ? swoon_.palette : Palette{};
            swoon_ = {};
            changed_ = true;
            return false;
        }
        ++swoon_.at;
    }
    pal_ = swoon_palette();
    changed_ = true;
    return true;
}

void Game::render_swoon(Screen& scr) const {
    auto& px = const_cast<std::vector<uint32_t>&>(scr.pixels());
    const auto& step = swoon_.steps[swoon_.at];
    for (int y = 0; y < kScreenH; ++y)
        for (int x = 0; x < kScreenW; ++x) {
            const int sx = x - step.dx, sy = y - step.dy;
            uint8_t v = screen_[static_cast<size_t>(y) * kScreenW + x];
            if (sy >= 0 && sy < kScreenH && !((sx + sy) & 1))
                v = sx >= 0 && sx < kScreenW ? screen_[static_cast<size_t>(sy) * kScreenW + sx] : 0;
            px[static_cast<size_t>(y) * kScreenW + x] = st_to_argb(pal_[v & 15]);
        }
}

// --- la partie ---

// Variables qui ne font pas partie de l'état sauvegardé
void Game::begin_session() {
    name_bag();
    for (const int v : {kSuspicious, kLastTalk, kShownDay}) set_ds16(v, -1);
    set_ds16(kClockDebt, 0);
    set_ticks(0);
    show_present(false);
    change_energy(0, true);
    for (const int v : {kRightClickUsed, kPianoReady, kHidden, kKnockedOut, kEnd, kNoisesHeard}) set_ds8(v, 0);
    for (const int v : {kLastX, kLastY, kLastMenu, kLastMenuLine}) set_ds16(v, 0);
    for (int k = 0; k <= 0x20; ++k) set_ds8(kExtrasSeen + k, 0);
    set_ds16(kOpening, -1);
}

void Game::enter_game(Reveal reveal, bool dial_shown) {
    draw_room(reveal);
    update_date();
    show_dial(true, dial_shown);
    change_energy(0, false);
    free_mouse();
    set_cursor(3, 5);
    call_service(47, {});
    open_screen();
    call_service(46, {0, live().half_hour});
    call_service(37, {});
}

// Une partie, du début (ou de la sauvegarde) à sa fin
logic::Task<> Game::play_game() {
    set_ds8(kWon, 0);
    set_ds8(kGameOver, 0);
    movers_ = {};                                   // $10D62 : portes, trappes et herses comme au départ
    const auto fresh = (from ? *from : pack_.start_state()).to_logic();
    std::copy(fresh.begin(), fresh.end(), host_.memory().mem.begin() + host_.zone());
    begin_session();
    enter_game(Reveal::Later, false);
    if (load_game()) {
        call_service(22, {});
        begin_session();
        enter_game(Reveal::None, true);
    }
    while (!ds8(kWon) && !ds8(kGameOver)) co_await main_menu();
    if (ds8(kGameOver)) co_await lose_game();
}

logic::Task<> Game::lose_game() {
    call_service(22, {});
    clear_menu_bar();
    if (ds16(kEndKind) == kDead) {
        const int tune = host_.random(0x30, 0x34);
        bank_sound(tune == 0x34 ? 0x39 : tune);
        co_await wait_tune();
        co_await swoon(false);
    } else {
        bank_sound(0x36);
        co_await wait_tune();
        transition(0, 1, 0, 0, 0, 0x13F, 0xC7);
    }
    empty_panel();
    end_screen(ds16(kEndText));
    call_service(46, {0, live().half_hour});
    co_await wait_click(false);
    transition(0, 1, 0, 0, 0, 0x13F, 0xC7);
    call_service(45, {});
    draw_frame(true);
    set_ds8(kGameOver, 0);
}

// Assommé, ou mis à la porte : une demi-heure et un quart de la forme
logic::Task<> Game::wake_up() {
    call_service(22, {});
    for (const int v : {kKnockedOut, kEnd, kHidden}) set_ds8(v, 0);
    empty_panel();
    transition(1, 5, -1, 0x108, 0x6C, 0x13B, 0xC3);
    clear_menu_bar();
    const int start = ticks();
    bank_sound(host_.random(0x30, 0x33));
    co_await wait_tune();
    co_await swoon(false);
    grey_room();
    label(ds16(kEndText), true, 0xF5, 0x0A, 0x32, kEndTexts);
    transition(0, 4, -1, 0, 0, 0x13F, 0xC7);
    draw_frame(true);
    GameState s = live();
    if (ds16(kEndKind) == kThrownOut) s.room = static_cast<int16_t>(pack_.tables().byte(0x0D, s.room - 1));
    set_live(s);
    draw_room(Reveal::None);
    mouse_up();
    call_service(37, {});
    co_await wait_click(false);
    call_service(22, {});
    transition(0, 1, 0, 0, 0, 0x13F, 0xC7);
    s = live();
    ++s.half_hour;
    set_live(s);
    change_energy(-(s.energy / 4), true);
    set_ds16(kShownDay, -1);
    set_ticks(start);
    co_await clock_and_noises({.now = true, .hourly = true, .full_dial = true, .energy = true, .again = true});
    co_await swoon(true);
    free_mouse();
    set_cursor(3, 5);
    call_service(47, {});
    call_service(46, {0, live().half_hour});
    call_service(37, {});
}

// --- ce que le joueur a choisi ---

// Action (menu « Actions ») ou geste (menu « Vous-même ») choisi
logic::Task<> Game::perform(bool self, int choice) {
    using Routine = logic::Task<> (Game::*)();
    static constexpr Routine kActions[] = {&Game::press, &Game::wait_action, &Game::sleep, &Game::close, &Game::search, &Game::read,
                                           &Game::eat, &Game::put, &Game::observe, &Game::open, &Game::take, &Game::look,
                                           &Game::smell, &Game::probe, &Game::lift, &Game::turn};
    static constexpr Routine kSelf[] = {&Game::hide_player, &Game::drop, &Game::examine_hand, &Game::read_hand};
    const std::span<const Routine> list = self ? std::span<const Routine>(kSelf) : std::span<const Routine>(kActions);
    if (choice < 1 || choice > static_cast<int>(list.size())) return nothing();
    return (this->*list[static_cast<size_t>(choice - 1)])();
}

logic::Task<> Game::nothing() { co_return; }

logic::Task<> Game::act() {
    enum Menu { kPanel, kGo, kBag, kAct, kYourself };
    constexpr int kClueLine = 10;
    const int menu = ds16(kMenu), choice = ds16(kMenuLine);
    Tail followed = Tail::Over;
    switch (menu) {
    case kPanel:                                    // panneau de droite : les présents, le pourcentage d'indices
        if (choice == kClueLine) co_await show_clues();
        else if (!ds8(kOwnerHere) && choice >= 1 && choice <= LogicTables::kPersons &&
                 person_room(live().half_hour, choice - 1) == live().room)
            followed = co_await meet(choice - 1);
        break;
    case kGo: co_await travel(choice - 1); break;
    case kBag: swap_bag(); break;
    case kAct: co_await perform(false, choice); break;
    case kYourself: co_await perform(true, choice); break;
    default: break;
    }
    if (!ds8(kEnd)) {
        if (ds8(kOwnerHere) && !ds8(kHidden)) co_await interrogate_person(-1, Reason::None);
        if (followed != Tail::Over) co_await interrogate_person(choice - 1, static_cast<Reason>(followed));
    }
    if (ds8(kKnockedOut)) co_await wake_up();
    set_cursor(3, 5);
    name_bag();
}

logic::Task<> Game::show_clues() {
    constexpr int x1 = 0x28, y1 = 0x4B, x2 = 0xE9, y2 = 0x78, width = 0xA8;
    const int start = ticks();
    const Patch behind = keep(x1, y1, x2, y2);
    draw_panel(0, x1 - 5, y1, width + 0x14);
    call_service(22, {});
    label({0x2D, 0x50, 0x2B}, width);
    label({0x2D, 0x62, 0x2C}, width);
    label_number(live().clues_shown, 0x7C, 0x59);
    transition(1, 5, 6, x1, y1, x2, y2);
    call_service(37, {});
    co_await pick_line({}, 0, 0);
    call_service(22, {});
    put_back(behind, true);
    call_service(37, {});
    set_ticks(start);
}

// « Accoster » ou « Suivre » quelqu'un
logic::Task<Game::Tail> Game::meet(int person) {
    const LogicTables& t = pack_.tables();
    co_await pause(11);
    clear_menu_bar();
    const int left = t.word(0x109, 0), right = left + t.byte(0x102, 9);
    menu_list(menu_texts(0x10A, person, 1), kInterfaceTexts, left, 0);
    const Patch behind = keep(left, 0x0C, right, 0x24);
    menu_list(menu_texts(0x108, 0, 2), kInterfaceTexts, left, 0x0C);
    const int start = ticks();
    if (interrogate == person) {                    // mode de test : interroger quelqu'un
        const auto at = t.question_click();
        host_.click(at[0], at[1]);
        interrogate = -1;
    }
    logic::Host::Input in;
    while (true) {
        in = host_.read_input();
        set_ds16(kMouseX, in.x);
        set_ds16(kMouseY, in.y);
        if (in.button) break;
        co_await runner_.next_slice();
    }
    set_ticks(start);
    int choice = 0;
    while (choice < 2 && !(in.x >= left && in.x <= right && in.y >= 12 * choice + 12 && in.y <= 12 * choice + 24)) ++choice;
    if (choice == 2) show_hand();
    put_back(behind, true);
    if (choice == 0) co_await interrogate_person(person, Reason::None);
    if (choice == 1) co_return co_await tail(person);
    co_return Tail::Over;
}

// --- le piano ---

// Une pièce dans le piano : il joue l'air choisi. Si son pied a été tourné, il imprime aussi une feuille dans sa cache.
// Le 31, avant 14 h 30, l'assassin s'en aperçoit : le joueur est tué vers 15 h (GameState::threat), dès qu'il est seul.
// Le 1er février, à partir de 7 h, c'est sans danger.
logic::Task<> Game::play_piano() {
    static constexpr int kFirstSheet[kTunes] = {0xAE, 0xAF, 0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0x8B, 0xBB};
    static constexpr int kSecondSheet[kTunes] = {0xBC, 0xBD, 0xBE, 0xBF, 0xA2, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9};
    const LogicTables& t = pack_.tables();
    const int start = ticks();
    GameState s = live();
    s.hand = -1;
    set_live(s);
    load_image(kDocuments, 0);
    call_service(22, {});
    draw_logic_image(ds32(kLoaded));
    std::vector<Line> tunes;
    for (int k = 0; k < kTunes; ++k) tunes.push_back({0x1E, 8 * k + 0x23, t.byte(0xF1, k)});
    const int first = text_base(ds32(kTextTables) + kEndTexts) - 1;
    for (const Line& l : tunes) text(first + l.id, l.x, l.y, 0xB4, 1, vga_color(0), 8);
    clear_menu_bar();
    say(-1, kNarration, kChooseTune, false);
    transition(1, 4, -2, 4, 0x0C, 0x13B, 0xC7);
    call_service(37, {});
    const int tune = co_await pick_line(tunes, 0xB4, start);
    s = live();
    if (tune >= 0 && ds8(kPianoReady) && !s.threat) {
        if (s.half_hour > 23 && s.half_hour < 35) {
            s.threat = static_cast<int16_t>(host_.random(1, 2) + 29 - s.half_hour);
            s.containers[kPianoBox][kPianoPlace] = static_cast<int16_t>(kFirstSheet[tune]);
        }
        if (s.half_hour > 61) {
            s.threat = -1;
            s.containers[kPianoBox][kPianoPlace] = static_cast<int16_t>(kSecondSheet[tune]);
        }
        set_live(s);
        set_ds8(kPianoReady, 0);
    }
    draw_room(Reveal::Room, false);
    if (tune >= 0) call_service(44, {0, tune});
    set_ticks(start);
}

// --- le questionnaire final ---

logic::Task<> Game::open_gate() {
    call_service(50, {0, 0});
    message(kGateOpens);
    if (co_await answer_quiz()) co_await win_game();
    else if (!ds8(kEnd)) {
        free_mouse();
        call_service(50, {0, 0});
        co_await pause(kGateDelay);
    }
}

// Vrai si toutes les réponses sont bonnes. Une erreur mène à d'autres questions, mais la partie n'est plus gagnée.
logic::Task<bool> Game::answer_quiz() {
    constexpr int x1 = 4, y1 = 0x0B, x2 = 0x103, y2 = 0xAE, line = 9, first_answer = 0x30;
    const LogicTables& t = pack_.tables();
    const int start = ticks();
    co_await pause(kGateDelay);
    call_service(22, {});
    clear_menu_bar();
    grey_room();
    const Patch behind = keep(x1, y1, x2, y2);
    label(kQuizIntro, true, 0xD7, 0x18, 0x2C, kQuizTexts, line);
    transition(0, 4, -1, 0, 0, 0x13F, 0xC7);
    call_service(37, {});
    co_await wait_click(false);

    int points = 0;
    bool right = true;
    for (int question : t.quiz())
        while (question >= 0) {
            const LogicTables::QuizQuestion q = t.quiz_question(question);
            call_service(22, {});
            set_cursor(0, 5);
            put_back(behind, false);
            label(question, true, 0xFF, 4, 0x18, kQuizTexts, line);
            const int count = static_cast<int>(q.answers.size());
            for (int k = 0; k < count; ++k) label(q.answers[k], true, 0xFF, 4, first_answer + line * k, kQuizTexts, line);
            transition(0, 5, 6, 4, 0x0C, x2, y2);
            call_service(37, {});
            int answer = -1;
            while (answer < 0 || answer >= count) {
                const auto in = host_.read_input();
                answer = in.button ? (in.y - first_answer) / line : -1;
                if (!in.button) co_await runner_.next_slice();
            }
            if (answer == q.right) points += q.points;
            else right = false;
            question = answer == q.right ? q.if_right : q.if_wrong;
        }
    set_cursor(4, 5);
    mouse_up();
    if (!right) {
        call_service(22, {});
        put_back(behind, false);
        label(kQuizFailed, true, 0xD7, 0x18, 0x2C, kQuizTexts, line);
        label(kQuizVerdict + (points == 100 ? 99 : points) / 25, true, 0xD7, 0x18, 0x3A, kQuizTexts, line);
        transition(0, 5, 6, 4, 0x0C, x2, y2);
        call_service(37, {});
        co_await wait_click(false);
        call_service(22, {});
        draw_frame(true);
        draw_room(Reveal::None, false);
        set_ticks(start);
        set_ds16(kShownDay, -1);
        clock({.now = true, .hourly = true, .full_dial = true, .energy = true, .extras = true});
        transition(0, 4, -1, 0, 0, 0x13F, 0xC7);
        set_cursor(3, 5);
        call_service(37, {});
    }
    set_ticks(start);
    co_return right;
}

// La lettre de Marie, puis l'épilogue. L'original attend ensuite qu'on éteigne la machine ; ici, une autre partie commence.
logic::Task<> Game::win_game() {
    call_service(22, {});
    draw_frame(true);
    set_ds16(kShownDay, -1);
    clock({.now = true, .hourly = true, .full_dial = true, .energy = true, .extras = true});
    load_image(kDocuments, 0);
    draw_logic_image(ds32(kLoaded));
    text(text_base(ds32(kTextTables) + kEndTexts) + kLetter - 1, 0x1E, 0x1E, 0xC2, 1, vga_color(0), 8);
    say(0, kNarration, kReading, false);
    transition(0, 4, -2, 0, 0, 0x13F, 0xC7);
    call_service(37, {});
    co_await wait_click(false);
    call_service(22, {});
    end_screen(kEpilogue);
    call_service(37, {});
    co_await wait_click(false);
    call_service(22, {});
    set_ds8(kWon, 1);
    set_ds8(kEnd, 1);
}

}  // namespace maupiti
