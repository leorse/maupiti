#include "travel_check.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <utility>
#include <string>
#include <vector>

#include "game.hpp"

namespace maupiti {

namespace {

constexpr int kFirstVar = 0x40, kLastVar = 0xB08;   // variables de la logique (DS)

struct Case {
    int room, line, half_hour;
    bool loaded;                                    // tout ouvert, objets visibles pris, clefs en poche
    std::array<int, 2> point{-1, -1};               // endroit montré (choix sur écran)
};

GameState start_of(const Pack& pack, const Case& c) {
    const LogicTables& t = pack.tables();
    GameState s = pack.start_state();
    s.advance_to({c.half_hour, 2}, t);
    s.room = static_cast<int16_t>(c.room);
    s.enter_room(t);
    if (c.loaded) {
        for (auto& r : s.open) r.fill(1);
        for (auto& o : s.takeables) o = 2;
        s.last_visit.fill(GameTime::kFirst);
        s.jars_at = {0xA6, 0xAB, 0xA8};
        for (int r = 1; r <= LogicTables::kRooms; ++r)      // passages secrets, corde du puits…
            for (int k = 0; k < LogicTables::kExits; ++k)
                if (t.exit(r, k).kind != LogicTables::Exit::None) s.exits_open[r - 1] = static_cast<int16_t>(k + 1);
        s.bag = {76, 15, -1, -1, -1};
    }
    return s;
}

struct Outcome {
    std::vector<uint8_t> vars;
    std::vector<uint32_t> image;
    int room, half_hour, step, energy, confidence;
    bool ended;
};

Outcome play(const Pack& pack, const std::filesystem::path& dir, const Case& c, bool original) {
    Game game(pack, dir, nullptr);
    game.original_logic = original;
    game.transitions = false;
    game.moving_sprites = false;                    // départs décalés de quelques trames d'une logique à l'autre
    game.clock_stopped = true;                      // seul le trajet fait passer le temps
    game.from = start_of(pack, c);
    if (!game.start()) throw std::runtime_error(game.error());
    auto run = [&](int slices) { for (int k = 0; k < slices; ++k) game.update(50); };
    const LogicTables& t = pack.tables();
    const int x = t.word(0xF3, 0) + 12;
    run(6);
    game.click(x, 6);
    run(4);
    game.click(x, 12 + 12 * c.line + 6);
    run(14);
    if (c.point[0] >= 0) { game.click(c.point[0], c.point[1]); run(20); }
    run(30);
    Outcome o;
    auto& cpu = game.host().cpu();
    const uint32_t base = game.host().zone() - 0x166;
    for (int a = kFirstVar; a <= kLastVar; ++a) o.vars.push_back(cpu.rb(base + a));
    Screen scr;
    game.render(scr);
    o.image = scr.pixels();
    const GameState s = game.live();
    o.room = s.room; o.half_hour = s.half_hour; o.step = s.step; o.energy = s.energy; o.confidence = s.confidence;
    o.ended = cpu.rb(base + 0x134) != 0 || cpu.rb(base + 0x86) != 0;
    return o;
}

std::vector<Case> cases(const Pack& pack) {
    const LogicTables& t = pack.tables();
    static constexpr int kHours[] = {20, 27, 32, 38, 46, 50, 56, 63, 71, 80, 88, 92};
    std::vector<Case> out;
    int turn = 0;
    for (int room = 1; room <= LogicTables::kRooms; ++room)
        for (int line = 0; line < LogicTables::kExits; ++line) {
            const auto e = t.exit(room, line);
            if (e.kind == LogicTables::Exit::None) continue;
            std::vector<std::array<int, 2>> points{{-1, -1}};
            if (e.kind == LogicTables::Exit::OnScreen) {
                points = {{60, 14}, {250, 170}};    // et deux endroits quelconques
                for (const auto& rects : t.zones(room, false))
                    if (!rects.empty()) points.push_back({rects[0].x1 + 3, rects[0].y1 + 3});
            }
            for (const auto& p : points)
                for (int k = 0; k < (p[0] < 0 ? 4 : 2); ++k)
                    out.push_back({room, line, kHours[(turn++ * 5) % 12], k % 2 == 1, p});
        }
    return out;
}

}  // namespace

int check_travel(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    const auto all = cases(pack);
    int done = 0, bad = 0, moved = 0, ended = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        if (static_cast<int>(i % parts) != part) continue;
        const Case& c = all[i];
        const Outcome a = play(pack, dir, c, true), b = play(pack, dir, c, false);
        ++done;
        moved += a.room != c.room;
        ended += a.ended;
        std::string diff;
        int count = 0;
        for (size_t k = 0; k < a.vars.size(); ++k)
            if (a.vars[k] != b.vars[k] && ++count <= 12) {
                char t[32];
                std::snprintf(t, sizeof t, " %zX:%02X/%02X", k + kFirstVar, a.vars[k], b.vars[k]);
                diff += t;
            }
        size_t pixels = 0;
        for (size_t k = 0; k < a.image.size(); ++k) pixels += a.image[k] != b.image[k];
        if (!count && !pixels) continue;
        ++bad;
        std::printf("lieu %d ligne %d à %s%s point %d,%d : lieu %d/%d, %d variables%s, %zu points\n", c.room, c.line + 1,
                    GameTime{c.half_hour, 2}.str().c_str(), c.loaded ? " (chargé)" : "", c.point[0], c.point[1], a.room,
                    b.room, count, diff.c_str(), pixels);
    }
    std::printf("part %d/%d : %d trajets, %d arrivés ailleurs, %d fins ou pertes de connaissance, %d différents\n", part,
                parts, done, moved, ended, bad);
    return bad;
}

// --- actions : une longue suite d'actions dans chaque lieu, jouée en parallèle par les deux logiques ---

