#include "state.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include "logic_tables.hpp"

namespace maupiti {

namespace {

// Champs dans l'ordre commun aux deux versions, après les cinq premiers mots (rangés à l'envers sur Atari).
// word : mot ; flag : octet pour la logique PC, mot (0 ou FFFF) sur Atari ; byte : octet partout.
template <class State, class V>
void each_field(State& s, V& v) {
    v.words(s.note_person); v.words(s.note_reply); v.words(s.note_type); v.words(s.note_key);
    v.bytes(s.rule_stage);
    v.words(s.rule_pressure);
    v.words(s.rule_reply);
    for (auto& c : s.containers) v.words(c);
    for (auto& c : s.hideouts) v.words(c);
    for (auto& c : s.ground) v.words(c);
    v.words(s.bag);
    v.word(s.hand);
    v.flags(s.beaten); v.flags(s.zone_on); v.flags(s.questions); v.flags(s.subjects); v.flags(s.slots);
    v.word(s.threat); v.word(s.money); v.word(s.clues); v.word(s.clues_shown);
    v.flags(s.clue_seen);
    v.words(s.takeables);
    v.flags(s.visits_done); v.flags(s.moves_done);
    for (auto& r : s.open) v.flags(r);
    v.words(s.exits_open); v.words(s.last_visit); v.words(s.jars); v.words(s.jars_at); v.words(s.lids);
}

struct Reader {
    std::span<const uint8_t> d;
    bool atari;
    size_t at = 0;
    uint8_t u8() {
        if (at >= d.size()) throw std::runtime_error("état de la partie incomplet");
        return d[at++];
    }
    void word(int16_t& x) {
        const int a = u8(), b = u8();
        x = static_cast<int16_t>(atari ? a << 8 | b : b << 8 | a);
    }
    void flag(uint8_t& x) {
        if (!atari) { x = u8(); return; }
        const int a = u8(), b = u8();               // 0001 ou FFFF : l'octet bas, comme la version PC
        x = static_cast<uint8_t>(a | b);
    }
    template <class A> void words(A& a) { for (auto& x : a) word(x); }
    template <class A> void flags(A& a) { for (auto& x : a) flag(x); }
    template <class A> void bytes(A& a) { for (auto& x : a) x = u8(); }
};

struct Writer {
    bool atari;
    std::vector<uint8_t> d;
    void word(int16_t x) {
        const auto high = static_cast<uint8_t>(x >> 8 & 0xFF), low = static_cast<uint8_t>(x & 0xFF);
        d.insert(d.end(), {atari ? high : low, atari ? low : high});
    }
    void flag(uint8_t x) { if (atari) word(static_cast<int16_t>(x == 0xFF ? -1 : x)); else d.push_back(x); }
    template <class A> void words(const A& a) { for (auto x : a) word(x); }
    template <class A> void flags(const A& a) { for (auto x : a) flag(x); }
    template <class A> void bytes(const A& a) { d.insert(d.end(), a.begin(), a.end()); }
};

}  // namespace

std::string GameTime::str() const {
    char b[32];
    std::snprintf(b, sizeof b, "%s %02d:%02d", day() == 0 ? "31.01" : "01.02", hour(), minute());
    return b;
}

GameState GameState::from_atari(std::span<const uint8_t> arc23) {
    GameState s;
    Reader r{arc23, true};
    r.word(s.confidence); r.word(s.energy); r.word(s.step); r.word(s.half_hour); r.word(s.room);
    each_field(s, r);
    if (s.room < 1 || s.room > 30 || s.half_hour < 0 || s.half_hour > 95)
        throw std::runtime_error("état de la partie illisible");
    return s;
}

GameState GameState::from_logic(std::span<const uint8_t> d) {
    GameState s;
    Reader r{d, false};
    r.word(s.room); r.word(s.half_hour); r.word(s.step); r.word(s.energy); r.word(s.confidence);
    each_field(s, r);
    return s;
}

std::vector<uint8_t> GameState::to_logic() const {
    Writer w{false, {}};
    w.word(room); w.word(half_hour); w.word(step); w.word(energy); w.word(confidence);
    each_field(*this, w);
    w.d.resize(kLogicSize, 0);
    w.d[kLogicSize - 2] = w.d[kLogicSize - 1] = 1;
    return w.d;
}

std::vector<uint8_t> GameState::to_atari() const {
    Writer w{true, {}};
    w.word(confidence); w.word(energy); w.word(step); w.word(half_hour); w.word(room);
    each_field(*this, w);
    w.d.resize(kAtariSize, 0);
    return w.d;
}

template <class Changes>
void GameState::apply(const LogicTables& tables, const Changes& zones) {
    for (const auto& z : zones) {
        if (const int k = tables.toggle(z.room, z.on); k >= 0) zone_on[k] = 1;
        if (const int k = tables.toggle(z.room, z.off); k >= 0) zone_on[k] = 0;
    }
}
template void GameState::apply(const LogicTables&, const std::vector<LogicTables::ZoneChange>&);

int GameState::move_items(const LogicTables& tables) {
    int missing = 0;
    for (const auto& m : tables.item_moves(half_hour)) {
        if (m.id >= static_cast<int>(moves_done.size()) || moves_done[m.id]) continue;
        moves_done[m.id] = 1;
        auto apply = [&](auto& places) {
            if (m.place < 0 || m.place >= static_cast<int>(places.size())) return;
            auto& p = places[m.place];
            const auto it = std::find(p.begin(), p.end(), static_cast<int16_t>(m.arrives ? -1 : m.object));
            if (m.arrives) (it != p.end() ? *it : p[1]) = static_cast<int16_t>(m.object);
            else if (it != p.end()) *it = -1;
            else ++missing;
        };
        if (m.hideout) apply(hideouts);
        else apply(containers);
    }
    return missing;
}

void GameState::advance_to(GameTime t, const LogicTables& tables) {
    while (half_hour < t.half_hour) {
        ++half_hour;
        if (half_hour % 2 == 0) clues_shown = clues;
        move_items(tables);
        apply(tables, tables.zone_changes(half_hour));
    }
    step = static_cast<int16_t>(std::clamp(t.step, 0, 5));
}

void GameState::change(int on, int off, int show, int hide) {
    if (on >= 0) zone_on[on] = 1;
    if (off >= 0) zone_on[off] = 0;
    if (show >= 0) takeables[show] = 0;
    if (hide >= 0) takeables[hide] = 1;
}

bool GameState::free_hand() {
    if (hand == -1) return true;
    const auto it = std::find(bag.begin(), bag.end(), int16_t{-1});
    if (it == bag.end()) return false;
    *it = hand;
    hand = -1;
    return true;
}

void GameState::take_from_bag(int slot) {
    const int16_t held = hand;
    hand = bag[slot];
    if (held != -1) { bag[slot] = held; return; }
    std::rotate(bag.begin() + slot, bag.begin() + slot + 1, bag.end());
    bag.back() = -1;
}

void GameState::learn(const LogicTables& tables, int list, int key, int detail) {
    for (const auto& l : tables.lessons(list, key, detail)) (l.question ? questions[l.id] : subjects[l.id]) = 1;
}

namespace {
void count_clues(GameState& s, const std::vector<LogicTables::Clue>& found) {
    for (const auto& c : found) {
        if (s.clue_seen[c.id]) continue;
        s.clue_seen[c.id] = 1;
        s.clues = static_cast<int16_t>(s.clues + c.percent);
    }
}
}  // namespace

void GameState::find_clues(const LogicTables& tables, int object) { count_clues(*this, tables.object_clues(object)); }
void GameState::hear(const LogicTables& tables, int reply) { count_clues(*this, tables.reply_clues(reply)); }
void GameState::read_text(const LogicTables& tables, int text, int kind) { count_clues(*this, tables.text_clues(text, kind)); }

int GameState::enter_room(const LogicTables& tables) {
    int caught = 0;
    for (const auto& v : tables.visit_changes(room)) {
        if (v.half_hour > half_hour || v.id >= static_cast<int>(visits_done.size()) || visits_done[v.id]) continue;
        visits_done[v.id] = 1;
        int16_t& it = takeables[v.takeable];
        caught += it == 2;
        if (v.disappears && it == 0) it = 1;
        else if (!v.disappears && it == 1) it = 0;
    }
    return caught;
}

int GameState::close_all(const LogicTables& tables) {
    // fermer une zone peut en rendre d'autres accessibles : on recommence tant qu'il en reste
    std::vector<int> zones = tables.openables(room);
    int left_open = 0;
    for (size_t pass = 0, closed = 0; pass <= zones.size() && closed < zones.size(); ++pass)
        for (size_t k = 0; k < zones.size() && k < open[0].size(); ++k) {
            if (zones[k] < 0) continue;
            const int z = reachable(tables, room, zones[k]);
            uint8_t& is_open = open[room - 1][k];
            if (is_open) {
                is_open = 0;
                ++left_open;
                apply(tables, tables.effects(LogicTables::OnClose, room, z));
            }
            if (z == zones[k]) { zones[k] = -1; ++closed; }
        }
    return left_open;
}

void GameState::set_tide() {
    if (room == 11) exits_open[10] = (half_hour + 8) % 24 < 10 ? 5 : 6;
}

void GameState::reset_jar(int jar) {
    int16_t& object = jars_at[jar - 1];
    if (object < 0) return;
    if (jar == 1) change(0x89, 0x82, -1, 0x33);
    if (jar == 2) change(0x8B, 0x84, -1, 0x35);
    static constexpr int kBack[6][3] = {{0x7C, 0x86, 0x2E}, {0x7D, 0x86, 0x2D}, {0x7E, 0x87, 0x30},
                                        {0x7F, 0x87, 0x2F}, {0x80, 0x88, 0x32}, {0x81, 0x88, 0x31}};
    if (object >= 0xA6 && object <= 0xAB) {
        const auto& b = kBack[object - 0xA6];
        change(b[0], b[1], b[2], -1);
    }
    object = -1;
}

bool GameState::carries(int object) const {
    return hand == object || std::find(bag.begin(), bag.end(), static_cast<int16_t>(object)) != bag.end();
}

bool GameState::zone_active(const LogicTables& tables, int in_room, int zone) const {
    const int t = tables.toggle(in_room, zone);
    return t < 0 || (t < static_cast<int>(zone_on.size()) && zone_on[t]);
}

int GameState::reachable(const LogicTables& tables, int in_room, int zone) const {
    return zone_active(tables, in_room, zone) ? zone : tables.replacement(in_room, zone);
}

int GameState::zone_at(const LogicTables& tables, int x, int y, bool scenery) const {
    x = std::max(x, 4);                             // le bord du décor compte pour sa première case
    y = std::max(y, 12);
    const auto zones = tables.zones(room, scenery);
    for (int z = 0; z < static_cast<int>(zones.size()); ++z) {
        if (!scenery && !zone_active(tables, room, z)) continue;
        for (const Rect& r : zones[z])
            if (x >= r.x1 && x <= r.x2 && y >= r.y1 && y <= r.y2) return z;
    }
    return -1;
}

void GameState::unlock_interrogations() {
    questions.fill(1);
    subjects.fill(1);
    slots.fill(1);
}

}  // namespace maupiti
