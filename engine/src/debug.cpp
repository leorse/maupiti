#include "debug.hpp"

#include <algorithm>
#include <utility>

#include "ui.hpp"

namespace maupiti {

namespace {

constexpr uint32_t kBack = 0xFF10161Eu, kButton = 0xFF2A3A4Cu, kOn = 0xFF7A5A18u, kEdge = 0xFF5E748Au;
constexpr uint32_t kInk = 0xFFE8EEF4u, kDim = 0xFF8C9AA8u, kGold = 0xFFF0C050u, kRed = 0xFFFF7868u;
constexpr uint32_t kGreen = 0xFF78D890u, kBlue = 0xFF80B8FFu, kSelect = 0xFF24405Cu;
constexpr int kRow = 10;                            // hauteur d'une ligne

const char* const kVerbName[kVerbs] = {"appuyer", "fermer", "fouiller", "lire", "mettre", "ouvrir", "prendre",
                                       "regarder", "sentir", "sonder", "soulever", "tourner", "se cacher"};
const char* const kQuestionName[6] = {"", "emploi du temps", "remarqué", "que faites-vous là", "votre avis sur",
                                      "sujets"};
constexpr int kObjectsPage = 6, kRulesPage = 7;     // pages supplémentaires de l'onglet des répliques

std::string clock(int half_hour) { return GameTime{half_hour, 0}.str(); }

}  // namespace

DebugPanel::DebugPanel(const Pack& pack) : pack_(pack) {}

// --- textes -----------------------------------------------------------------------------------------------------

DebugPanel::Glyphs DebugPanel::text(int id) const {
    if (id < 0 || id >= static_cast<int>(pack_.texts().size())) return {};
    Glyphs g = pack_.texts()[id];
    std::replace(g.begin(), g.end(), uint8_t{0x65}, uint8_t{0x4C});     // retours à la ligne : espaces
    return g;
}

DebugPanel::Glyphs DebugPanel::join(const std::string& before, int id, const std::string& after) const {
    Glyphs g = glyphs_from_utf8(before);
    const Glyphs t = text(id), a = glyphs_from_utf8(after);
    g.insert(g.end(), t.begin(), t.end());
    g.insert(g.end(), a.begin(), a.end());
    return g;
}

DebugPanel::Glyphs DebugPanel::room_name(int room) const {
    switch (room) {                                 // lieux sans nom dans les textes du jeu
    case 16: return glyphs_from_utf8("dans le puits");
    case 17: return glyphs_from_utf8("dans les grottes");
    case 30: return glyphs_from_utf8("dans la salle des bénitiers");
    default: return text(LogicTables::room_text(room));
    }
}

DebugPanel::Glyphs DebugPanel::objects(const std::array<int16_t, 5>& list) const {
    Glyphs g;
    for (int16_t o : list) {
        if (o < 0) continue;
        const Glyphs t = join(g.empty() ? "" : ", ", pack_.tables().object_text(o));
        g.insert(g.end(), t.begin(), t.end());
    }
    return g.empty() ? glyphs_from_utf8("vide") : g;
}

void DebugPanel::write(Screen& scr, int x, int y, const Glyphs& g, uint32_t color, int width) const {
    const Font& f = pack_.font8();                  // tronqué à la largeur, sur une ligne
    Glyphs line;
    int w = 0;
    for (uint8_t c : g) {
        const int a = c > 0 && c <= f.glyphs.size() ? f.glyphs[c - 1].advance : 0;
        if (w + a > width) break;
        w += a;
        line.push_back(c);
    }
    scr.text(f, line, x, y, color, width + 1);
}

int DebugPanel::paragraph(Screen& scr, int y, const Glyphs& g, uint32_t color) const {
    return y + 9 * scr.text_box(pack_.font8(), g, 6, y, kWidth - 12, false, color);
}

int DebugPanel::button(Screen& scr, int x, int y, const std::string& label, bool on, std::function<void()> action) {
    const Glyphs g = glyphs_from_utf8(label);
    const int w = text_width(pack_.font8(), g) + 8;
    scr.fill(x, y, w, 12, kEdge);
    scr.fill(x + 1, y + 1, w - 2, 10, on ? kOn : kButton);
    scr.text(pack_.font8(), g, x + 4, y + 2, kInk, kWidth);
    buttons_.push_back({x, y, x + w - 1, y + 11, std::move(action)});
    return x + w + 3;
}

void DebugPanel::list(Screen& scr, int y1, int y2, const std::vector<Line>& lines) {
    const int rows = (y2 - y1) / kRow, n = static_cast<int>(lines.size());
    scroll_ = std::clamp(scroll_, 0, std::max(0, n - rows));
    for (int k = 0; k < rows && k + scroll_ < n; ++k) {
        const Line& l = lines[k + scroll_];
        const int y = y1 + k * kRow;
        if (l.selected) scr.fill(4, y - 1, kWidth - 14, kRow, kSelect);
        write(scr, 8, y, l.text, l.color, kWidth - 24);
        if (l.action) buttons_.push_back({4, y - 1, kWidth - 12, y + kRow - 2, l.action});
    }
    if (n > rows) {                                 // ascenseur (molette)
        const int h = y2 - y1;
        scr.fill(kWidth - 7, y1, 3, h, kButton);
        scr.fill(kWidth - 7, y1 + h * scroll_ / n, 3, std::max(6, h * rows / n), kEdge);
    }
}

// --- actions ----------------------------------------------------------------------------------------------------

GameState DebugPanel::travel(const GameState& now, int room, GameTime when) const {
    GameState s = now;
    if (when.five_minutes() < now.time().five_minutes()) {
        s = pack_.start_state();
        s.energy = now.energy; s.confidence = now.confidence; s.money = now.money;
        s.note_person = now.note_person; s.note_reply = now.note_reply;
        s.note_type = now.note_type; s.note_key = now.note_key;
        s.rule_stage = now.rule_stage; s.rule_pressure = now.rule_pressure; s.rule_reply = now.rule_reply;
        s.bag = now.bag; s.hand = now.hand; s.beaten = now.beaten;
        s.questions = now.questions; s.subjects = now.subjects; s.slots = now.slots;
        s.clues = now.clues; s.clue_seen = now.clue_seen;
    }
    if (s.room == now.room && s.time().five_minutes() == now.time().five_minutes()) s.last_visit[now.room - 1] = now.half_hour;
    s.advance_to(when, pack_.tables());
    s.room = static_cast<int16_t>(room);
    s.enter_room(pack_.tables());
    return s;
}

void DebugPanel::interview(const GameState& now, int person) {
    if (restart) restart(now, {{now.half_hour, person, now.room}}, person);
}

void DebugPanel::tick(Game& game) {
    if (!frozen_) return;
    GameState s = game.live();
    if (s.confidence == (*frozen_)[0] && s.energy == (*frozen_)[1]) return;
    s.confidence = static_cast<int16_t>((*frozen_)[0]);
    s.energy = static_cast<int16_t>((*frozen_)[1]);
    game.set_live(s);
}

void DebugPanel::click(int x, int y) {
    for (const Button& b : buttons_)
        if (x >= b.x1 && x <= b.x2 && y >= b.y1 && y <= b.y2) {
            const auto action = b.action;           // l'action peut redessiner, donc vider la liste
            action();
            buttons_.clear();                       // la partie a pu être remplacée : attendre le prochain dessin
            return;
        }
}

// --- affichage --------------------------------------------------------------------------------------------------

void DebugPanel::draw(Screen& scr, Game* game) {
    buttons_.clear();
    scr.clear(kBack);
    if (!game) {
        write(scr, 8, 8, glyphs_from_utf8("Commencez une partie pour utiliser le mode de test."), kInk, kWidth - 16);
        return;
    }
    const GameState s = game->live();
    const int persons = LogicTables::kPersons;
    Glyphs head = glyphs_from_utf8(s.time().str() + "  ");
    const Glyphs where = room_name(s.room);
    head.insert(head.end(), where.begin(), where.end());
    write(scr, 6, 4, head, kGold, 330);
    int x = 350;
    x = button(scr, x, 2, game->clock_stopped ? "temps arrêté" : "arrêter le temps", game->clock_stopped,
               [game] { game->clock_stopped = !game->clock_stopped; });

    struct Value { const char* name; int value, step; int16_t GameState::*field; int max; };
    const Value values[4] = {{"confiance", s.confidence, 5, &GameState::confidence, 999},
                             {"forme", s.energy, 10, &GameState::energy, 99},
                             {"argent", s.money, 10, &GameState::money, 9999},
                             {"indices %", s.clues, 5, &GameState::clues, 100}};
    x = 6;
    for (int k = 0; k < 4; ++k) {
        const Value v = values[k];
        auto change = [this, game, v, k](int d) {
            GameState n = game->live();
            n.*v.field = static_cast<int16_t>(std::clamp(n.*v.field + d, 0, v.max));
            if (frozen_ && k < 2) (*frozen_)[k] = n.*v.field;
            game->set_live(n);
        };
        const Glyphs g = glyphs_from_utf8(std::string(v.name) + " " + std::to_string(v.value));
        write(scr, x, 20, g, v.value <= 10 && k < 2 ? kRed : kInk, 100);
        x += text_width(pack_.font8(), g) + 4;
        x = button(scr, x, 18, "-", false, [change, v] { change(-v.step); });
        x = button(scr, x, 18, "+", false, [change, v] { change(v.step); }) + 5;
    }
    x = 6;
    x = button(scr, x, 34, "bloquer confiance et forme", frozen_.has_value(), [this, game] {
        const GameState n = game->live();
        if (frozen_) frozen_.reset();
        else frozen_ = std::array<int, 2>{n.confidence, n.energy};
    });
    x = button(scr, x, 34, "zones (F10)", show_zones, [this] { show_zones = !show_zones; });
    auto all = [](const auto& flags) { return std::all_of(flags.begin(), flags.end(), [](uint8_t f) { return f != 0; }); };
    x = button(scr, x, 34, "toutes les questions", all(s.questions) && all(s.subjects) && all(s.slots), [game] {
        GameState n = game->live();
        n.unlock_interrogations();
        game->set_live(n);
    });
    button(scr, x, 34, game->original_voice ? "voix originales" : "voix améliorées", game->original_voice, [this, game] {
        game->original_voice = !game->original_voice;
        if (set_voices) set_voices(game->original_voice);
    });
    x = 6;
    for (auto [t, name] : {std::pair{Go, "ALLER"}, {Place, "LIEU"}, {Talk, "INTERROGER"}, {Lines, "REPLIQUES"}})
        x = button(scr, x, 52, name, tab_ == t, [this, t = t] { select(t); });
    // personnages présents
    Glyphs here;
    for (int p = 0; p < persons; ++p)
        if (pack_.tables().person_room(s.half_hour, p) == s.room) {
            const Glyphs n = join(here.empty() ? "avec " : ", ", 78 + p);
            here.insert(here.end(), n.begin(), n.end());
        }
    write(scr, x + 8, 54, here, kGreen, kWidth - x - 14);
    scr.fill(0, 66, kWidth, 1, kEdge);

    switch (tab_) {
    case Go: draw_go(scr, *game, s); break;
    case Place: draw_place(scr, *game, s); break;
    case Talk: draw_talk(scr, *game, s); break;
    case Lines: draw_lines(scr); break;
    }
}

void DebugPanel::draw_go(Screen& scr, Game&, const GameState& s) {
    const GameTime when = target_.value_or(s.time());
    int x = 6;
    auto shift = [this, when](int steps) {
        const int t = std::clamp(when.five_minutes() + steps, GameTime::kFirst * 6, GameTime::kLast * 6 + 5);
        target_ = GameTime{t / 6, t % 6};
    };
    for (auto [name, d] : {std::pair{"-1 j", -288}, {"-1 h", -12}, {"-30", -6}, {"-5", -1}})
        x = button(scr, x, 71, name, false, [shift, d = d] { shift(d); });
    write(scr, x + 4, 73, glyphs_from_utf8(when.str()), target_ ? kGold : kInk, 80);
    x += 80;
    for (auto [name, d] : {std::pair{"+5", 1}, {"+30", 6}, {"+1 h", 12}, {"+1 j", 288}})
        x = button(scr, x, 71, name, false, [shift, d = d] { shift(d); });
    button(scr, x + 6, 71, "heure actuelle", !target_, [this] { target_.reset(); });

    std::vector<Line> lines;
    for (int r = 1; r <= LogicTables::kRooms; ++r) {
        if (pack_.tables().zones(r, false).empty()) continue;       // 18 et 23 : ce ne sont pas des lieux
        Line l{glyphs_from_utf8(std::to_string(r) + "  "), kInk, {}, r == s.room};
        const Glyphs n = room_name(r);
        l.text.insert(l.text.end(), n.begin(), n.end());
        bool first = true;
        for (int p = 0; p < LogicTables::kPersons; ++p)
            if (pack_.tables().person_room(when.half_hour, p) == r) {
                const Glyphs t = join(first ? " : " : ", ", 78 + p);
                l.text.insert(l.text.end(), t.begin(), t.end());
                first = false;
                l.color = kGreen;
            }
        for (const auto& d : pack_.tables().dangers(r))
            if (d.half_hour == when.half_hour) {
                const Glyphs t = glyphs_from_utf8(d.knocked ? "  (assommé !)" : "  (mortel !)");
                l.text.insert(l.text.end(), t.begin(), t.end());
                l.color = kRed;
            }
        l.action = [this, s, r, when] {
            target_.reset();
            if (restart) restart(travel(s, r, when), {}, -1);
        };
        lines.push_back(std::move(l));
    }
    list(scr, 90, 380, lines);
    write(scr, 6, 388, glyphs_from_utf8("Réglez l'heure puis cliquez sur un lieu pour y aller."), kDim, kWidth - 12);
}

bool DebugPanel::active(const GameState& s, int zone) const {
    return s.zone_active(pack_.tables(), s.room, zone);
}

// Ce qui change l'état du lieu : zones qui s'ouvrent, contenants, objets, et changements prévus
std::vector<DebugPanel::Line> DebugPanel::effects(const GameState& s) {
    const LogicTables& t = pack_.tables();
    std::vector<Line> out;
    auto add = [&](Glyphs g, uint32_t color, ZoneRef z) {
        Line l{std::move(g), color, {}, false};
        if (z.zone >= 0) {
            l.selected = picked_ == z;
            l.action = [this, z] { picked_ = picked_ == z ? ZoneRef{} : z; };
        }
        out.push_back(std::move(l));
    };
    auto title = [&](const char* name) { add(glyphs_from_utf8(name), kGold, {}); };
    auto label = [&](int zone, bool scenery, const std::string& s2) {
        return glyphs_from_utf8(std::string(scenery ? "  fond " : "  zone ") + std::to_string(zone) + " : " + s2);
    };
    auto cat = [](Glyphs a, const Glyphs& b) { a.insert(a.end(), b.begin(), b.end()); return a; };

    title("SORTIES");
    for (int k = 0; k < LogicTables::kExits; ++k) {
        const auto e = t.exit(s.room, k);
        if (e.kind == LogicTables::Exit::None) continue;
        const std::string cost = ", " + std::to_string(e.duration / 12) + " min" +
                                 (e.duration >= 96 ? ", forme -" + std::to_string(e.duration / 96) : std::string());
        const bool shut = k >= s.exits_open[s.room - 1];
        const bool tide = s.room == 10 && e.room == 16 && !low_tide(s.half_hour);
        const bool deadly = tide || e.kind == LogicTables::Exit::Death;
        add(join("  ", e.text, cost + (shut ? " (pas ouvert)" : "") + (deadly ? " (mortel !)" : "")),
            deadly ? kRed : shut ? kDim : kInk, {});
        if (e.kind != LogicTables::Exit::OnScreen) continue;
        for (int z = 0; z < static_cast<int>(t.zones(s.room, false).size()); ++z) {
            const auto to = t.screen_exit(s.room, z);
            if (to.room < 0) continue;
            const int key = t.door_key(s.room, s.reachable(t, s.room, z), s.half_hour);
            Glyphs g = label(z, false, "");
            g = cat(g, room_name(to.room));
            if (key >= 0) g = cat(g, join(", fermé à clef : ", t.object_text(key), s.carries(key) ? " (vous l'avez)" : ""));
            add(g, key >= 0 && !s.carries(key) ? kRed : kInk, {z, false});
        }
    }
    if (const auto op = t.openables(s.room); !op.empty()) {
        title("S'OUVRE");
        for (size_t k = 0; k < op.size(); ++k) {
            std::string how;
            for (Verb v : {Verb::Press, Verb::Lift, Verb::Turn})
                if (t.opened_by(v, s.room, op[k])) how = std::string(" (avec ") + kVerbName[static_cast<int>(v)] + ")";
            const bool open = k < 11 && s.open[s.room - 1][k];
            std::string label_text = open ? "ouvert" : "fermé" + how;
            if (!active(s, op[k])) label_text += ", hors de portée";
            add(label(op[k], false, label_text), open ? kGreen : kInk, {op[k], false});
        }
    }
    bool first = true;
    for (bool scenery : {false, true})
        for (const auto& c : t.containers(s.room, scenery)) {
            if (std::exchange(first, false)) title("SE FOUILLE");
            const auto* list = scenery ? (c.index >= 0 && c.index < 12 ? &s.hideouts[c.index] : nullptr)
                                       : (c.index >= 0 && c.index < 66 ? &s.containers[c.index] : nullptr);
            if (list) add(cat(label(c.zone, scenery, ""), objects(*list)), kInk, {c.zone, scenery});
        }
    first = true;
    for (const auto& o : t.takeables(s.room)) {
        if (o.object >= 0xFA && o.object < 0xFF) continue;           // bénitiers : contenu variable
        if (std::exchange(first, false)) title("SE PREND");
        const int st = o.id < static_cast<int>(s.takeables.size()) ? s.takeables[o.id] : 1;
        const std::string state = o.fixed ? "ne se prend pas" : st == 0 ? "présent" : st == 1 ? "absent" : "pris";
        add(cat(label(o.zone, false, ""), join("", t.object_text(o.object), " (" + state + ")")),
            !o.fixed && st == 0 ? kInk : kDim, {o.zone, false});
    }
    const auto& ground = s.ground[s.room - 1];
    if (std::any_of(ground.begin(), ground.end(), [](int16_t o) { return o >= 0; }))
        add(cat(glyphs_from_utf8("  posé à terre : "), objects(ground)), kInk, {});
    first = true;
    for (const auto& v : t.visit_changes(s.room)) {
        if (std::exchange(first, false)) title("CHANGE AVEC L'HEURE");
        const auto takes = t.takeables(s.room);
        const auto it = std::find_if(takes.begin(), takes.end(), [&](const auto& o) { return o.id == v.takeable; });
        const int object = it == takes.end() ? t.byte(0xC3, v.takeable) : it->object;
        add(join("  " + clock(v.half_hour) + " : ", t.object_text(object),
                 v.disappears ? " disparaît" : " apparaît"), v.half_hour <= s.half_hour ? kDim : kInk, {});
    }
    for (const auto& c : t.containers(s.room, false))
        for (int h = GameTime::kFirst; h <= GameTime::kLast; ++h)
            for (const auto& m : t.item_moves(h)) {
                if (m.hideout || m.place != c.index) continue;
                if (std::exchange(first, false)) title("CHANGE AVEC L'HEURE");
                add(join("  " + clock(h) + " : zone " + std::to_string(c.zone) + ", ", t.object_text(m.object),
                         m.arrives ? " arrive" : " est emporté"), h <= s.half_hour ? kDim : kInk, {c.zone, false});
            }
    first = true;
    for (const auto& d : t.dangers(s.room)) {
        if (std::exchange(first, false)) title("DANGER");
        add(join("  " + clock(d.half_hour) + " : ", d.text), kRed, {});
    }
    return out;
}

DebugPanel::ZoneRef DebugPanel::zone_at(const GameState& s, int x, int y) const {
    for (bool scenery : {false, true})              // le mobilier d'abord, comme le jeu
        if (const int z = s.zone_at(pack_.tables(), x, y, scenery); z >= 0) return {z, scenery};
    return {};
}

void DebugPanel::zone_details(Screen& scr, int y, const GameState& s, ZoneRef z) const {
    if (z.zone < 0) {
        paragraph(scr, y, glyphs_from_utf8("Survolez une zone dans la fenêtre du jeu, ou cliquez sur une ligne : "
                                           "réponse de chaque action à cet endroit."), kDim);
        return;
    }
    write(scr, 6, y, glyphs_from_utf8(std::string(z.scenery ? "fond " : "zone ") + std::to_string(z.zone) +
                                      (!z.scenery && !active(s, z.zone) ? " (inactive en ce moment)" : "")), kGold, 300);
    y += kRow;
    for (int v = 0; v < kVerbs && y < kHeight - 8; ++v) {
        for (const auto& r : pack_.tables().replies(static_cast<Verb>(v), s.room, z.scenery)) {
            if (r.zone != z.zone || y >= kHeight - 8) continue;
            write(scr, 8, y, join(std::string(kVerbName[v]) + " : ", r.text), kInk, kWidth - 16);
            y += 9;
            break;
        }
    }
}

void DebugPanel::draw_place(Screen& scr, Game& game, const GameState& s) {
    const LogicTables& t = pack_.tables();
    int x = 6, y = 71;
    x = button(scr, x, y, "ce qui bouge", verb_ < 0, [this] { verb_ = -1; scroll_ = 0; });
    for (int v = 0; v < kVerbs; ++v) {
        const size_t n = t.replies(static_cast<Verb>(v), s.room, false).size() +
                         t.replies(static_cast<Verb>(v), s.room, true).size();
        const std::string name = std::string(kVerbName[v]) + " " + std::to_string(n);
        if (x + text_width(pack_.font8(), glyphs_from_utf8(name)) + 10 > kWidth) { x = 6; y += 14; }
        x = button(scr, x, y, name, verb_ == v, [this, v] { verb_ = v; scroll_ = 0; });
    }
    std::vector<Line> lines;
    if (verb_ < 0) lines = effects(s);
    else {
        const Verb v = static_cast<Verb>(verb_);
        for (bool scenery : {false, true})
            for (const auto& r : t.replies(v, s.room, scenery)) {
                const ZoneRef z{r.zone, scenery};
                const bool off = !scenery && !active(s, r.zone);
                std::string note = off ? " (inactive)" : "";
                if (!scenery && t.opened_by(v, s.room, r.zone)) note += " (ouvre)";
                if (v == Verb::Read && t.readable(s.room, r.zone)) note += " (document)";
                lines.push_back({join(std::string(scenery ? "fond " : "zone ") + std::to_string(r.zone) + note + " : ", r.text),
                                 off ? kDim : note.empty() ? kInk : kGreen,
                                 [this, z] { picked_ = picked_ == z ? ZoneRef{} : z; }, picked_ == z});
            }
        for (bool scenery : {false, true})
            if (const int d = t.default_text(v, scenery); d >= 0)
                lines.push_back({join(scenery ? "autres zones du fond : " : "autres zones : ", d), kDim, {}});
    }
    list(scr, y + 17, 270, lines);
    scr.fill(0, 273, kWidth, 1, kEdge);
    const auto m = game.mouse_position();
    zone_details(scr, 277, s, picked_.zone >= 0 || m[0] < 0 ? picked_ : zone_at(s, m[0], m[1]));
}

void DebugPanel::draw_talk(Screen& scr, Game& game, const GameState& s) {
    const LogicTables& t = pack_.tables();
    write(scr, 6, 72, glyphs_from_utf8("Cliquez sur quelqu'un pour l'interroger ici, maintenant :"), kDim, kWidth - 12);
    int y = 84;
    for (int p = 0; p < LogicTables::kPersons; ++p) {
        const int at = t.person_room(s.half_hour, p);
        Glyphs g = join("", 78 + p, " : ");
        const Glyphs n = at >= 1 && at <= LogicTables::kRooms ? room_name(at) : glyphs_from_utf8("absent");
        g.insert(g.end(), n.begin(), n.end());
        const bool now = game.talk().active && game.talk().person == p;
        if (now) scr.fill(4, y - 1, kWidth - 14, kRow, kSelect);
        write(scr, 8, y, g, at == s.room ? kGreen : kInk, 380);
        if (s.beaten[p]) write(scr, 400, y, glyphs_from_utf8("tabassé"), kRed, 70);
        buttons_.push_back({4, y - 1, kWidth - 12, y + kRow - 2, [this, s, p] { interview(s, p); }});
        y += kRow;
    }
    y += 4;
    scr.fill(0, y, kWidth, 1, kEdge);
    y += 5;
    const Game::Talk& k = game.talk();
    if (!k.active) {
        paragraph(scr, y, glyphs_from_utf8("Pas d'interrogatoire en cours. Quelqu'un d'absent est convoqué dans ce lieu. "
                                           "Une conversation finit au bout de cinq minutes de jeu, sauf si le temps est arrêté."), kDim);
        return;
    }
    write(scr, 6, y, join("Interrogatoire de ", 78 + k.person), kGold, 300);
    y += kRow;
    write(scr, 8, y, glyphs_from_utf8("confiance " + std::to_string(s.confidence) + "   hostilité " + std::to_string(k.mood) +
                                      (k.refuses ? " : refuse de répondre" : " : répond") +
                                      "   contrainte " + std::to_string(k.pressure)), k.refuses ? kRed : kGreen, kWidth - 16);
    y += kRow;
    write(scr, 8, y, glyphs_from_utf8("(au-delà de 3, refus : l'amadouer par un objet, de l'argent ou des coups)"), kDim, kWidth - 16);
    y += kRow;
    const bool asked = k.question >= 1 && k.question <= 5;
    if (asked) {
        const auto q = static_cast<LogicTables::Question>(k.question);
        const int label = t.item_text(q, k.item);
        write(scr, 8, y, join(std::string("question : ") + kQuestionName[k.question] + ", ", label,
                              label < 0 ? clock(GameTime::kFirst + k.item) : ""), kInk, kWidth - 16);
        y += kRow;
    }
    if (k.text >= 0) y = paragraph(scr, y, join("réponse : ", k.text), kInk);
    y += 4;
    std::vector<Line> lines;
    for (const auto& r : t.rules()) {               // comment obtenir autre chose sur cette question
        if (!asked || r.question != k.question || r.person != k.person || r.item != k.item) continue;
        if (lines.empty()) lines.push_back({glyphs_from_utf8("POUR LUI FAIRE DIRE AUTRE CHOSE"), kGold, {}});
        const std::string step = "étape " + std::to_string(r.stage + 1);
        // une réplique inexistante marque les réponses que seule la contrainte fait changer
        const Glyphs said = r.against_type ? text(r.against_text) : Glyphs{};
        if (!said.empty())
            lines.push_back({join(step + ", opposer " , 78 + r.against_person, " : "), kInk, {}});
        else
            lines.push_back({glyphs_from_utf8(step + ", contrainte seulement"), kInk, {}});
        auto& g = lines.back().text;
        g.insert(g.end(), said.begin(), said.end());
        lines.push_back({join("   contrainte " + std::to_string(r.pressure) + ", dira : ", r.text), kGreen, {}});
    }
    if (lines.empty() && asked) lines.push_back({glyphs_from_utf8("Rien d'autre à obtenir sur cette question."), kDim, {}});
    list(scr, y, kHeight - 6, lines);
}

void DebugPanel::draw_lines(Screen& scr) {
    const LogicTables& t = pack_.tables();
    int x = 6;
    for (int p = 0; p < LogicTables::kPersons; ++p) {
        static const char* const kNames[9] = {"Maguy", "Sue", "Anita", "Bruce", "Roy", "Chris", "Bob", "Anton", "Juste"};
        x = button(scr, x, 71, kNames[p], person_ == p, [this, p] { person_ = p; line_ = -1; });
    }
    x = 6;
    int y = 86;
    for (int q = 1; q <= kRulesPage; ++q) {
        if (q == kObjectsPage) { x = 6; y += 14; }
        x = button(scr, x, y, q <= 5 ? kQuestionName[q] : q == kObjectsPage ? "objets" : "arguments", question_ == q,
                   [this, q] { question_ = q; line_ = -1; scroll_ = 0; });
    }
    std::vector<Line> lines;
    std::vector<int> said;                          // réplique de chaque ligne
    auto add = [&](Glyphs label, int reply) {
        const int n = static_cast<int>(lines.size());
        const Glyphs r = reply >= 0 ? text(reply) : glyphs_from_utf8("(ne sait pas)");
        label.insert(label.end(), r.begin(), r.end());
        lines.push_back({std::move(label), reply >= 0 ? kInk : kDim, {}, line_ == n});
        if (reply >= 0) lines.back().action = [this, n, reply] { line_ = n; if (say) say(reply, person_); };
        said.push_back(reply);
    };
    add(glyphs_from_utf8("accueil : "), LogicTables::greeting(person_));
    if (question_ <= 5) {
        const auto q = static_cast<LogicTables::Question>(question_);
        for (int i = 0; i < t.items(q); ++i) {
            const int label = t.item_text(q, i);
            const int reply = t.answer(q, i, person_);
            if (label < 0 && reply < 0) continue;   // « que faites-vous là » : seulement les heures prévues
            add(join("", label, (label < 0 ? clock(GameTime::kFirst + i) : "") + " : "), reply);
        }
    } else if (question_ == kObjectsPage) {
        for (int o = 0; t.word(0x87, o * LogicTables::kPersons) >= 0; ++o)
            if (const int r = t.shown_object(o, person_); r >= 0) add(join("", t.object_text(o), " : "), r);
    } else {
        for (const auto& r : t.rules()) {
            if (r.person != person_) continue;
            const int label = t.item_text(r.question, r.item);
            add(join(std::string(kQuestionName[r.question]) + ", ", label, (label < 0 ? clock(GameTime::kFirst + r.item) : "") +
                     " (" + std::to_string(r.stage + 1) + ") : "), r.text);
        }
    }
    list(scr, 118, 340, lines);
    scr.fill(0, 343, kWidth, 1, kEdge);
    if (line_ >= 0 && line_ < static_cast<int>(said.size()) && said[line_] >= 0)
        paragraph(scr, 348, text(said[line_]), kGold);
    else
        write(scr, 6, 348, glyphs_from_utf8("Cliquez sur une réplique pour l'entendre et la lire en entier."), kDim, kWidth - 12);
}

void DebugPanel::overlay(Screen& scr, Game& game) const {
    if ((!show_zones && picked_.zone < 0) || game.talk().active) return;
    const GameState s = game.live();
    const LogicTables& t = pack_.tables();
    const auto op = t.openables(s.room);
    const auto takes = t.takeables(s.room);
    for (bool scenery : {true, false}) {
        const auto zones = t.zones(s.room, scenery);
        const auto cont = t.containers(s.room, scenery);
        for (int z = 0; z < static_cast<int>(zones.size()); ++z) {
            const bool picked = picked_ == ZoneRef{z, scenery};
            if (!picked) {
                if (!show_zones || (!scenery && !active(s, z))) continue;
                if (tab_ == Place && verb_ >= 0) {  // seulement les zones qui ont une réponse à l'action choisie
                    const auto r = t.replies(static_cast<Verb>(verb_), s.room, scenery);
                    if (std::none_of(r.begin(), r.end(), [z](const auto& a) { return a.zone == z; })) continue;
                }
            }
            uint32_t color = scenery ? 0xFF7088A0u : kInk;                               // regarder, sentir…
            if (std::any_of(cont.begin(), cont.end(), [z](const auto& c) { return c.zone == z; })) color = kBlue;   // fouiller
            if (!scenery) {
                if (std::find(op.begin(), op.end(), z) != op.end()) color = kGreen;      // ouvrir
                for (const auto& o : takes)                                              // prendre
                    if (o.zone == z && !o.fixed && o.id < static_cast<int>(s.takeables.size()) && s.takeables[o.id] == 0)
                        color = kGold;
            }
            if (picked) color = 0xFFFF60FFu;
            for (const Rect& r : zones[z]) {
                scr.line(r.x1, r.y1, r.x2, r.y1, color);
                scr.line(r.x1, r.y2, r.x2, r.y2, color);
                scr.line(r.x1, r.y1, r.x1, r.y2, color);
                scr.line(r.x2, r.y1, r.x2, r.y2, color);
            }
        }
    }
}

}  // namespace maupiti