namespace {

struct Step {
    std::string name;
    std::vector<std::array<int, 3>> clicks;         // x, y, bouton
    int hand = -2;                                  // objet mis en main avant (-2 : inchangé)
};

constexpr const char* kVerbNames[] = {"appuyer", "attendre", "dormir", "fermer", "fouiller", "lire", "manger", "mettre",
                                      "observer", "ouvrir", "prendre", "regarder", "sentir", "sonder", "soulever", "tourner"};

// Clics d'une action : ligne du menu, endroit montré ; puis, en fouillant, ce qu'on fait de l'objet trouvé
std::vector<Step> script(const Pack& pack, const GameState& start, std::mt19937& rng, int count) {
    const LogicTables& t = pack.tables();
    std::vector<std::array<int, 2>> points;
    for (const bool scenery : {false, true})
        for (const auto& rects : t.zones(start.room, scenery))
            if (!rects.empty()) points.push_back({(rects[0].x1 + rects[0].x2) / 2, (rects[0].y1 + rects[0].y2) / 2});
    points.push_back({290, 190});                   // objets posés par terre
    points.push_back({130, 100});
    auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    const int title = t.word(0xF3, 4) + 10, self = t.word(0xF3, 6) + 12, objects = t.word(0xF3, 2) + 12;
    std::vector<Step> out;
    for (int k = 0; k < count; ++k) {
        Step s;
        const int what = pick(24);
        if (what < 16 && (what == 1 || what == 2 || what == 6) && pick(6)) continue;    // le temps passe trop vite
        const auto p = points[pick(static_cast<int>(points.size()))];
        if (what < 20) {
            const int verb = what < 16 ? what : std::array{4, 9, 10, 7}[what - 16];     // fouiller, ouvrir, prendre, mettre
            s.name = kVerbNames[verb];
            s.clicks = {{title, 6, 1}, {verb < 8 ? 100 : 210, 12 * (verb % 8) + 18, 1}};
            if (verb != 1 && verb != 2 && verb != 6 && verb != 8) {
                s.clicks.push_back({p[0], p[1], 1});
                s.name += " " + std::to_string(p[0]) + "," + std::to_string(p[1]);
            }
            if (verb == 7 && pick(3)) s.hand = pick(202);
            if (verb == 4) {
                const int act = 1 + pick(5), x = t.word(0x10C, 2) + 5;
                s.name += " puis " + std::to_string(act);
                for (int n = 0; n < 2; ++n) {
                    s.clicks.push_back({x, 6, 1});
                    s.clicks.push_back({x + 20, 12 * act + 6, 1});
                    s.clicks.push_back({130 + pick(120), 60 + pick(110), 1});           // doigt, page
                    s.clicks.push_back({t.word(0x10C, 0) + 5, 6, 1});                   // continuer
                }
                s.clicks.push_back({t.word(0x10C, 4) + 5, 6, 1});                       // arrêter
            }
        } else if (what < 23) {
            const int line = pick(4);
            s.name = std::array{"se cacher", "déposer", "examiner", "lire en main"}[line];
            s.clicks = {{self, 6, 1}, {self + 10, 12 * line + 18, 1}};
            if (line == 0) s.clicks.push_back({p[0], p[1], 1});
            if (line && !pick(3)) s.hand = pick(202);
        } else {
            const int slot = pick(3);
            s.name = "sac " + std::to_string(slot + 1);
            s.clicks = {{objects, 6, 1}, {objects + 5, 12 * slot + 18, 1}};
        }
        s.clicks.push_back({150, 190, 1});          // referme un document ou la loupe
        out.push_back(std::move(s));
    }
    return out;
}

// Suite ciblée : chaque réponse particulière du lieu, dans un ordre tiré au sort ; objets à leur place, bénitiers,
// et objets à secret (`secret`) dont on presse les marques dans l'ordre
std::vector<Step> targeted(const Pack& pack, const GameState& start, std::mt19937& rng, int secret) {
    const LogicTables& t = pack.tables();
    const int title = t.word(0xF3, 4) + 10, self = t.word(0xF3, 6) + 12, act_x = t.word(0x10C, 2) + 5;
    auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    std::vector<Step> out;
    static constexpr std::pair<Verb, int> kLines[] = {
        {Verb::Press, 0}, {Verb::Close, 3}, {Verb::Search, 4}, {Verb::Read, 5}, {Verb::Put, 7}, {Verb::Open, 9},
        {Verb::Take, 10}, {Verb::Look, 11}, {Verb::Smell, 12}, {Verb::Probe, 13}, {Verb::Lift, 14}, {Verb::Turn, 15}, {Verb::Hide, -1}};
    for (const bool scenery : {false, true}) {
        const auto zones = t.zones(start.room, scenery);
        for (const auto& [verb, line] : kLines) {
            if (t.default_text(verb, scenery) < 0) continue;
            if (secret && (verb != Verb::Search && verb != Verb::Open)) continue;
            for (const auto& r : t.replies(verb, start.room, scenery)) {
                if (r.zone >= static_cast<int>(zones.size()) || zones[r.zone].empty()) continue;
                const Rect& at = zones[r.zone][pick(static_cast<int>(zones[r.zone].size()))];
                Step s;
                const int x = at.x1 + 2, y = at.y1 + 2;
                s.name = (line < 0 ? "se cacher" : kVerbNames[line]) + (" zone " + std::to_string(r.zone)) + (scenery ? " du fond" : "");
                if (line < 0) s.clicks = {{self, 6, 1}, {self + 10, 18, 1}, {x, y, 1}};
                else s.clicks = {{title, 6, 1}, {line < 8 ? 100 : 210, 12 * (line % 8) + 18, 1}, {x, y, 1}};
                if (verb == Verb::Search) {
                    for (int n = 0; n < (secret ? 7 : 3); ++n) {
                        const int act = secret ? 5 : 1 + pick(5);
                        std::array<int, 3> point{130 + pick(120), 60 + pick(110), 1};
                        if (secret) {
                            const int marks = secret == 0x28 ? 0x1E0 : 0x1E5, cell = t.byte(0xC5, secret);
                            const int m = t.byte(marks + 3, std::min(n, t.byte(marks, 3)));
                            point = {(5 - cell % 6) * 0x33 + 10 + t.word(marks + 1, m) + 2 - 14,
                                     (3 - cell % 24 / 6) * 0x2F + 8 + t.byte(marks + 2, m) + 2, 1};
                        }
                        s.clicks.push_back({act_x, 6, 1});
                        s.clicks.push_back({act_x + 20, 12 * act + 6, 1});
                        s.clicks.push_back(point);
                    }
                    s.clicks.push_back({t.word(0x10C, 4) + 5, 6, 1});
                }
                if (verb == Verb::Put) {            // l'objet que cet endroit attend, ou un bénitier
                    const auto items = t.takeables(start.room);
                    if (start.room == 30) s.hand = 0xA6 + pick(6);
                    else if (!items.empty() && pick(4)) s.hand = items[pick(static_cast<int>(items.size()))].object;
                    const int wanted = t.accepts(t.reply(Verb::Put, scenery, start.room, r.zone).index);
                    for (int o = 0; o < 202 && start.room != 30; ++o)
                        if (t.category(o) == wanted && !pick(3)) s.hand = o;
                }
                s.clicks.push_back({150, 190, 1});
                const int times = secret ? 1 : start.room == 30 ? 4 : verb == Verb::Search || verb == Verb::Open || verb == Verb::Put || verb == Verb::Take ? 2 : 1;
                for (int n = 0; n < times; ++n) out.push_back(s);
            }
        }
    }
    for (int n = 0; n < 6 && !secret; ++n) {        // reposer un objet du lieu
        const auto items = t.takeables(start.room);
        if (items.empty()) break;
        Step s;
        s.name = "déposer";
        s.hand = items[pick(static_cast<int>(items.size()))].object;
        s.clicks = {{self, 6, 1}, {self + 10, 30, 1}, {150, 190, 1}};
        out.push_back(s);
    }
    std::shuffle(out.begin(), out.end(), rng);
    if (secret) std::stable_partition(out.begin(), out.end(), [](const Step& s) { return s.name[0] == 'o'; });
    return out;
}

struct Player {
    const LogicTables& tables;
    Game game;
    // wary, last : personnage qui se méfie, dernier interrogé ; stay : garde l'interrogatoire commencé dès l'arrivée
    Player(const Pack& pack, const std::filesystem::path& dir, const GameState& s, bool original, bool stay = false,
           int wary = -1, int last = -1) : tables(pack.tables()), game(pack, dir, nullptr) {
        game.original_logic = original;
        game.quick_speech = true;
        game.moving_sprites = false;                // même code des deux côtés, mais départs décalés de quelques trames
        game.clock_stopped = true;
        game.save_file = std::filesystem::temp_directory_path() / "maupiti-controle" /
                         (std::to_string(std::random_device{}()) + (original ? "o" : "r") + ".mau");
        game.from = s;
        game.on_voice = [this](int, const std::vector<uint16_t>& w) {
            for (size_t k = 0; k < std::min<size_t>(w.size(), 4); ++k) said += " " + std::to_string(static_cast<int16_t>(w[k]));
        };
        if (!game.start()) throw std::runtime_error(game.error());
        if (stay) {
            auto& cpu = game.host().cpu();
            const uint32_t ds = game.host().zone() - 0x166;
            cpu.ww(ds + 0x7E, static_cast<uint16_t>(wary));
            cpu.ww(ds + 0x80, static_cast<uint16_t>(last));
        }
        run(6);
        if (!stay) leave_talk();                    // quelqu'un prend la parole dès l'arrivée
    }
    void run(int slices) { for (int k = 0; k < slices; ++k) game.update(50); }
    void play(const Step& s) {
        if (s.hand > -2) hold(s.hand);
        for (const auto& c : s.clicks) {
            if (game.talk().active) break;          // un personnage présent a pris la parole
            game.click(c[0], c[1], c[2]);
            run(6);
        }
        run(6);
        leave_talk();
    }
    // met un objet en main, et son nom comme le fait le jeu (main vide : l'original lit avant la table un nom jamais affiché)
    void hold(int object) {
        GameState g = game.live();
        g.hand = static_cast<int16_t>(object);
        game.set_live(g);
        auto& host = game.host();
        const uint32_t ds = host.zone() - 0x166;
        const uint32_t at = host.cpu().rw(ds + 0x10C) | static_cast<uint32_t>(host.cpu().rw(ds + 0x10E)) << 16;
        host.set_be16(at, static_cast<uint16_t>(object < 0 ? 0xFF : tables.beyond(0xC6, object)));
    }
    // d'abord x, puis y : la logique d'origine les lit l'un après l'autre, et la souris bougerait entre les deux
    void hover(int x, int y) { game.mouse(x, 100); run(3); game.mouse(x, y); run(8); }
    void leave_talk() { for (int k = 0; k < 6 && game.talk().active; ++k) { ++stops; game.click(300, 6); run(12); } }   // « Stop »
    void click(int x, int y, int slices, int button = 1) { game.click(x, y, button); run(slices); }
    // fait passer le temps du jeu (60 = 5 minutes), comme si le joueur ne faisait rien
    void let_pass(int ticks) {
        auto& host = game.host();
        const uint32_t ds = host.zone() - 0x166;
        const uint32_t at = host.cpu().rw(ds + 0xE0) | static_cast<uint32_t>(host.cpu().rw(ds + 0xE2)) << 16;
        host.set_be16(at, static_cast<uint16_t>(host.be16(at) + ticks));
        run(8);
        leave_talk();
    }
    int stops = 0;
    std::string said;                               // répliques prononcées : numéro et hauteur de la voix
    uint8_t var(int a) { return game.host().cpu().rb(game.host().zone() - 0x166 + static_cast<uint32_t>(a)); }
    bool over() { return var(0x134) || var(0x86) || var(0x132); }
};

// Variables et points de l'écran qui diffèrent d'une partie à l'autre ; vide : aucun
std::string differences(Player& a, Player& b) {
    std::string diff;
    int count = 0;
    for (int v = kFirstVar; v <= kLastVar; ++v)
        if (a.var(v) != b.var(v) && ++count <= 14) {
            char t[32];
            std::snprintf(t, sizeof t, " %X:%02X/%02X", v, a.var(v), b.var(v));
            diff += t;
        }
    // tables hors de ces variables : noms du sac et de l'objet en main, reflets (images, places), bornes de la souris
    static constexpr struct { const char* name; int pointer, from, size; } kTables[] = {
        {"sac", 0x108, 0, 10}, {"main", 0x10C, 0, 2}, {"reflets", 0x110, 0, 20}, {"reflets x", 0x114, 0, 10}, {"reflets y", 0x118, 0, 10},
        {"bornes", 0xDC, 0x0C, 8}};
    for (const auto& table : kTables) {
        auto bytes = [&](Player& p) {
            auto& cpu = p.game.host().cpu();
            const uint32_t ds = p.game.host().zone() - 0x166 + static_cast<uint32_t>(table.pointer);
            const uint32_t at = (static_cast<uint32_t>(cpu.rw(ds + 2)) << 16 | cpu.rw(ds)) + static_cast<uint32_t>(table.from);
            std::vector<uint8_t> out;
            for (int k = 0; k < table.size; ++k) out.push_back(cpu.rb(at + static_cast<uint32_t>(k)));
            // place vide : l'original lit avant la table des noms, et n'affiche jamais ce nom
            const GameState s = p.game.live();
            for (size_t k = 0; k < out.size() && table.pointer <= 0x10C && table.pointer >= 0x108; ++k)
                if ((table.pointer == 0x10C ? s.hand : s.bag[k / 2]) == -1) out[k] = 0;
            return out;
        };
        const auto one = bytes(a), two = bytes(b);
        if (one == two) continue;
        ++count;
        diff += std::string(" ") + table.name + ":";
        for (const auto* v : {&one, &two}) {
            if (v == &two) diff += "/";
            for (const uint8_t x : *v) { char t[4]; std::snprintf(t, sizeof t, "%02X", x); diff += t; }
        }
    }
    size_t pixels = 0;
    Screen sa, sb;
    for (int more = 0; more < 4; ++more) {          // une animation en cours peut être décalée d'une image
        a.game.render(sa);
        b.game.render(sb);
        pixels = 0;
        for (size_t k = 0; k < sa.pixels().size(); ++k) pixels += sa.pixels()[k] != sb.pixels()[k];
        if (!pixels) break;
        a.run(20);
        b.run(20);
    }
    if (!count && !pixels) return {};
    if (const char* f = std::getenv("MAUPITI_ECARTS")) {
        sa.save_bmp(std::string(f) + "_original.bmp");
        sb.save_bmp(std::string(f) + "_reecrit.bmp");
    }
    return " " + std::to_string(count) + " variables" + diff + ", " + std::to_string(pixels) + " points";
}

// L'interrogatoire en cours, pour la comparaison
std::string talk_of(Player& p) {
    const auto& k = p.game.talk();
    const std::string voices = " voix" + std::exchange(p.said, {});
    if (!k.active) return "terminé" + voices;
    return "texte " + std::to_string(k.text) + " question " + std::to_string(k.question) + "." + std::to_string(k.question ? k.item : 0) +
           " humeur " + std::to_string(k.mood) + " contrainte " + std::to_string(k.pressure) + (k.refuses ? " refuse" : "") + voices;
}

}  // namespace

