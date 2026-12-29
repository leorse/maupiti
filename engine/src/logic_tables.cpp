#include "logic_tables.hpp"

#include <algorithm>
#include <stdexcept>

namespace maupiti {

namespace {

constexpr int kFirstHour = 20;                      // première ligne des tables horaires (31.01 à 10:00)
constexpr int kNarration = 314;                     // textes de narration : valeur v (à partir de 1) = texte 314 + v
constexpr int kObjects = 234;                       // noms des objets

// Réponses des verbes : premier bloc de la série [nombre par lieu][zones][texte par défaut][textes], pour les
// zones des meubles puis pour celles du fond (0 : le verbe les ignore)
constexpr int kReplyBlocks[kVerbs][2] = {
    {0x4A, 0x8C}, {0x4E, 0}, {0x52, 0x98}, {0, 0x9C}, {0x59, 0}, {0x5E, 0}, {0x83, 0},
    {0x62, 0xA4}, {0x66, 0}, {0x6A, 0xA8}, {0x6E, 0xAC}, {0x72, 0xB0}, {0, 0x90}};

constexpr int kRuleHeader[6] = {0, 0xCA, 0xCE, 0xD6, 0xDC, 0xE4};
constexpr int kRulePressure[6] = {0, 0x1EA, 0x1EB, 0x1EE, 0x1F0, 0x1F3};

}  // namespace

LogicTables::LogicTables(std::span<const uint8_t> arc09) : data_(arc09.begin(), arc09.end()) {
    // N mots : taille de la table elle-même, puis taille de chaque bloc
    auto be = [&](size_t o) -> size_t { return data_[o] << 8 | data_[o + 1]; };
    if (data_.size() < 2 || be(0) != 516 * 2 || data_.size() < be(0))
        throw std::runtime_error("tables de la logique Atari illisibles (archive 9)");
    size_t at = 0;
    // (la taille notée pour le dernier bloc utile dépasse la fin du fichier de 8 octets, sur PC aussi)
    for (size_t i = 0; i < 516; ++i) starts_.push_back(std::min(at += be(2 * i), data_.size()));
    starts_.push_back(data_.size());
    if (at > data_.size() + 8) throw std::runtime_error("tables de la logique Atari tronquées (archive 9)");
    read_rules();
}

std::span<const uint8_t> LogicTables::block(int n) const {
    if (n < 0 || n + 1 >= static_cast<int>(starts_.size())) return {};
    return std::span(data_).subspan(starts_[n], starts_[n + 1] - starts_[n]);
}

int LogicTables::byte(int n, int i) const {
    const auto b = block(n);
    return i >= 0 && i < static_cast<int>(b.size()) ? b[i] : -1;
}

int LogicTables::word(int n, int i) const {
    const auto b = block(n);
    return i >= 0 && 2 * i + 1 < static_cast<int>(b.size()) ? b[2 * i] << 8 | b[2 * i + 1] : -1;
}

int LogicTables::beyond(int n, int i) const {
    const size_t at = n < static_cast<int>(starts_.size()) ? starts_[n] + static_cast<size_t>(std::max(i, 0)) : data_.size();
    return at < data_.size() ? data_[at] : 0;
}

std::array<int, 2> LogicTables::section(int counts, int k) const {
    if (k < 0 || byte(counts, k) < 0) return {0, 0};
    int at = 0;
    for (int i = 0; i < k; ++i) at += byte(counts, i);
    return {at, byte(counts, k)};
}

// --- temps ---

int LogicTables::person_room(int half_hour, int person) const {
    if (half_hour < kFirstHour || person < 0 || person >= kPersons) return -1;
    return byte(0, (half_hour - kFirstHour) * kPersons + person);
}

std::vector<LogicTables::ItemMove> LogicTables::item_moves(int half_hour) const {
    const auto [at, n] = section(0x120, half_hour - kFirstHour);
    std::vector<ItemMove> out;
    for (int i = at; i < at + n; ++i)
        out.push_back({i, byte(0x122, i) != 0, byte(0x121, i) == 0, byte(0x123, i) - 1, byte(0x124, i)});
    return out;
}

std::vector<LogicTables::ZoneChange> LogicTables::zone_changes(int half_hour) const {
    const auto [at, n] = section(0x1DC, half_hour - kFirstHour);
    std::vector<ZoneChange> out;
    for (int i = at; i < at + n; ++i) out.push_back({byte(0x1DD, i), byte(0x1DE, i), byte(0x1DF, i)});
    return out;
}

std::vector<LogicTables::VisitChange> LogicTables::visit_changes(int room) const {
    const auto [at, n] = section(0x125, room - 1);
    std::vector<VisitChange> out;
    for (int i = at; i < at + n; ++i) out.push_back({i, byte(0x126, i), byte(0x127, i) == 1, byte(0x128, i)});
    return out;
}

std::vector<LogicTables::Danger> LogicTables::dangers(int room) const {
    const auto [at, n] = section(0xBD, room - 1);
    std::vector<Danger> out;
    for (int i = at; i < at + n; ++i)
        out.push_back({byte(0xBE, 3 * i), kEndings + byte(0xBE, 3 * i + 1), byte(0xBE, 3 * i + 2) == 1});
    return out;
}

std::vector<LogicTables::Noise> LogicTables::noises(int half_hour) const {
    const auto [at, n] = section(0xED, half_hour - kFirstHour);
    std::vector<Noise> out;
    for (int i = at; i < at + n; ++i) {
        const auto [first, count] = section(0xEF, i);
        Noise noise{word(0xEE, i), {}};
        for (int k = first; k < first + count; ++k) noise.rooms.push_back(byte(0xF0, k));
        out.push_back(std::move(noise));
    }
    return out;
}

// --- lieux ---

LogicTables::Exit LogicTables::exit(int room, int line) const {
    const int i = (room - 1) * kExits + line;
    Exit e;
    if (room < 1 || room > kRooms || line < 0 || line >= kExits) return e;
    const int to = byte(7, i);
    e.text = word(6, i) - 1;
    e.duration = word(8, i);
    if (to == 0) return e;
    e.kind = to < 100 ? Exit::Room : to < 255 ? Exit::Death : Exit::OnScreen;
    e.room = to < 100 ? to : to < 255 ? to - 100 : -1;
    return e;
}

LogicTables::ScreenExit LogicTables::screen_exit(int room, int zone) const {
    const auto [at, n] = section(0x113, room - 1);
    for (int i = at; i < at + n; ++i)
        if (zone >= 0 && byte(0x114, i) == zone) return {word(0x116, i), -1};
    return {-1, word(0x115, 0)};
}

int LogicTables::key_in(int table, int room, int zone, int half_hour) const {
    // [nombre - 1][lieux][zones][de][à][clefs]
    for (int i = 0; byte(table, 0) != 0xFF && i <= byte(table, 0); ++i)
        if (byte(table + 1, i) == room && byte(table + 2, i) == zone && half_hour >= byte(table + 3, i) &&
            half_hour <= byte(table + 4, i))
            return byte(table + 5, i);
    return -1;
}

int LogicTables::door_key(int room, int zone, int half_hour) const { return key_in(0x1B2, room, zone, half_hour); }
int LogicTables::box_key(int room, int zone, int half_hour) const { return key_in(0x1B8, room, zone, half_hour); }

int LogicTables::replacement(int room, int zone) const {
    const auto [at, n] = section(0x1AF, room - 1);
    for (int i = at; i < at + n; ++i)
        if (byte(0x1B0, i) == zone) return byte(0x1B1, i);
    return zone;
}

std::vector<LogicTables::ZoneChange> LogicTables::effects(Effect action, int room, int zone) const {
    const auto [at, n] = section(action, room - 1);
    std::vector<ZoneChange> out;
    for (int i = at; i < at + n; ++i)
        if (byte(action + 1, i) == zone) out.push_back({room, byte(action + 2, i), byte(action + 3, i)});
    return out;
}

std::vector<std::vector<Rect>> LogicTables::zones(int room, bool scenery) const {
    std::vector<std::vector<Rect>> out;
    const int n = word(scenery ? 0x112 : 0x111, room - 1);
    if (n <= 0) return out;
    // bloc n : nombre de zones, puis nombre de rectangles de chacune ; bloc n + 1 : pour chaque zone, les paires
    // x1, x2 de ses rectangles, puis les paires y1, y2 (cases de 8 points, origine 4, 12)
    int base = 0;
    for (int z = 0; z < byte(n, 0); ++z) {
        const int count = beyond(n, z + 1);
        auto& rects = out.emplace_back();
        for (int r = 0; r < count; ++r) {
            auto cell = [&](int k) { return beyond(n + 1, base + k); };
            rects.push_back({4 + 8 * cell(2 * r), 12 + 8 * cell(2 * count + 2 * r), 11 + 8 * cell(2 * r + 1),
                             19 + 8 * cell(2 * count + 2 * r + 1)});
        }
        base += 4 * count;
    }
    return out;
}

int LogicTables::toggle(int room, int zone) const {
    const auto [at, n] = section(0x1AD, room - 1);
    for (int i = at; i < at + n; ++i)
        if (byte(0x1AE, i) == zone) return i;
    return -1;
}

std::vector<LogicTables::Reply> LogicTables::replies(Verb v, int room, bool scenery) const {
    std::vector<Reply> out;
    const int b = kReplyBlocks[static_cast<int>(v)][scenery ? 1 : 0];
    if (!b) return out;
    const auto [at, n] = section(b, room - 1);
    for (int i = at; i < at + n; ++i) out.push_back({byte(b + 1, i), kNarration + word(b + 3, i)});
    return out;
}

int LogicTables::default_text(Verb v, bool scenery) const {
    const int b = kReplyBlocks[static_cast<int>(v)][scenery ? 1 : 0];
    return b ? kNarration + word(b + 2, 0) : -1;
}

LogicTables::Answer LogicTables::reply(Verb v, bool scenery, int room, int zone) const {
    const int b = kReplyBlocks[static_cast<int>(v)][scenery ? 1 : 0];
    const auto [at, n] = section(b, room - 1);
    for (int i = at; zone >= 0 && i < at + n; ++i)
        if (byte(b + 1, i) == zone) return {word(b + 3, i), i};
    return {word(b + 2, 0), -1};
}

int LogicTables::refusal(Refusal action, int room, int zone) const {
    const auto [at, n] = section(action, room - 1);
    for (int i = at; zone >= 0 && i < at + n; ++i)
        if (byte(action + 1, i) == zone) return beyond(action + 2, 2 * i) << 8 | beyond(action + 2, 2 * i + 1);
    return -1;
}

int LogicTables::openable(int room, int zone) const {
    // la zone montrée peut en remplacer une autre (porte ouverte à la place de la porte fermée) : c'est celle-ci
    const auto [from, count] = section(0x1AF, room - 1);
    for (int i = from; zone >= 0 && i < from + count; ++i)
        if (byte(0x1B1, i) == zone) { zone = byte(0x1B0, i); break; }
    const auto [at, n] = section(0x129, room - 1);
    for (int i = 0; zone >= 0 && i < n; ++i)
        if (byte(0x12A, at + i) == zone) return i;
    return -1;
}

std::vector<int> LogicTables::openables(int room) const {
    const auto [at, n] = section(0x129, room - 1);
    std::vector<int> out;
    for (int i = at; i < at + n; ++i) out.push_back(byte(0x12A, i));
    return out;
}

bool LogicTables::opened_by(Verb v, int room, int zone) const {
    const int b = v == Verb::Press ? 0x12D : v == Verb::Lift ? 0x12E : v == Verb::Turn ? 0x12F : 0;
    if (!b || byte(b, 0) == 0xFF) return false;
    for (int i = 0; i <= byte(b, 0); ++i)
        if (byte(b, 1 + 2 * i) == room && byte(b, 2 + 2 * i) == zone) return true;
    return false;
}

std::vector<LogicTables::Container> LogicTables::containers(int room, bool scenery) const {
    const int b = scenery ? 0xBA : 0x88;
    const auto [at, n] = section(b, room - 1);
    std::vector<Container> out;
    for (int i = at; i < at + n; ++i) out.push_back({byte(b + 1, i), byte(b + 2, i) - 1});
    return out;
}

std::vector<LogicTables::Takeable> LogicTables::takeables(int room) const {
    const auto [at, n] = section(0xC0, room - 1);
    std::vector<Takeable> out;
    for (int i = at; i < at + n; ++i) out.push_back({byte(0xC1, i), i, byte(0xC3, i), byte(0xC2, i) == 0xFF});
    return out;
}

LogicTables::Document LogicTables::document(int room, int zone) const {
    for (int i = 0; byte(0x1D7, 0) != 0xFF && i <= byte(0x1D7, 0); ++i)
        if (byte(0x1D8, i) == room && byte(0x1D9, i) == zone) {
            const int text = word(0x1DB, i);
            return {byte(0x1DA, i), text == 0xFFFF ? -1 : text};
        }
    return {-1, -1};
}

bool LogicTables::readable(int room, int zone) const { return document(room, zone).image >= 0; }

int LogicTables::money(int object) const {
    for (int i = 0; i <= word(0x14C, 0); ++i)
        if (word(0x14D, i) == object) return word(0x14E, i);
    return 0;
}

int LogicTables::observation(int room, int half_hour, bool hidden) const {
    const int b = hidden ? 0x0C : 0x0B;             // triplets lieu, demi-heure, texte
    for (int i = 0; byte(b, i) >= 0; i += 3)
        if (byte(b, i) == room && byte(b, i + 1) == half_hour) return byte(b, i + 2);
    return -1;
}

std::vector<LogicTables::Lesson> LogicTables::lessons(int list, int key, int detail) const {
    // [nombre - 1][clés][détails, si la liste en a][1 : question, 0 : sujet][n°]
    std::vector<Lesson> out;
    const int kind = list + (detail == -1 ? 2 : 3);
    for (int i = 0; i <= byte(list, 0); ++i)
        if (word(list + 1, i) == (key & 0xFFFF) && (detail == -1 || byte(list + 2, i) == detail))
            out.push_back({byte(kind, i) == 1, byte(kind + 1, i)});
    return out;
}

std::vector<LogicTables::Clue> LogicTables::reply_clues(int reply) const {
    std::vector<Clue> out;
    for (int i = 0; i < 6; ++i)
        if (word(0x1D0, i) == reply) out.push_back({i, byte(0x1D1, i)});
    return out;
}

std::vector<LogicTables::Clue> LogicTables::object_clues(int object) const {
    std::vector<Clue> out;
    for (int i = 0; i < 16; ++i)
        if (word(0x1D2, i) == object) out.push_back({6 + i, byte(0x1D3, i)});
    return out;
}

std::vector<LogicTables::Clue> LogicTables::text_clues(int text, int kind) const {
    std::vector<Clue> out;
    for (int i = 0; i < 6; ++i)
        if (word(0x1D4, i) == text && byte(0x1D5, i) == kind) out.push_back({i, byte(0x1D6, i)});
    return out;
}

int LogicTables::room_text(int room) {
    if (room < 1 || room > kRooms || room == 16 || room == 17 || room == 18 || room == 23 || room == 30) return -1;
    return 144 + room - (room > 18) - (room > 23);
}

int LogicTables::object_text(int object) const {
    const int v = byte(0xC6, object);
    return v < 0 ? -1 : kObjects + v;
}

// --- interrogatoires ---

int LogicTables::items(Question q) const {
    switch (q) {
    case Schedule: case Noticed: return static_cast<int>(block(q).size() / 2 / kPersons);
    case WhyHere: return kStride[WhyHere];
    case Opinion: return kPersons;
    case Subject: return kStride[Subject];
    }
    return 0;
}

int LogicTables::item_text(Question q, int item) const {
    switch (q) {
    case Schedule: case Noticed: return byte(0x107, item) - 1;
    case Opinion: return 78 + item;
    case Subject: return item < 2 ? 87 + item : byte(0x106, item - 2) - 1;     // Marie, Lucie, puis les sujets
    case WhyHere: break;
    }
    return -1;
}

int LogicTables::answer(Question q, int item, int person) const {
    const int v = q == Opinion ? word(q, person * kPersons + item) : word(q, item * kPersons + person);
    return v > 0 ? kReplies + v : -1;
}

int LogicTables::shown_object(int object, int person) const {
    const int v = word(0x87, object * kPersons + person);
    return v > 0 ? kReplies + v : -1;
}

void LogicTables::read_rules() {
    for (int q = 1; q <= 5; ++q) {
        const int h = kRuleHeader[q], n = byte(h, 0) + 1;    // [n - 1][nombre d'étapes de chaque règle], [clés]
        for (int stage = 0; stage < 3; ++stage) {
            std::vector<int> members;
            for (int r = 0; r < n; ++r)
                if (byte(h, 1 + r) > stage) members.push_back(r);
            const int count = static_cast<int>(members.size()), b = h + 2 + 2 * stage;
            for (int i = 0; i < count; ++i) {
                const int key = word(h + 1, members[i]), type = byte(b, i), against = word(b + 1, i);
                const int said = word(b + 1, count + i), reply = word(b + 1, 2 * count + i);
                Rule r{static_cast<Question>(q), key / kStride[q], key % kStride[q], stage, type, -1, -1, -1,
                       byte(kRulePressure[q] + stage, i), reply > 0 ? kReplies + reply : -1};
                if (type >= 1 && type <= 5) {
                    r.against_person = against / kStride[type];
                    r.against_item = against % kStride[type];
                    r.against_text = said > 0 ? kReplies + said : -1;
                }
                rules_.push_back(r);
            }
        }
    }
}

std::vector<int> LogicTables::quiz() const {
    std::vector<int> out;
    for (int k = 0; k <= byte(0x1F9, 0); ++k) out.push_back(byte(0x1F9, k + 1));
    return out;
}

LogicTables::QuizQuestion LogicTables::quiz_question(int question) const {
    const int k = question - 1;
    QuizQuestion q{{}, byte(0x1FF, k), byte(0x200, k), -1, -1};
    const auto [at, n] = section(0x201, byte(0x1FE, k));
    for (int i = at; i < at + n; ++i) q.answers.push_back(byte(0x202, i));
    int node = 0;
    while (node <= byte(0x1FA, 0) && byte(0x1FB, node) != question) ++node;
    auto next = [&](int block) { const int v = byte(block, node); return v == 0xFF ? -1 : v; };
    q.if_right = next(0x1FC);
    q.if_wrong = next(0x1FD);
    return q;
}

std::vector<int> LogicTables::rules_of(int question, int key) const {
    std::vector<int> out;
    int first = 0;
    for (int q = 1; q < question; ++q) first += byte(kRuleHeader[q], 0) + 1;
    const int h = kRuleHeader[question];
    for (int r = 0; r <= byte(h, 0); ++r)
        if (word(h + 1, r) == key) out.push_back(first + r);
    return out;
}

std::optional<LogicTables::RuleStep> LogicTables::rule_step(int question, int rule, int stage) const {
    const int h = kRuleHeader[question];
    for (int q = 1; q < question; ++q) rule -= byte(kRuleHeader[q], 0) + 1;
    if (stage >= 3 || byte(h, 1 + rule) <= stage) return std::nullopt;
    int rank = 0, count = 0;                        // les étapes ne listent que les règles qui en ont autant
    for (int r = 0; r <= byte(h, 0); ++r) {
        if (byte(h, 1 + r) <= stage) continue;
        ++count;
        rank += r < rule;
    }
    const int b = h + 2 + 2 * stage;
    return RuleStep{byte(b, rank), word(b + 1, rank), word(b + 1, count + rank), byte(kRulePressure[question] + stage, rank),
                    word(b + 1, 2 * count + rank)};
}

int LogicTables::question_rank(int question, int key) const {
    int first = 0;
    for (int q = 1; q < question; ++q) first += word(0x116 + q, 0) + 1;
    if (question >= 1 && question <= 5)
        for (int i = 0; i <= word(0x116 + question, 0); ++i)
            if (word(0x116 + question, 1 + i) == key) return first + i;
    return -1;
}

bool LogicTables::likes(int person, int object) const {
    const auto [at, n] = section(0x130, person);
    for (int i = at; i < at + n; ++i)
        if (byte(0x131, i) == object) return true;
    return false;
}

// --- écran ---

std::array<int, 2> LogicTables::person_click(int person) const {
    return {word(0xF7, 0) + word(0xF7, 2) / 2, word(0xF7, 1) + 8 * person + 4};
}

std::array<int, 2> LogicTables::question_click() const { return {word(0x109, 0) + 10, 0x0C + 5}; }

}  // namespace maupiti