int check_actions(const Pack& pack, const std::filesystem::path& dir, int part, int parts, int length, bool aimed) {
    static constexpr int kHours[] = {20, 32, 50, 27, 57, 71};
    int done = 0, bad = 0, suites = 0, n = 0;
    std::map<std::string, int> effective;           // actions qui ont changé l'état de la partie, par verbe
    for (int room = 1; room <= LogicTables::kRooms; ++room) {
        if (pack.tables().zones(room, false).empty()) continue;
        for (int variant = aimed ? 4 : 0; variant < (aimed ? 8 : 4); ++variant) {
            if (n++ % parts != part) continue;
            std::mt19937 rng(static_cast<unsigned>(room * 100 + variant));
            GameState s = start_of(pack, {room, 0, kHours[(room + variant) % 6], variant % 2 == 1});
            if (variant == 3) s.takeables.fill(0);
            if (room == 30) s.takeables = pack.start_state().takeables;
            const int secret = variant == 6 ? 0x28 : variant == 7 ? 0x31 : 0;
            if (secret) {
                for (auto& c : s.containers) c = {static_cast<int16_t>(secret), -1, -1, -1, -1};
                for (auto& c : s.hideouts) c = {static_cast<int16_t>(secret), -1, -1, -1, -1};
            }
            ++suites;
            auto a = std::make_unique<Player>(pack, dir, s, true), b = std::make_unique<Player>(pack, dir, s, false);
            std::string before = "-";
            int played = 0, last = 0, stuck = 0;
            for (const Step& step : aimed ? targeted(pack, s, rng, secret) : script(pack, s, rng, length)) {
                const GameState was = a->game.live();
                if (a->game.talk().active) ++stuck;
                a->play(step);
                b->play(step);
                ++done;
                ++played;
                const std::string diff = differences(*a, *b);
                const GameState now = a->game.live();
                if (now.to_logic() != was.to_logic()) last = played, ++effective[step.name.substr(0, step.name.find(' '))];
                if (!diff.empty()) {
                    ++bad;
                    std::printf("lieu %d suite %d à %s, main %d, %s (après %s) :%s\n", room, variant,
                                GameTime{was.half_hour, was.step}.str().c_str(), step.hand > -2 ? step.hand : was.hand,
                                step.name.c_str(), before.c_str(), diff.c_str());
                    std::fflush(stdout);
                    break;
                }
                before = step.name;
                if (a->over()) break;
            }
            if (const char* f = std::getenv("MAUPITI_SUITES")) {      // pour repérer une partie qui ne répond plus
                Screen sa;
                a->game.render(sa);
                sa.save_bmp(std::string(f) + "_" + std::to_string(room) + "_" + std::to_string(variant) + ".bmp");
                std::printf("lieu %d suite %d : %d actions, dernier effet à la %de, %d clics sur « Stop », %d bloquées, fin de partie %d\n", room, variant, played, last,
                            a->stops, stuck, a->over());
            }
        }
    }
    std::printf("part %d/%d : %d actions en %d suites, %d suites différentes ; avec effet :", part, parts, done, suites, bad);
    for (const auto& [verb, k] : effective) std::printf(" %s %d", verb.c_str(), k);
    std::printf("\n");
    return bad;
}

// --- emploi du temps : chaque lieu, de la première à la dernière demi-heure ---

int check_clock(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    const LogicTables& t = pack.tables();
    int done = 0, bad = 0, games = 0, n = 0;
    std::map<int, int> endings;                     // textes de fin rencontrés
    for (int room = 1; room <= LogicTables::kRooms; ++room) {
        if (t.zones(room, false).empty()) continue;
        for (int variant = 0; variant < 3; ++variant) {
        for (int span = 0; span < 4; ++span) {      // un quart du séjour à la fois
            if (n++ % parts != part) continue;
            std::mt19937 rng(static_cast<unsigned>(room * 100 + variant * 10 + span));
            const int until = std::min(GameTime::kFirst + 19 * (span + 1), 94);
            // la partie s'arrête souvent (surpris, noyé, épuisé…) : on en reprend une autre un peu plus tard
            for (int from = GameTime::kFirst + 19 * span; from < until;) {
                GameState s = start_of(pack, {room, 0, from, variant == 1});
                if (variant == 2) {                 // objets des personnages dérobés, caisson, confiance au plus bas
                    for (auto& c : s.containers) c.fill(-1);
                    s.threat = static_cast<int16_t>(1 + rng() % 4);
                    s.confidence = static_cast<int16_t>(static_cast<int>(rng() % 4) - 1);
                    s.energy = static_cast<int16_t>(3 + rng() % 40);
                }
                ++games;
                auto a = std::make_unique<Player>(pack, dir, s, true), b = std::make_unique<Player>(pack, dir, s, false);
                while (!a->over() && from < until) {
                    const GameState was = a->game.live();
                    // une demi-heure le plus souvent, parfois cinq minutes ou plus d'une heure
                    // (pas au-delà de minuit : l'original y lirait après la fin de ses tables, partie déjà finie)
                    const int ticks = std::array{360, 360, 360, 60, 95, 800}[rng() % (was.half_hour < 91 ? 6 : 5)];
                    a->let_pass(ticks);
                    b->let_pass(ticks);
                    ++done;
                    const std::string diff = differences(*a, *b);
                    from = std::max<int>(from, a->game.live().half_hour);
                    if (diff.empty()) continue;
                    ++bad;
                    std::printf("lieu %d suite %d, %d de %s à %s :%s\n", room, variant, ticks,
                                GameTime{was.half_hour, was.step}.str().c_str(), a->game.live().time().str().c_str(), diff.c_str());
                    std::fflush(stdout);
                    break;
                }
                if (a->over()) ++endings[a->var(0x76)];
                ++from;
            }
        }
        }
    }
    std::printf("part %d/%d : %d avances en %d parties, %d différentes ; textes de fin :", part, parts, done, games, bad);
    for (const auto& [text, k] : endings) std::printf(" %X (%d)", text, k);
    std::printf("\n");
    return bad;
}

// --- filatures : chaque personnage à chaque demi-heure, suivi quelques étapes ---

int check_tails(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    const LogicTables& t = pack.tables();
    int tails = 0, steps = 0, bad = 0, n = 0;
    std::map<std::string, int> ends;
    for (int h = GameTime::kFirst; h < 92; ++h)
        for (int person = 0; person < LogicTables::kPersons; ++person) {
            const int room = t.person_room(h, person);
            if (room < 1 || room > LogicTables::kRooms || t.zones(room, false).empty()) continue;
            if (n++ % parts != part) continue;
            std::mt19937 rng(static_cast<unsigned>(h * 10 + person));
            const GameState s = start_of(pack, {room, 0, h, false});
            auto a = std::make_unique<Player>(pack, dir, s, true), b = std::make_unique<Player>(pack, dir, s, false);
            for (const uint32_t draws = rng() % 50; auto* p : {a.get(), b.get()})
                for (uint32_t k = 0; k < draws; ++k) p->game.host().random(0, 9);      // d'autres hasards
            const auto name = t.person_click(person), menu = t.question_click();
            std::string end = "sans suite";
            for (int step = -2; step < 9; ++step) {
                const int k = step < 8 && rng() % 6 ? 0 : 1;        // continuer, ou arrêter
                const bool right = step > 1 && !(rng() % 4);
                for (auto* p : {a.get(), b.get()}) {
                    if (step == -2) p->click(name[0], name[1], 8);
                    else if (step == -1) p->click(menu[0], menu[1] + 12, 60);
                    else if (right) p->click(150, 100, 60, 2);
                    else p->click(t.word(0xF6, 2 * k) + 5, 6, 60);
                }
                if (step == -1 && a->game.on_map()) { ++tails; end = "en cours"; }
                const std::string diff = differences(*a, *b);
                if (!diff.empty()) {
                    ++bad;
                    end = "différente";
                    std::printf("personnage %d à %s, lieu %d, étape %d :%s\n", person, GameTime{h, 2}.str().c_str(), room, step, diff.c_str());
                    std::fflush(stdout);
                    break;
                }
                if (step < -1) continue;
                if (a->game.on_map()) { ++steps; continue; }
                if (end != "en cours") break;
                end = a->over() ? "fin de partie" : a->game.talk().active ? "surpris" : k && !right ? "arrêtée" : "perdu de vue";
                for (auto* p : {a.get(), b.get()}) { p->leave_talk(); p->click(150, 100, 60); p->leave_talk(); }
                const std::string after = differences(*a, *b);
                if (!after.empty()) {
                    ++bad;
                    std::printf("personnage %d à %s, lieu %d, au retour (%s) :%s\n", person, GameTime{h, 2}.str().c_str(), room, end.c_str(), after.c_str());
                }
                break;
            }
            ++ends[end];
        }
    std::printf("part %d/%d : %d filatures, %d étapes, %d différentes ;", part, parts, tails, steps, bad);
    for (const auto& [what, k] : ends) std::printf(" %s %d", what.c_str(), k);
    std::printf("\n");
    return bad;
}

// --- interrogatoires : chaque personnage, avec toutes les questions ouvertes, et des échanges tirés au sort ---

int check_talks(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    const LogicTables& t = pack.tables();
    int done = 0, bad = 0, talks = 0, never = 0, visits = 0, n = 0;
    std::map<std::string, int> kinds;
    std::set<std::pair<int, int>> replies;          // {personnage, texte} entendus
    std::set<int> stages;                           // règles franchies
    for (int person = 0; person < LogicTables::kPersons; ++person)
        for (int variant = 0; variant < 24; ++variant) {
            if (n++ % parts != part) continue;
            std::mt19937 rng(static_cast<unsigned>(person * 100 + variant));
            auto pick = [&](int k) { return static_cast<int>(rng() % static_cast<unsigned>(k)); };
            const bool visit = variant % 4 == 3;    // dans sa chambre, où il prend la parole
            int h = 0, room = -1;                   // une heure où il est quelque part
            for (int k = 0; visit && k < 200 && room != LogicTables::kBedroom[person]; ++k) { h = GameTime::kFirst + pick(72); room = t.person_room(h, person); }
            while (room < 1 || t.zones(room, false).empty()) { h = GameTime::kFirst + pick(72); room = t.person_room(h, person); }
            GameState s = start_of(pack, {room, 0, h, false});
            s.unlock_interrogations();
            s.money = static_cast<int16_t>(pick(200));
            s.energy = static_cast<int16_t>(variant % 3 ? 99 : 20 + pick(60));
            s.confidence = 5000;
            std::vector<int> gifts;
            for (int o = 0; o < 202; ++o) if (t.likes(person, o)) gifts.push_back(o);
            auto object = [&]() { return static_cast<int16_t>(!gifts.empty() && pick(2) ? gifts[pick(static_cast<int>(gifts.size()))] : pick(202)); };
            for (auto& o : s.bag) o = object();
            s.bag[4] = -1;
            s.hand = object();
            for (auto& p : s.rule_pressure) p = static_cast<int16_t>(pick(3) ? 0 : pick(8));
            // déclarations notées : celles que les règles de ce personnage attendent
            for (int k = 0; k < 9; ++k) {
                std::vector<LogicTables::RuleStep> wanted;
                for (int q = 1; q <= 5; ++q)
                    for (int item = 0; item < LogicTables::kStride[q]; ++item)
                        for (int r : t.rules_of(q, person * LogicTables::kStride[q] + item))
                            for (int stage = 0; stage < 3; ++stage)
                                if (const auto step = t.rule_step(q, r, stage); step && step->type) wanted.push_back(*step);
                if (wanted.empty() || k == 8) { s.note_person[k] = -1; continue; }
                const auto& w = wanted[pick(static_cast<int>(wanted.size()))];
                s.note_person[k] = static_cast<int16_t>(w.key / LogicTables::kStride[w.type]);
                s.note_type[k] = static_cast<int16_t>(w.type);
                s.note_key[k] = static_cast<int16_t>(w.key);
                s.note_reply[k] = static_cast<int16_t>(w.said);
            }
            const int wary = pick(4) ? -1 : person, last = pick(4) ? -1 : person;
            auto a = std::make_unique<Player>(pack, dir, s, true, true, wary, last), b = std::make_unique<Player>(pack, dir, s, false, true, wary, last);
            const std::array<Player*, 2> both{a.get(), b.get()};
            const auto name = t.person_click(person), menu = t.question_click();
            auto title = [&](int k) { return t.word(0x10E, 2 * k) + 5; };
            auto click = [&](int x, int y, int button = 1) { for (auto* p : both) p->click(x, y, 5, button); };
            std::string what = "aborder", before = "-";
            if (!a->game.talk().active) {
                click(name[0], name[1]);
                click(menu[0], menu[1]);
            } else ++visits;
            for (auto* p : both) p->run(14);
            const bool begun = a->game.talk().active;
            begun ? ++talks : ++never;
            for (int step = 0; step < 40; ++step) {
                const std::string diff = differences(*a, *b);
                ++done;
                ++kinds[what.substr(0, what.find(' '))];
                if (a->game.talk().text > 0) replies.insert({person, a->game.talk().text});
                const std::string talk_a = talk_of(*a), talk_b = talk_of(*b);
                if (!diff.empty() || talk_a != talk_b) {
                    ++bad;
                    std::printf("personnage %d suite %d, lieu %d à %s, étape %d : %s (après %s) :%s\n    %s\n    %s\n", person, variant, room,
                                GameTime{h, 2}.str().c_str(), step, what.c_str(), before.c_str(), diff.c_str(), talk_a.c_str(), talk_b.c_str());
                    std::fflush(stdout);
                    break;
                }
                if (!a->game.talk().active || a->over()) break;
                before = what;
                const int action = pick(24);
                auto argue = [&](int k) {           // ouvre « Argumenter », puis choisit
                    click(title(2), 6);
                    click(title(2), 12 * k + 6);
                };
                if (action < 12) {
                    const int k = pick(15);
                    what = "question " + std::to_string(k);
                    click(title(1), 6);
                    click(0x93 + 0x46, 8 * (k < 4 ? k : k + 1) + 0x28 + 4);
                    if (k < 2) { const int l = pick(36); what += " tranche " + std::to_string(l); click(pick(2) ? 0x73 + 50 : 0xD7 + 50, 8 * (2 + l % 20) + 0x11); }
                    if (k == 3) { const int l = pick(20); what += " sujet " + std::to_string(l); click(0x72 + 60, 8 * (l + 2) + 0x14); }
                } else if (action == 12) { what = "répéter"; click(title(0), 6);
                } else if (action == 13) { what = "à-côté"; click(40, 100);
                } else if (action == 14) { what = "droit"; click(150, 100, 2); click(150, 100);
                } else if (action < 19) {
                    const int k = 1 + pick(3), slot = pick(10);
                    what = std::array{"noter ", "opposer ", "réciter "}[k - 1] + std::to_string(slot);
                    argue(action > 16 ? 2 : k);
                    click(0x91 + 15 * slot + 4, 0x56);
                } else if (action < 21) {
                    const int k = 4 + pick(2), more = pick(4);
                    what = std::string(k == 4 ? "donner" : "montrer") + " objet " + std::to_string(more);
                    argue(k);
                    for (int i = 0; i < more; ++i) click(0xA0 + 30, 0x6D);
                    if (pick(5)) click(0xDC + 30, 0x6D); else { what += " renonce"; click(20, 150); }
                } else if (action == 21) {
                    const int more = pick(12), up = pick(2);
                    what = "soudoyer " + std::to_string(up ? more : -more);
                    argue(6);
                    for (int i = 0; i < more; ++i) click(up ? 0xA0 + 20 : 0xE1 + 20, 0x5E);
                    if (pick(5)) click(0xBE + 20, 0x72); else { what += " renonce"; click(20, 150); }
                } else if (action == 22) { what = "menacer"; argue(7);
                } else {
                    if (step < 10 || pick(2)) { what = "stop"; if (step < 25) continue; click(title(3), 6); }
                    else {
                        what = "silence";
                        for (auto* p : both) {
                            auto& host = p->game.host();
                            const uint32_t ds = host.zone() - 0x166;
                            host.set_be16(host.cpu().rw(ds + 0xE0) | static_cast<uint32_t>(host.cpu().rw(ds + 0xE2)) << 16, 400);
                            p->run(4);
                        }
                    }
                }
                for (auto* p : both) p->run(10);
            }
            const GameState end = a->game.live();
            for (size_t r = 0; r < end.rule_stage.size(); ++r) if (end.rule_stage[r]) stages.insert(static_cast<int>(r));
        }
    // Chaque règle : la question, puis de quoi faire changer la réponse, étape par étape
    int rules = 0, steps = 0, absent = 0;
    for (int q = 1; q <= 5; ++q)
        for (int full = 0; full < LogicTables::kPersons * LogicTables::kStride[q]; ++full)
            for (const int rule : t.rules_of(q, full)) {
                if (n++ % parts != part) continue;
                const int person = full / LogicTables::kStride[q], item = full % LogicTables::kStride[q];
                int h = q == LogicTables::WhyHere ? GameTime::kFirst + item : GameTime::kFirst, room = t.person_room(h, person);
                auto fits = [&]() { return room > 0 && !t.zones(room, false).empty() && room != LogicTables::kBedroom[person]; };
                while (!fits() && q != LogicTables::WhyHere && h < 91) room = t.person_room(++h, person);
                if (room < 1 || t.zones(room, false).empty()) { ++absent; std::printf("règle %d : personnage %d absent\n", rule, person); continue; }
                GameState s = start_of(pack, {room, 0, h, false});
                s.unlock_interrogations();
                s.energy = 99;
                s.money = 900;
                s.confidence = 5000;
                std::vector<LogicTables::RuleStep> path;
                for (int stage = 0; stage < 3; ++stage)
                    if (const auto step = t.rule_step(q, rule, stage)) path.push_back(*step);
                for (int k = 0; k < static_cast<int>(path.size()); ++k)
                    if (path[k].type) {
                        s.note_person[k] = static_cast<int16_t>(path[k].key / LogicTables::kStride[path[k].type]);
                        s.note_type[k] = static_cast<int16_t>(path[k].type);
                        s.note_key[k] = static_cast<int16_t>(path[k].key);
                        s.note_reply[k] = static_cast<int16_t>(path[k].said);
                    }
                auto a = std::make_unique<Player>(pack, dir, s, true, true), b = std::make_unique<Player>(pack, dir, s, false, true);
                const std::array<Player*, 2> both{a.get(), b.get()};
                auto click = [&](int x, int y) { for (auto* p : both) p->click(x, y, 5); };
                auto title = [&](int k) { return t.word(0x10E, 2 * k) + 5; };
                auto argue = [&](int k) {
                    click(title(2), 6);
                    click(title(2), 12 * k + 6);
                };
                auto wait = [&](int k) { for (auto* p : both) p->run(k); };
                auto ask = [&]() {
                    click(title(1), 6);
                    const int k = q <= 3 ? q - 1 : q == 4 ? 4 + item : item < 2 ? 13 + item : 3;
                    click(0x93 + 0x46, 8 * (k < 4 ? k : k + 1) + 0x28 + 4);
                    if (q <= 2) {
                        const int rank = item >= 17 ? item - 17 : item < 2 ? item : item < 16 ? item + 2 : item + 4;
                        click((item < 17 ? 0x73 : 0xD7) + 40, 8 * (rank + 2) + 0x0D + 4);
                    } else if (k == 3) click(0x72 + 60, 8 * item + 0x10 + 4);
                    wait(10);
                };
                auto same = [&](const std::string& after) {
                    ++done;
                    if (a->game.talk().text > 0) replies.insert({person, a->game.talk().text});
                    const std::string diff = differences(*a, *b), talk_a = talk_of(*a), talk_b = talk_of(*b);
                    if (const char* f = std::getenv("MAUPITI_SUITES")) {        // vue après chaque geste
                        Screen shot;
                        a->game.render(shot);
                        shot.save_bmp(std::string(f) + "_" + std::to_string(rule) + "_" + std::to_string(done) + ".bmp");
                        std::printf("règle %d, %s : %s\n", rule, after.c_str(), talk_a.c_str());
                    }
                    if (diff.empty() && talk_a == talk_b) return true;
                    ++bad;
                    std::printf("règle %d, personnage %d question %d.%d, %s :%s\n    %s\n    %s\n", rule, person, q, item, after.c_str(), diff.c_str(),
                                talk_a.c_str(), talk_b.c_str());
                    return false;
                };
                if (!a->game.talk().active) {
                    const auto name = t.person_click(person), menu = t.question_click();
                    click(name[0], name[1]);
                    click(menu[0], menu[1]);
                }
                wait(14);
                if (const auto& k = a->game.talk(); !k.active || k.person != person) {     // l'occupant de la chambre parle à sa place
                    ++absent;
                    std::printf("règle %d : dans le lieu %d à %s, le personnage %d parle au lieu du %d\n", rule, room, GameTime{h, 2}.str().c_str(),
                                k.active ? k.person : -1, person);
                    same("aborder");
                    continue;
                }
                ++rules;
                bool ok = same("aborder");
                if (ok) { ask(); ok = same("question"); }
                const auto& asked = a->game.talk();
                if (asked.question != q || asked.item != item) std::printf("règle %d : question %d.%d au lieu de %d.%d\n", rule, asked.question, asked.item, q, item);
                for (int k = 0; ok && k < static_cast<int>(path.size()); ++k) {
                    int tries = 0;
                    while (ok && a->game.live().rule_stage[rule] == k && tries++ < 6) {
                        if (path[k].type) { argue(2); click(0x91 + 15 * k + 4, 0x56); }
                        else if (tries % 2) argue(7);
                        else { argue(6); for (int i = 0; i < 40; ++i) for (auto* p : both) p->click(0xA0 + 20, 0x5E, 3); click(0xBE + 20, 0x72); }
                        wait(10);
                        ok = same("étape " + std::to_string(k) + ", essai " + std::to_string(tries));
                        for (auto* p : both) { GameState g = p->game.live(); g.energy = 99; p->game.set_live(g); }
                    }
                    if (!ok) break;
                    if (a->game.live().rule_stage[rule] == k) { std::printf("règle %d : étape %d non franchie, type %d clé %d (%d.%d) contrainte %d ; note %d.%d\n", rule, k, path[k].type, path[k].key, q, full, path[k].pressure, a->game.live().note_type[k], a->game.live().note_key[k]); break; }
                    ++steps;
                    stages.insert(rule);
                    ask();
                    ok = same("étape " + std::to_string(k) + ", question reposée");
                }
            }
    std::printf("part %d/%d : %d échanges en %d interrogatoires (%d non commencés), %d différents ; %zu répliques, %d visites, %d règles (%d absents), %d étapes ;", part, parts,
                done, talks, never, bad, replies.size(), visits, rules, absent, steps);
    for (const auto& [kind, k] : kinds) std::printf(" %s %d", kind.c_str(), k);
    std::printf("\nrepliques");
    for (const auto& [p, x] : replies) std::printf(" %d:%d", p, x);
    std::printf("\nregles");
    for (const int r : stages) std::printf(" %d", r);
    std::printf("\n");
    return bad;
}

// --- énigmes, dangers et fins : questionnaire, piano, pertes de connaissance, écrans de fin, panneau de droite ---

int check_ends(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    const LogicTables& t = pack.tables();
    int done = 0, bad = 0, n = 0;
    std::map<std::string, int> kinds;
    std::map<int, int> endings;                     // textes de fin affichés
    std::set<int> questions;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const int action = t.word(0xF3, 4) + 10;

    struct Pair {
        std::unique_ptr<Player> a, b;
        std::string name;
        int step = 0;
        void click(int x, int y, int button = 1) { for (Player* p : {a.get(), b.get()}) p->click(x, y, 14, button); }
        void wait(int slices) { for (Player* p : {a.get(), b.get()}) p->run(slices); }
        void set(int at, int v) {
            for (Player* p : {a.get(), b.get()}) p->game.host().cpu().wb(p->game.host().zone() - 0x166 + static_cast<uint32_t>(at), static_cast<uint8_t>(v));
        }
    };
    auto same = [&](Pair& p, const std::string& what) {
        ++done;
        ++p.step;
        const std::string diff = differences(*p.a, *p.b), ta = talk_of(*p.a), tb = talk_of(*p.b);
        if (const char* f = std::getenv("MAUPITI_SUITES")) {
            Screen shot;
            p.b->game.render(shot);
            shot.save_bmp(std::string(f) + "_" + std::to_string(p.step) + ".bmp");
            std::printf("%s, %d %s : lieu %d à %s\n", p.name.c_str(), p.step, what.c_str(), p.b->game.live().room, p.b->game.live().time().str().c_str());
        }
        if (diff.empty() && ta == tb) return true;
        ++bad;
        std::printf("%s, %s (%d) :%s\n    %s\n    %s\n", p.name.c_str(), what.c_str(), p.step, diff.c_str(), ta.c_str(), tb.c_str());
        std::fflush(stdout);
        return false;
    };
    auto pair = [&](const std::string& name, const GameState& s) {
        ++kinds[name.substr(0, name.find(' '))];
        return Pair{std::make_unique<Player>(pack, dir, s, true), std::make_unique<Player>(pack, dir, s, false), name};
    };
    // texte de la fin en cours, puis clic : réveil, ou nouvelle partie
    auto finish = [&](Pair& p) {
        ++endings[p.a->var(0x76)];
        p.wait(20);
        if (!same(p, "écran de fin")) return;
        p.click(150, 100);
        p.wait(20);
        for (Player* q : {p.a.get(), p.b.get()}) q->leave_talk();
        if (!same(p, "ensuite")) return;
        p.click(action, 6);                         // le jeu répond : « observer »
        p.click(210, 18);
        p.click(150, 100);
        same(p, "observer");
    };
    auto mine = [&]() { return n++ % parts == part; };

    // Agit sur une zone (verbe : ligne du menu « Actions »), là où elle n'est pas recouverte par une autre
    auto use = [&](std::initializer_list<Player*> players, int verb, int zone) {
        const GameState s = (*players.begin())->game.live();
        const auto zones = t.zones(s.room, false);
        for (const Rect& at : zones[static_cast<size_t>(zone)])
            for (int y = at.y1 + 1; y < at.y2; y += 1 + (at.y2 - at.y1) / 6)
                for (int x = at.x1 + 1; x < at.x2; x += 1 + (at.x2 - at.x1) / 6)
                    if (s.zone_at(t, x, y, false) == zone) {
                        for (Player* p : players) {
                            p->click(action, 6, 6);
                            p->click(verb < 8 ? 100 : 210, 12 * (verb % 8) + 18, 6);
                            p->click(x, y, 14);
                        }
                        return true;
                    }
        std::printf("lieu %d : zone %d introuvable (état %d, active %d)\n", s.room, zone, t.toggle(s.room, zone), s.zone_active(t, s.room, zone));
        return false;
    };
    enum { kPutIn = 7, kTakeUp = 10, kTurnOver = 15 };
    // la solution du guide : B3 et B5 contiennent chacun deux mesures, sur les emplacements 1 et 2 ; puis le médaillon
    static constexpr int kB3 = 1, kB3Empty = 0x19, kB5 = 0, kB8 = 4, kPlace1 = 0x0A, kPlace2 = 0x0B, kRing = 0x1F;
    static constexpr std::pair<int, int> kSolution[] = {
        {kTurnOver, kB3}, {kTakeUp, kB5}, {kPutIn, kB3Empty}, {kPutIn, kPlace1}, {kTurnOver, kB3}, {kTakeUp, kB8}, {kPutIn, kB3Empty},
        {kTurnOver, kB3}, {kPutIn, kB3Empty}, {kTurnOver, kB3}, {kPutIn, kB3Empty}, {kTakeUp, kB3}, {kPutIn, kPlace2}};
    int locket = -1, ring = -1;                     // ce que l'anneau attend
    for (const auto& i : t.takeables(30)) if (i.zone == kRing) locket = i.object;
    for (const auto& a : t.replies(Verb::Put, 30, false))
        if (locket >= 0 && t.accepts(t.reply(Verb::Put, false, 30, a.zone).index) == t.category(locket)) ring = a.zone;
    if (std::getenv("MAUPITI_DEBUG")) {
        const GameState s = start_of(pack, {30, 0, 56, false});
        std::printf("médaillon %d, anneau %d\n", locket, ring);
        const auto zones = t.zones(30, false);
        for (size_t z = 0; z < zones.size(); ++z)
            if (!zones[z].empty())
                std::printf("zone %zu : %d,%d-%d,%d état %d actif %d attend %d\n", z, zones[z][0].x1, zones[z][0].y1, zones[z][0].x2, zones[z][0].y2,
                            t.toggle(30, static_cast<int>(z)), s.zone_active(t, 30, static_cast<int>(z)),
                            t.accepts(t.reply(Verb::Put, false, 30, static_cast<int>(z)).index));
        for (const auto& i : t.takeables(30)) std::printf("objet visible %d : zone %d objet %d état %d\n", i.id, i.zone, i.object, s.takeables[static_cast<size_t>(i.id)]);
    }
    auto solve = [&](std::initializer_list<Player*> players, auto&& check) {
        int step = 0;
        for (const auto& [verb, zone] : kSolution) {
            ++step;
            if (step == 12) for (Player* p : players) { GameState g = p->game.live(); g.hand = -1; p->game.set_live(g); }     // repose B8
            if (!use(players, verb, zone) || !check(step)) return false;
        }
        for (Player* p : players) { GameState g = p->game.live(); g.hand = static_cast<int16_t>(locket); p->game.set_live(g); }
        return ring >= 0 && use(players, kPutIn, ring) && check(14) && use(players, kTurnOver, kRing);
    };
    // questions atteignables, et celles où il faut se tromper pour y arriver
    std::vector<std::pair<int, std::set<int>>> reach;
    for (const int root : t.quiz()) {
        std::vector<std::pair<int, std::set<int>>> todo{{root, {}}};
        while (!todo.empty()) {
            const auto [question, wrong] = todo.back();
            todo.pop_back();
            if (question < 0 || std::any_of(reach.begin(), reach.end(), [q = question](const auto& r) { return r.first == q; })) continue;
            reach.push_back({question, wrong});
            const auto q = t.quiz_question(question);
            auto also = wrong;
            also.insert(question);
            todo.push_back({q.if_wrong, also});
            todo.push_back({q.if_right, wrong});
        }
    }
    if (std::getenv("MAUPITI_DEBUG"))
        for (const auto& [question, wrong] : reach) {
            const auto q = t.quiz_question(question);
            std::printf("question %d réponse %d points %d juste %d faux %d%s\n", question, q.answers[static_cast<size_t>(q.right)], q.points, q.if_right,
                        q.if_wrong, wrong.empty() ? "" : " (rattrapage)");
        }
    // le questionnaire : sans faute, puis avec des erreurs au hasard, puis une partie par question
    const int quizzes = 24 + static_cast<int>(reach.size());
    for (int k = 0; k < quizzes; ++k) {
        if (!mine()) continue;
        std::mt19937 rng(static_cast<unsigned>(k));
        GameState s = start_of(pack, {30, 0, 56 + k % 2, false});
        Pair p = pair("questionnaire " + std::to_string(k), s);
        bool ok = solve({p.a.get(), p.b.get()}, [&](int step) { return same(p, "bénitiers, geste " + std::to_string(step)); }), right = true;
        if (!ok) { ++bad; std::printf("questionnaire %d : la solution du guide échoue\n", k); continue; }
        p.wait(20);
        ok = same(p, "la grille");
        p.click(150, 100);                          // consigne
        for (int question : t.quiz())
            while (ok && question >= 0) {
                questions.insert(question);
                ok = same(p, "question " + std::to_string(question));
                const auto q = t.quiz_question(question);
                const int count = static_cast<int>(q.answers.size());
                const bool wrong = k < 24 ? k && static_cast<int>(rng() % 20) < k : reach[static_cast<size_t>(k - 24)].second.count(question) > 0;
                const int answer = wrong ? (q.right + 1 + static_cast<int>(rng() % static_cast<unsigned>(std::max(count - 1, 1)))) % count : q.right;
                if (rng() % 4 == 0) p.click(150, 0x30 + 9 * count + 5);      // à côté
                p.click(100, 0x30 + 9 * answer + 4);
                right &= answer == q.right;
                question = answer == q.right ? q.if_right : q.if_wrong;
            }
        if (!ok) continue;
        if (!same(p, right ? "lettre" : "verdict")) continue;
        p.click(150, 100);
        p.wait(20);
        if (!same(p, right ? "épilogue" : "retour")) continue;
        if (right) continue;                        // l'original s'arrête là : il attend qu'on éteigne la machine
        p.click(action, 6);
        p.click(210, 18);
        p.click(150, 100);
        same(p, "observer");
    }
    if (mine()) {                                   // après la victoire, une nouvelle partie
        GameState s = start_of(pack, {30, 0, 56, false});
        Player p(pack, dir, s, false);
        solve({&p}, [](int) { return true; });
        p.click(150, 100, 20);
        for (int question : t.quiz())
            for (int q = question; q >= 0; q = t.quiz_question(q).if_right) p.click(100, 0x30 + 9 * t.quiz_question(q).right + 4, 14);
        p.click(150, 100, 20);
        const bool won = p.var(0x132) || p.game.live().jars != s.jars;
        p.click(150, 100, 40);
        const GameState now = p.game.live();
        ++kinds["victoire"];
        if (!won || p.var(0x132) || now.jars != s.jars || now.half_hour != s.half_hour) {
            ++bad;
            std::printf("après la victoire : lieu %d à %s, drapeau %d\n", now.room, now.time().str().c_str(), p.var(0x132));
        }
    }
    // le piano : chaque air, à plusieurs heures, pied tourné ou non
    int coin = -1;
    for (int o = 0; o < 202; ++o) if (t.category(o) == 0x0E) coin = o;
    for (int k = 0; k < 68; ++k) {
        if (!mine()) continue;
        static constexpr int kHours[] = {25, 63, 40, 34, 24, 70, 61, 23, 35, 62};
        const int hour = kHours[k % 10], tune = k % 17 - 1;
        GameState s = start_of(pack, {2, 0, hour, false});
        s.bag.fill(-1);
        if (k % 13 == 12) s.threat = -1;
        Pair p = pair("piano " + std::to_string(k) + " à " + GameTime{hour, 2}.str(), s);
        if (k % 5) p.set(0x139, 1);
        for (Player* q : {p.a.get(), p.b.get()}) { GameState g = q->game.live(); g.hand = static_cast<int16_t>(coin); q->game.set_live(g); }
        const auto zones = t.zones(2, false);
        p.click(action, 6);
        p.click(100, 12 * 7 + 18);
        p.click(zones[0x10][0].x1 + 2, zones[0x10][0].y1 + 2);
        p.wait(10);
        if (!same(p, "les airs")) continue;
        if (tune < 0) p.click(250, 180);
        else if (tune < 15) p.click(100, 8 * tune + 0x23 + 3);
        else for (Player* q : {p.a.get(), p.b.get()}) q->let_pass(400);
        p.wait(10);
        if (!same(p, "air " + std::to_string(tune))) continue;
        bool ok = true;
        for (int turn = 0; ok && turn < 16 && !p.a->over(); ++turn) {
            for (Player* q : {p.a.get(), p.b.get()}) q->let_pass(365);
            ok = same(p, "plus tard");
        }
        if (ok && p.a->over()) finish(p);
    }
    // les dangers : chaque lieu, un peu avant chaque heure dangereuse ; puis l'épuisement, la confiance, le dernier soir
    struct Doom { std::string name; int room, hour; int energy = 99, confidence = 50; };
    std::vector<Doom> dooms;
    for (int room = 1; room <= LogicTables::kRooms; ++room) {
        if (t.zones(room, false).empty()) continue;
        for (const auto& d : t.dangers(room)) dooms.push_back({"danger", room, std::max(d.half_hour - 1, GameTime::kFirst)});
        for (const auto& v : t.visit_changes(room)) dooms.push_back({"visite", room, std::max(v.half_hour - 1, GameTime::kFirst)});
        if (room % 5 == 0) dooms.push_back({"épuisement", room, 30 + room, 1});
        if (room % 5 == 1) dooms.push_back({"confiance", room, 30 + room, 99, -1});
        if (room % 5 == 2) dooms.push_back({"dernier", room, 92});
    }
    for (const Doom& d : dooms) {
        if (!mine()) continue;
        GameState s = start_of(pack, {d.room, 0, d.hour, false});
        s.energy = static_cast<int16_t>(d.energy);
        s.confidence = static_cast<int16_t>(d.confidence);
        Pair p = pair(d.name + " lieu " + std::to_string(d.room) + " à " + GameTime{d.hour, 2}.str(), s);
        bool ok = true;
        for (int turn = 0; ok && turn < 14 && !p.a->var(0x134); ++turn) {
            const int before = p.a->game.live().room, end = p.a->var(0x76);
            for (Player* q : {p.a.get(), p.b.get()}) q->let_pass(125);
            ok = same(p, "attendre");
            if (p.a->game.live().room != before || p.a->var(0x76) != end) break;
        }
        if (ok) finish(p);
    }
    // le panneau de droite : indices, et quelqu'un qu'on aborde, qu'on suit ou qu'on laisse
    for (int k = 0; k < 36; ++k) {
        if (!mine()) continue;
        std::mt19937 rng(static_cast<unsigned>(k));
        const int person = k % LogicTables::kPersons;
        int h = 0, room = -1;
        while (room < 1 || t.zones(room, false).empty() || room == LogicTables::kBedroom[person]) {
            h = GameTime::kFirst + static_cast<int>(rng() % 72);
            room = t.person_room(h, person);
        }
        GameState s = start_of(pack, {room, 0, h, false});
        s.clues_shown = static_cast<int16_t>(k * 3);
        Pair p = pair("panneau " + std::to_string(k), s);
        const auto name = t.person_click(person), menu = t.question_click();
        p.click(t.word(0xF7, 0) + 6, t.word(0xF7, 4) + 5);
        if (!same(p, "indices")) continue;
        p.click(150, 180);
        if (!same(p, "indices fermés")) continue;
        p.click(name[0], name[1]);
        if (!same(p, "personnage")) continue;
        if (k % 4 == 0) p.click(30, 150);
        else p.click(menu[0], menu[1] + (k % 4 == 3 ? 12 : 0));
        p.wait(20);
        if (!same(p, "choix")) continue;
        for (Player* q : {p.a.get(), p.b.get()}) q->leave_talk();
        p.click(name[0], name[1]);
        p.click(30, 150);
        same(p, "encore");
    }
    std::printf("part %d/%d : %d comparaisons, %d différentes, %zu questions sur %zu ;", part, parts, done, bad, questions.size(), reach.size());
    for (const auto& [what, k] : kinds) std::printf(" %s %d", what.c_str(), k);
    std::printf(" ; fins");
    for (const auto& [text, k] : endings) std::printf(" %d:%d", text, k);
    std::printf("\nquestions");
    for (const int q : questions) std::printf(" %d", q);
    std::printf("\n");
    return bad;
}

// --- barre de menus et sauvegarde ---

int check_menus(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    const LogicTables& t = pack.tables();
    int done = 0, bad = 0, n = 0;
    std::map<std::string, int> kinds;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    auto bytes = [](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::vector<char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    std::array<int, 5> title{};
    for (int k = 0; k < 5; ++k) title[static_cast<size_t>(k)] = t.word(0xF3, 2 * k) + t.word(0xF3, 2 * k + 1) / 2;

    for (int game = 0; game < 160; ++game) {
        if (n++ % parts != part) continue;
        std::mt19937 rng(static_cast<unsigned>(game));
        auto pick = [&](int k) { return static_cast<int>(rng() % static_cast<unsigned>(k)); };
        int room = 0;
        while (room < 1 || t.zones(room, false).empty()) room = 1 + pick(LogicTables::kRooms);
        GameState s = start_of(pack, {room, 0, GameTime::kFirst + pick(70), pick(2) == 0});
        for (auto& o : s.bag) if (o == -1 && !pick(3)) o = static_cast<int16_t>(pick(166));
        std::stable_partition(s.bag.begin(), s.bag.end(), [](int o) { return o != -1; });
        s.hand = static_cast<int16_t>(pick(2) ? pick(166) : -1);
        s.money = static_cast<int16_t>(pick(3) ? 5 * pick(80) : 0);
        Player a(pack, dir, s, true), b(pack, dir, s, false);
        const std::array<Player*, 2> both{&a, &b};
        std::string trail;
        for (int step = 0; step < 24 && !a.over(); ++step) {
            std::string what;
            const int menu = pick(5), x = title[static_cast<size_t>(menu)];
            switch (const int kind = pick(12)) {
            case 0: case 1: case 2:                 // survol d'un titre
                what = "survoler " + std::to_string(menu);
                for (Player* p : both) { p->hover(x, 6); }
                break;
            case 3: {                               // survol entre deux titres, ou du décor
                const int at = pick(kScreenW), y = pick(3) ? pick(12) : 12 + pick(180);
                what = "passer " + std::to_string(at) + "," + std::to_string(y);
                for (Player* p : both) { p->hover(at, y); }
                break;
            }
            case 4:                                 // le temps passe, menu ouvert ou non
                what = "attendre";
                for (Player* p : both) p->let_pass(20 + 40 * (step % 3));
                break;
            case 5: {                               // clic à côté de la liste
                what = "cliquer ailleurs";
                const int at = 4 + pick(250), y = 185 + pick(10);
                for (Player* p : both) p->click(at, y, 14);
                break;
            }
            case 6:
                what = "clic droit";
                for (Player* p : both) p->click(100, 90, 14, 2);
                break;
            case 7: case 8: {                       // sauvegarder
                what = "sauvegarder";
                for (Player* p : both) { p->hover(title[4], 6); p->click(title[4] - 20, 12 + 6, 14); }
                const auto kept = bytes(b.game.save_file);
                if (kept.empty() && bytes(a.game.save_file).empty()) { ++kinds["rien à sauver"]; break; }      // le clic a désigné un endroit
                if (kept.size() != GameState::kAtariSize || kept != bytes(a.game.save_file)) {
                    ++bad;
                    std::printf("partie %d : sauvegardes différentes ou absentes (%zu octets)\n", game, kept.size());
                    break;
                }
                Game resumed(pack, dir, nullptr);   // reprise, comme au lancement du jeu
                resumed.quick_speech = resumed.clock_stopped = true;
                resumed.save_file = b.game.save_file;
                resumed.start();
                const auto now = resumed.live().to_atari();
                std::string where;
                for (size_t k = 0; k < now.size(); ++k)
                    if (now[k] != static_cast<uint8_t>(kept[k])) where += " " + std::to_string(k) + ":" + std::to_string(static_cast<uint8_t>(kept[k])) + "/" + std::to_string(now[k]);
                if (!where.empty()) { ++bad; std::printf("partie %d, lieu %d : reprise différente%s\n", game, room, where.c_str()); }
                ++kinds["reprise"];
                break;
            }
            case 9: {                               // un titre, puis une ligne (vide ou non)
                const int row = 1 + pick(8), dx = pick(2) ? -20 : 20;
                what = "menu " + std::to_string(menu) + " ligne " + std::to_string(row);
                for (Player* p : both) { p->hover(x, 6); p->click(x + dx, 12 * row + 6, 20); p->click(150, 185, 20); }
                break;
            }
            case 10: {                              // panneau de droite
                const int y = 40 + pick(80);
                what = "panneau";
                for (Player* p : both) { p->click(290, y, 14); p->click(150, 185, 20); }
                break;
            }
            default:
                what = "bords " + std::to_string(kind);
                const int left = t.word(0xF3, 2 * menu), at = pick(2) ? left + pick(3) - 1 : left + t.word(0xF3, 2 * menu + 1) + pick(3) - 1;
                const int y = 10 + pick(5);
                for (Player* p : both) { p->hover(at, y); }
            }
            for (Player* p : both) p->leave_talk();
            ++done;
            ++kinds[what.substr(0, what.find(' '))];
            trail += " / " + what;
            for (Player* p : both) p->game.mouse(-1, -1);     // sans le curseur : son animation peut être décalée d'une image
            const std::string diff = differences(a, b);
            if (const char* f = std::getenv("MAUPITI_SUITES")) {
                Screen shot;
                b.game.render(shot);
                shot.save_bmp(std::string(f) + "_" + std::to_string(game) + "_" + std::to_string(step + 10) + ".bmp");
                std::printf("%d.%d %s\n", game, step, what.c_str());
            }
            if (!diff.empty()) {
                ++bad;
                std::printf("partie %d, lieu %d :%s :%s\n", game, room, trail.c_str(), diff.c_str());
                break;
            }
        }
        std::error_code ec;
        for (Player* p : both) std::filesystem::remove(p->game.save_file, ec);
    }
    // les anciennes sauvegardes se relisent
    if (part == 0) {
        GameState s = start_of(pack, {6, 0, 40, true});
        auto old = s.to_logic();
        old.resize(0x99B);
        if (GameState::from_logic(old).to_atari() != s.to_atari()) { ++bad; std::printf("ancienne sauvegarde mal relue\n"); }
        if (GameState::from_atari(s.to_atari()).to_logic() != s.to_logic()) { ++bad; std::printf("sauvegarde Atari mal relue\n"); }
    }
    std::printf("part %d/%d : %d gestes, %d différents ;", part, parts, done, bad);
    for (const auto& [what, k] : kinds) std::printf(" %s %d", what.c_str(), k);
    std::printf("\n");
    return bad;
}

// --- lieux et documents ---

int check_scenes(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    const LogicTables& t = pack.tables();
    int bad = 0, n = 0;
    std::map<std::string, int> kinds;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const int action = t.word(0xF3, 4) + 10, self = t.word(0xF3, 6) + 12;
    auto rooms = [&](int k) {                       // k-ième lieu où l'on peut aller
        for (int room = 1;; room = room % LogicTables::kRooms + 1)
            if (!t.zones(room, false).empty() && k-- == 0) return room;
    };
    struct Two {
        Player a, b;
        std::string name;
        int step = 0;
        Two(const Pack& p, const std::filesystem::path& d, const GameState& s, std::string what) : a(p, d, s, true), b(p, d, s, false), name(std::move(what)) {}
        void click(int x, int y, int button = 1) { a.click(x, y, 14, button); b.click(x, y, 14, button); }
        void hover(int x, int y) { a.hover(x, y); b.hover(x, y); }
        void rest() { for (Player* p : {&a, &b}) { p->leave_talk(); p->game.mouse(-1, -1); } }
    };
    auto same = [&](Two& p, const std::string& what) {
        ++kinds[what];
        ++p.step;
        for (Player* q : {&p.a, &p.b}) q->game.mouse(-1, -1);
        const std::string diff = differences(p.a, p.b);
        if (const char* f = std::getenv("MAUPITI_SUITES")) {
            Screen shot;
            p.b.game.render(shot);
            std::string file = p.name;
            std::replace(file.begin(), file.end(), ' ', '-');
            shot.save_bmp(std::string(f) + "_" + file + "_" + std::to_string(p.step + 10) + ".bmp");
        }
        if (diff.empty()) return true;
        ++bad;
        std::printf("%s, %s (%d) :%s\n", p.name.c_str(), what.c_str(), p.step, diff.c_str());
        return false;
    };
    // un document ouvert : pages d'un livre, puis fermeture
    auto browse = [&](Two& p, int object, unsigned seed) {
        std::mt19937 rng(seed);
        if (!same(p, "document")) return false;
        int pages = 0;
        for (int k = 0, first = 0; k <= t.word(0x13B, 0); first += t.word(0x13D, k++))
            if (t.word(0x13C, k) == object) pages = t.word(0x13D, k);
        auto title = [&](int k) { return t.word(0x14F, 2 * k) + 5; };
        for (int k = 0; pages && k < pages / 2 + 6; ++k) {
            if (rng() % 5 == 0) p.hover(150, 100);
            if (rng() % 5 == 0) p.click(150, 100, 2);                   // refait le dernier choix
            else p.click(title(k < pages / 2 + 1 ? 1 : 0), 6);
            if (!same(p, "page")) return false;
        }
        if (pages) p.click(title(2), 6);
        else p.click(150, 100);
        p.rest();
        return same(p, "refermé");
    };

    // chaque objet, lu en main ; quelques objets qui ne se lisent pas
    for (int object = 0; object < 202; ++object) {
        bool readable = false;
        for (const int list : {0x137, 0x13B, 0x13F})
            for (int k = 0; k <= t.word(list, 0); ++k) readable |= t.word(list + 1, k) == object;
        if ((!readable && object % 12) || n++ % parts != part) continue;
        const GameState s = start_of(pack, {rooms(object * 7), 0, 30 + object % 60, false});
        Two p(pack, dir, s, "lire " + std::to_string(object));
        p.a.hold(object); p.b.hold(object);
        p.click(self, 6);
        p.click(self + 10, 12 * 3 + 18);
        if (browse(p, object, static_cast<unsigned>(object))) {
            p.click(action, 6);
            p.click(210, 18);                       // observer
            p.click(150, 190);
            p.rest();
            same(p, "ensuite");
        }
    }
    // chaque objet posé par terre, montré en grand ; puis lu
    for (int object = 0; object < 202; ++object) {
        if (n++ % parts != part) continue;
        const int room = rooms(object * 5);
        GameState s = start_of(pack, {room, 0, 25 + object % 68, false});
        s.ground[static_cast<size_t>(room - 1)] = {static_cast<int16_t>(object), 76, -1, -1, -1};
        Two p(pack, dir, s, "objet " + std::to_string(object) + " lieu " + std::to_string(room));
        const int act = t.word(0x10C, 2) + 5;
        p.click(action, 6);
        p.click(100, 12 * 4 + 18);
        p.click(290, 190);
        p.rest();
        if (!same(p, "objet")) continue;
        p.click(act, 6);
        p.click(act + 20, 12 + 6);
        if (!browse(p, object, static_cast<unsigned>(object))) continue;
        p.click(t.word(0x10C, 0) + 5, 6);           // continuer
        p.rest();
        if (!same(p, "suivant")) continue;
        p.click(t.word(0x10C, 4) + 5, 6);           // arrêter
        p.rest();
        same(p, "arrêter");
    }
    // chaque lieu : tel quel, tout ouvert, puis au hasard
    for (int room = 1; room <= LogicTables::kRooms; ++room) {
        if (t.zones(room, false).empty()) continue;
        for (int k = 0; k < 12; ++k) {
            if (n++ % parts != part) continue;
            std::mt19937 rng(static_cast<unsigned>(100 * room + k));
            GameState s = start_of(pack, {room, 0, 20 + static_cast<int>(rng() % 73), k == 1});
            if (k > 1) {
                for (auto& o : s.open[static_cast<size_t>(room - 1)]) o = rng() % 2;
                for (auto& o : s.takeables) o = static_cast<int16_t>(rng() % 3);
                for (auto& o : s.zone_on) o = rng() % 4 != 0;
                if (rng() % 2) s.ground[static_cast<size_t>(room - 1)][rng() % 5] = 76;
            }
            Two p(pack, dir, s, "lieu " + std::to_string(room) + " essai " + std::to_string(k));
            p.rest();
            if (!same(p, "lieu")) continue;
            for (Player* q : {&p.a, &p.b}) q->let_pass(300);
            p.rest();
            if (!same(p, "plus tard") || p.a.over()) continue;
            p.click(self, 6);                       // se cacher, puis se montrer
            p.click(self + 10, 18);
            p.click(130, 100);
            p.rest();
            if (!same(p, "caché")) continue;
            p.click(action, 6);
            p.click(210, 18);
            p.rest();
            same(p, "montré");
        }
    }
    int done = 0;
    for (const auto& k : kinds) done += k.second;
    std::printf("part %d/%d : %d comparaisons, %d différentes ;", part, parts, done, bad);
    for (const auto& [what, k] : kinds) std::printf(" %s %d", what.c_str(), k);
    std::printf("\n");
    return bad;
}

}  // namespace maupiti
