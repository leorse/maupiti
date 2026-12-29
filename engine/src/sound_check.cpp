// Contrôle du pilote son : le programme d'origine (atari_reference.*, émulé) sert de référence.
//   1. Données : après chaque chargement (partition, sons décodés, volumes, tables), mémoire comparée octet par octet.
//   2. Partition : avant chaque tic de la référence, SoundDriver reçoit son état ; les deux jouent ce tic, et les
//      états obtenus sont comparés champ par champ. Un écart ne se propage donc pas d'un tic à l'autre.
//   3. Lecture : les minuteries de SoundDriver tournent jusqu'au tic suivant ; la position dans chaque échantillon,
//      l'enchaînement des segments et les fins sont comparés à ceux de la référence (à quelques octets près : elle
//      met un temps variable à calculer son tic et à servir ses interruptions).
//   4. Son : les deux versions jouent librement le même programme ; volumes comparés sur 40 ms glissantes.
#include "sound_check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "atari_reference.hpp"
#include "atari_sound.hpp"

namespace maupiti {
namespace {

using Driver = SoundDriver;
constexpr int kRate = 44100;

// État du programme d'origine -> SoundDriver. Voix 0 à 3 : minuteries A, D, C, B.
Driver import_state(const AtariReference& ref) {
    const std::vector<uint8_t>& m = ref.memory();
    Driver d;
    d.ram.assign(m.begin(), m.begin() + Driver::kRamSize);
    auto b = [&](unsigned a) { return m[a]; };
    auto w = [&](unsigned a) { return static_cast<uint16_t>(m[a] << 8 | m[a + 1]); };
    auto l = [&](unsigned a) { return static_cast<uint32_t>(w(a)) << 16 | w(a + 2); };
    auto sb = [&](unsigned a) { return static_cast<int8_t>(m[a]); };
    auto sw = [&](unsigned a) { return static_cast<int16_t>(w(a)); };
    for (int k = 0; k < Driver::kTracks; ++k) {
        const unsigned a = 0x37A0 + 16 * k;
        d.tracks[k] = {b(a) != 0, b(a + 1), l(a + 2), l(a + 6), l(a + 10), sw(a + 14)};
    }
    static constexpr unsigned kVector[4] = {0x134, 0x110, 0x114, 0x120}, kSaved[4] = {0x98, 0xA4, 0xA0, 0x9C},
        kTrampoline[4] = {0x31B8, 0x3214, 0x31F0, 0x31D4}, kFollower[4] = {0x394A, 0x3A24, 0x39DA, 0x3992},
        kLeader[4] = {0x3BEA, 0x3BDC, 0x3BCC, 0x3AC6}, kFollowerPos[4] = {0x394C, 0x3A26, 0x39DC, 0x3994},
        kLeaderPos[4] = {0x3BF0, 0x3BE2, 0x3BD2, 0x3ACC}, kFollowerStep[4] = {0x3954, 0x3A2E, 0x39E4, 0x399C},
        kLeaderStep[4] = {0x3C54, 0x3C2C, 0x3C04, 0x3AD2}, kNewTimer[4] = {0xA8, 0xAE, 0xAC, 0xAA};
    static constexpr int kTimer[4] = {0, 3, 2, 1}, kPrescale[8] = {0, 4, 10, 16, 50, 64, 100, 200};
    for (int k = 0; k < Driver::kVoices; ++k) {
        const unsigned a = 0x337E + 80 * k;
        auto& v = d.voices[k];
        v.on = b(a) != 0;
        v.instrument = l(a + 12);
        v.note = b(a + 11);
        v.pitch = b(a + 0x25);
        v.env_state = b(a + 0x10); v.env = sb(a + 0x11); v.env_period = w(a + 0x12); v.env_count = w(a + 0x14);
        v.env_step = sb(a + 0x16); v.env_target = b(a + 0x17);
        v.vib_count = sw(a + 0x30); v.vib_rise = b(a + 0x32); v.vib = sb(a + 0x33); v.vib_hold = sb(a + 0x34);
        v.vib_state = b(a + 0x35); v.vib_depth = b(a + 0x36); v.vib_step = sb(a + 0x38); v.vib_turn = sb(a + 0x39);
        v.glide = b(a + 0x44) != 0; v.glide_count = b(a + 0x45); v.glide_offset = sw(a + 0x46); v.glide_step = sw(a + 0x48);
        v.cur_pitch = sw(a + 0x22); v.note_index = sw(a + 0x4A); v.detune = sw(a + 0x4C);

        auto& p = d.players[k];
        unsigned handler = l(kVector[k]);
        if (handler == kTrampoline[k]) {
            handler = l(kSaved[k]);
            unsigned timer = w(kNewTimer[k]);
            if (k == 2) timer = (timer >> 12) << 8 | (timer & 0xFF);
            for (int f = 0; f < 228; ++f) if (w(0x8484 + 2 * f) == timer) p.pending = f;
        }
        p.mode = handler == kFollower[k] ? Driver::Player::kFollower
                 : handler == kLeader[k] ? Driver::Player::kLeader : Driver::Player::kLeaderEnded;
        const bool follower = p.mode == Driver::Player::kFollower;
        p.pos = l(follower ? kFollowerPos[k] : kLeaderPos[k]);
        p.step = b(follower ? kFollowerStep[k] : kLeaderStep[k]) == 0x54 ? 2 : 1;
        p.value = b(0x8D + 2 * k);
        for (int q = 0; q < 3; ++q) p.queue[q] = l(8 + 12 * k + 4 * q);
        const auto t = ref.timer(kTimer[k]);
        p.period = kPrescale[t.control & 7] * (t.data ? t.data : 256) / 2457600.0;
        p.next = t.running ? p.period : -1;              // (instant exact inconnu : à une période près)

        const unsigned s = 0x32C6 + 4 * k;
        d.slots[k] = {b(s), b(s + 1), b(s + 2), sb(s + 3)};
        d.ended[k] = b(0x94 + k);
        d.pending[k] = b(0x36F8 + k);
        d.wanted[k] = sw(0x330A + 2 * k);
        d.previous[k] = sw(0x3312 + 2 * k);
        d.halved[k] = b(0x333E + k);
    }
    d.leader = sw(0x331A);
    d.native_mask = b(0xB0);
    d.ambience_active = b(0x379F);
    for (int c = 0; c < 16; ++c) d.programs[c] = l(0x34C8 + 4 * c);
    d.channel = b(0x34C6);
    d.velocity = b(0x337D);
    d.slot_priority = sb(0x34BE);
    d.bank_level = sw(0x17A);
    d.heap = l(0x170); d.heap_base = l(0x174); d.heap_limit = l(0x334E);
    d.load_budget = l(0x36EC);
    d.in_game = b(0x3519) != 0;
    return d;
}

struct Report {
    int errors = 0;
    std::map<std::string, int> by_field;
    std::string where;
    void miss(const std::string& field, long got, long want) {
        ++errors;
        if (++by_field[field] <= 3) std::printf("  ÉCART %s : %s = %ld ($%lX), attendu %ld ($%lX)\n", where.c_str(), field.c_str(), got, got, want, want);
    }
    template <class T> void same(const char* field, int k, T got, T want) {
        if (got != want) miss(field + (k >= 0 ? "[" + std::to_string(k) + "]" : std::string()), static_cast<long>(got), static_cast<long>(want));
    }
    void ram(const char* name, const Driver& got, const Driver& want, uint32_t a, uint32_t b) {
        for (; a < b; ++a)
            if (got.ram[a] != want.ram[a]) {
                char f[64];
                std::snprintf(f, sizeof f, "%s $%X", name, a);
                miss(f, got.ram[a], want.ram[a]);
                return;
            }
    }
};

// États après le même tic. Les champs sans effet (enveloppe d'une voix qui n'en a pas…) ne sont pas comparés.
void compare_state(Report& r, const Driver& g, const Driver& w) {
    for (int k = 0; k < Driver::kTracks; ++k) {
        const auto &a = g.tracks[k], &b = w.tracks[k];
        r.same("piste.finie", k, a.done, b.done);
        r.same("piste.attente", k, a.wait, b.wait);
        r.same("piste.position", k, a.pos, b.pos);
        r.same("piste.suivant", k, a.next, b.next);
        r.same("piste.reprise", k, a.loop, b.loop);
        r.same("piste.fois", k, a.repeats, b.repeats);
    }
    for (int k = 0; k < Driver::kVoices; ++k) {
        const auto &a = g.voices[k], &b = w.voices[k];
        r.same("voix.active", k, a.on, b.on);
        if (a.on && b.on) {
            r.same("voix.instrument", k, a.instrument, b.instrument);
            r.same("voix.note", k, a.note, b.note);
            r.same("voix.hauteur", k, a.pitch, b.pitch);
            r.same("voix.hauteur du tic", k, a.cur_pitch, b.cur_pitch);
            r.same("voix.indice", k, a.note_index, b.note_index);
            r.same("voix.vibrato", k, a.detune, b.detune);
            r.same("env.état", k, a.env_state, b.env_state);
            if (a.env_state) {
                r.same("env.valeur", k, a.env, b.env);
                r.same("env.pas", k, a.env_step, b.env_step);
                if (a.env_state != 16) {
                    r.same("env.cible", k, a.env_target, b.env_target);
                    r.same("env.période", k, a.env_period, b.env_period);
                    r.same("env.compte", k, a.env_count, b.env_count);
                }
            }
            r.same("vib.état", k, a.vib_state, b.vib_state);
            if (a.vib_state) r.same("vib.compte", k, a.vib_count, b.vib_count);
            if (a.vib_state > 4) {
                r.same("vib.valeur", k, a.vib, b.vib);
                r.same("vib.tenue", k, a.vib_hold, b.vib_hold);
                r.same("vib.montée", k, a.vib_rise, b.vib_rise);
                r.same("vib.amplitude", k, a.vib_depth, b.vib_depth);
                r.same("vib.sens", k, a.vib_step, b.vib_step);
                r.same("vib.borne", k, a.vib_turn, b.vib_turn);
            }
            r.same("glissé", k, a.glide, b.glide);
            if (a.glide) {
                r.same("glissé.compte", k, a.glide_count, b.glide_count);
                r.same("glissé.écart", k, a.glide_offset, b.glide_offset);
                r.same("glissé.pas", k, a.glide_step, b.glide_step);
            }
        }
        const auto &p = g.players[k], &q = w.players[k];
        r.same("lecture.en marche", k, p.next >= 0, q.next >= 0);
        if (p.next >= 0 && q.next >= 0) {
            r.same("lecture.rôle", k, static_cast<int>(p.mode), static_cast<int>(q.mode));
            r.same("lecture.fréquence", k, p.period, q.period);
            r.same("lecture.nouvelle fréquence", k, p.pending, q.pending);
            if (q.mode != Driver::Player::kLeaderEnded) {
                r.same("lecture.position", k, p.pos, q.pos);
                r.same("lecture.pas", k, p.step, q.step);
                for (int i = 0; i < 3; ++i) {
                    r.same("lecture.file", k, p.queue[i], q.queue[i]);
                    if (!q.queue[i]) break;
                }
            }
        }
        r.same("lecture.octet", k, p.value, q.value);
        const auto &s = g.slots[k], &t = w.slots[k];
        r.same("attribution.voix", k, s.voice, t.voice);
        r.same("attribution.note", k, s.note, t.note);
        r.same("attribution.instrument", k, s.instrument, t.instrument);
        r.same("attribution.état", k, s.state, t.state);
        r.same("fini", k, g.ended[k], w.ended[k]);
        r.same("à lancer", k, g.pending[k], w.pending[k]);
        r.same("fréquence", k, g.wanted[k], w.wanted[k]);
        r.same("fréquence précédente", k, g.previous[k], w.previous[k]);
        r.same("allégée", k, g.halved[k], w.halved[k]);
    }
    r.same("meneuse", -1, g.leader, w.leader);
    r.same("voix à 9600 Hz", -1, g.native_mask, w.native_mask);
    r.same("ambiances", -1, g.ambience_active, w.ambience_active);
    for (int c = 0; c < 16; ++c) r.same("programme", c, g.programs[c], w.programs[c]);
    r.ram("programmes", g, w, 0x864C, 0x8BEC);
    for (int i = 0; i < Driver::kInstrumentCount; ++i) {
        const uint32_t a = Driver::kInstruments + 100 * i;
        r.ram("instrument", g, w, a, a + 100);
    }
}

// Mémoire après un chargement
void compare_data(Report& r, const Driver& g, const Driver& w) {
    r.same("tas", -1, g.heap, w.heap);
    r.same("base du tas", -1, g.heap_base, w.heap_base);
    r.same("limite du tas", -1, g.heap_limit, w.heap_limit);
    r.same("budget", -1, g.load_budget, w.load_budget);
    r.same("volume", -1, g.bank_level, w.bank_level);
    r.ram("volumes des sons", g, w, 0x35BC, 0x36EC);
    r.ram("listes", g, w, 0x3840, 0x3936);
    r.ram("description des sons", g, w, w.in_game ? 0x7C70 : 0xA778, w.in_game ? 0x8484 : 0xAE50);
    r.ram("table des minuteries", g, w, 0x8484, 0x864C);
    r.ram("table des sons", g, w, 0x8BEC, 0x956C);
    r.ram("partition du lieu", g, w, 0x956C, 0x9E7C);
    r.ram("partition d'effet", g, w, 0x9E7C, 0xA778);
    r.ram("sons décodés", g, w, w.in_game ? Driver::kGameHeap : Driver::kTitleHeap, std::max(g.heap, w.heap));
}

struct Later { double at; unsigned vector, d0; int level; };
struct Scenario {
    std::string name;
    std::function<void(AtariReference&)> start_ref;
    std::function<void(AtariSound&)> start_new;
    double seconds;
    std::vector<Later> later;
};

std::vector<double> loudness(const std::vector<int16_t>& pcm) {
    std::vector<double> out;
    constexpr size_t kWindow = kRate / 25, kStep = kRate / 200;      // 40 ms, tous les 5 ms
    for (size_t p = 0; p + kWindow <= pcm.size(); p += kStep) {
        double sum = 0;
        for (size_t k = 0; k < kWindow; ++k) sum += double{static_cast<double>(pcm[p + k])} * pcm[p + k];
        out.push_back(std::sqrt(sum / kWindow));
    }
    return out;
}

}  // namespace

int check_sounds(const std::filesystem::path& dir, int part, int parts) {
    AtariReference ref(dir);
    AtariSound snd(dir);
    if (!ref.ok() || !snd.ok()) { std::printf("données absentes : %s%s\n", ref.error().c_str(), snd.error().c_str()); return 1; }

    ref.instant_calls = true;                            // (sinon : décodage des sons en 0,1 à 1 s)

    std::vector<Scenario> all;
    all.push_back({"titre", [](auto& s) { s.title(); }, [](auto& s) { s.title(); }, 150, {}});
    for (int bank = 0; bank < 42; ++bank) {
        // séquences de la banque : comptées par le pilote lui-même
        snd.music(bank);
        int16_t none = 0;
        snd.render(&none, 0, kRate);
        for (int q = 0; q < 14 && snd.driver().be32(0x389A + 8 * q); ++q)
            all.push_back({"banque " + std::to_string(bank) + " séquence " + std::to_string(q),
                           [=](auto& s) { s.music(bank, q); }, [=](auto& s) { s.music(bank, q); }, 20, {}});
    }
    for (int bank = 14; bank < 76; ++bank)
        for (unsigned vector : {0x148u, 0x144u})
            all.push_back({"effet " + std::to_string(bank) + (vector == 0x148 ? " (seul)" : " (par-dessus)"),
                           [=](auto& s) { s.effect(bank, vector); }, [=](auto& s) { s.effect(bank, vector); }, 12, {}});
    // lieux : musique, ambiances déclenchées, bruitages par-dessus, coupures
    int n = 0;
    for (int arc = 0; arc < 64; ++arc) {
        char name[64];
        std::snprintf(name, sizeof name, "arc%02d/entry002.bin", arc);
        std::error_code ec;
        const auto size = std::filesystem::file_size(dir / name, ec);
        if (ec || size <= 4 || size > 2000 || arc < 24 || arc > 52) continue;   // archives des lieux
        const int tracks = std::min(snd.ambience_track_count(arc), 6);
        if (!tracks) continue;
        const int bank = n % 14;
        std::vector<Later> later = {{0.02, 0x164, 0, 0}};
        for (int k = 0; k < 120; ++k) later.push_back({0.1 + 0.1 * k, 0x138, static_cast<unsigned>(k % tracks), 0});
        all.push_back({"lieu de l'archive " + std::to_string(arc) + ", banque " + std::to_string(bank) + ", sans bruitage",
                       [=](auto& s) { s.room(bank, arc); }, [=](auto& s) { s.room(bank, arc); }, 12, later});
        later.resize(1);
        // (pas de piste redéclenchée autour de l'appel 7 : dans l'original, une piste 4 déjà en cours fausse alors le
        // compte des pistes, et le pilote lit de la mémoire quelconque comme une piste ; SoundDriver est borné)
        for (int k = 0; k < 220; ++k) if (k < 90 || k > 180 || k % 7 == 6) later.push_back({0.1 + 0.1 * k, 0x138, static_cast<unsigned>(k % 7 == 6 ? 6 : k % tracks), 0});
        later.push_back({3, 0x144, static_cast<unsigned>(42 + n * 5 % 34), 0});
        later.push_back({6, 0x148, static_cast<unsigned>(42 + n * 7 % 34), n % 3 ? 3 : 0});
        later.push_back({9, 0x14C, 0, 2});
        later.push_back({9.3, 0x148, static_cast<unsigned>(14 + n % 15), 0});
        later.push_back({12, 0x17E, 0, 0});
        if (tracks > 1) later.push_back({13, 0x138, 7, 0});
        later.push_back({14, 0x13C, n % 2 ? 0x30u : 0x20u, 0});
        later.push_back({15, 0x14C, 0, 0});
        std::stable_sort(later.begin(), later.end(), [](const Later& a, const Later& b) { return a.at < b.at; });
        all.push_back({"lieu de l'archive " + std::to_string(arc) + ", banque " + std::to_string(bank),
                       [=](auto& s) { s.room(bank, arc); }, [=](auto& s) { s.room(bank, arc); }, 22, later});
        ++n;
    }

    Report r;
    long ticks = 0, data = 0;
    double worst = 1, total = 0;
    int heard = 0;
    long reads = 0, far = 0, elsewhere = 0;
    double gap_sum = 0;
    for (size_t i = static_cast<size_t>(part); i < all.size(); i += static_cast<size_t>(parts)) {
        const Scenario& sc = all[i];
        long tick = 0;
        Driver played;                                   // état après le tic précédent
        // un même objet pilote sert à tous les tics : seules ses données changent
        ref.on_tick = [&] {
            const auto& m = ref.memory();
            if (m[0x17C] | m[0x17D]) { played = Driver{}; return; }   // pilote suspendu (démarrage)
            Driver got = import_state(ref);
            if (played.next_player_event() >= 0) {
                while (played.next_player_event() >= 0 && played.next_player_event() < 1 / Driver::kTickHz) played.run_player_event();
                for (int k = 0; k < Driver::kVoices; ++k) {
                    const auto &p = played.players[k], &q = got.players[k];
                    if (p.next < 0 && q.next < 0) continue;
                    ++reads;
                    if ((p.next < 0) != (q.next < 0) || p.mode != q.mode || p.queue[0] != q.queue[0]) { ++elsewhere; continue; }
                    if (p.mode == Driver::Player::kLeaderEnded) continue;
                    const double gap = std::abs(static_cast<double>(p.pos) - q.pos);
                    gap_sum += gap;
                    far += gap > 60;
                }
            }
            ref.isolated_tick([&] {
                const Driver before = got;
                got.tick();
                r.where = sc.name + ", tic " + std::to_string(tick);
                const int errors = r.errors;
                const Driver want = import_state(ref);
                compare_state(r, got, want);
                played = got;
                if (r.errors > errors && std::getenv("MAUPITI_DEBUG")) {   // attributions et pistes avant, obtenues, attendues
                    for (const Driver* d : std::initializer_list<const Driver*>{&before, &got, &want}) {
                        for (const auto& s : d->slots) std::printf(" %d:n%d/i%d/%d", s.voice, s.note, s.instrument, s.state);
                        std::printf(" |");
                        for (int k = 0; k < Driver::kTracks; ++k) std::printf(" %d%s:%X", d->tracks[k].wait, d->tracks[k].done ? "x" : "", d->tracks[k].pos);
                        std::printf(" | amb %d prio %d fini %d%d%d%d\n", d->ambience_active, d->slot_priority, d->ended[0], d->ended[1], d->ended[2], d->ended[3]);
                    }
                }
            });
            ++tick;
            ++ticks;
        };
        std::vector<int16_t> a(static_cast<size_t>(sc.seconds * kRate)), b(a.size());
        sc.start_ref(ref);
        sc.start_new(snd);
        size_t next = 0;
        constexpr size_t kStep = 441;
        for (size_t p = 0; p < a.size(); p += kStep) {
            const int len = static_cast<int>(std::min(kStep, a.size() - p));
            while (next < sc.later.size() && sc.later[next].at * kRate <= static_cast<double>(p)) {
                const Later& c = sc.later[next++];
                if (c.vector != 0x138) played = Driver{};  // (l'appel modifie les voix entre deux tics)
                ref.call(c.vector, c.d0, c.level ? 0x17A : 0, static_cast<unsigned>(c.level));
                snd.call(c.vector, c.d0, c.level);
            }
            ref.render(a.data() + p, len, kRate);
            snd.render(b.data() + p, len, kRate);
            if (p == 0) {
                r.where = sc.name + ", chargement";
                compare_data(r, snd.driver(), import_state(ref));
                ++data;
            }
        }
        // volumes entendus : corrélation, au meilleur décalage de ± 60 ms (l'original met du temps à calculer)
        const auto x = loudness(a), y = loudness(b);
        double best = -1;
        int best_lag = 0;
        for (int lag = -12; lag <= 12; ++lag) {
            double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, c = 0;
            for (int k = 12; k + 12 < static_cast<int>(x.size()); ++k) {
                const double u = x[static_cast<size_t>(k)], v = y[static_cast<size_t>(k + lag)];
                sx += u; sy += v; sxx += u * u; syy += v * v; sxy += u * v; ++c;
            }
            const double vx = sxx - sx * sx / c, vy = syy - sy * sy / c;
            const double corr = vx < 1 && vy < 1 ? 1.0 : vx < 1 || vy < 1 ? 0.0 : (sxy - sx * sy / c) / std::sqrt(vx * vy);
            if (corr > best) { best = corr; best_lag = 5 * lag; }
        }
        double ex = 0, ey = 0;
        for (double u : x) ex += u * u;
        for (double u : y) ey += u * u;
        if (best < 0.95) std::printf("  volume peu ressemblant (%.3f à %d ms, énergie %.2f) : %s\n", best, best_lag, ey / std::max(ex, 1.0), sc.name.c_str());
        if (best < 0.9 && std::getenv("MAUPITI_DEBUG"))  // volume par demi-seconde : original / C++
            for (size_t k = 0; k + 100 <= x.size(); k += 100) {
                double u = 0, v = 0;
                for (size_t q = k; q < k + 100; ++q) { u += x[q]; v += y[q]; }
                std::printf("    %4.1f s : %5.0f %5.0f\n", static_cast<double>(k) / 200, u / 100, v / 100);
            }
        worst = std::min(worst, best);
        total += best;
        ++heard;
    }
    ref.on_tick = nullptr;
    // les 146 sons numérisés, un par un
    long samples = 0;
    for (int k = part; k < 146; k += parts) {
        ref.sample(k, 9600);
        snd.sample(k, 9600);
        int16_t none[2];
        ref.render(none, 1, kRate);
        snd.render(none, 1, kRate);
        r.where = "son " + std::to_string(k);
        compare_data(r, snd.driver(), import_state(ref));
        ++samples;
    }
    std::printf("sons, partie %d/%d : %d programmes, %ld tics, %ld chargements, %ld sons ; %d écarts ; "
                "volumes : ressemblance moyenne %.4f, minimale %.4f\n",
                part, parts, heard, ticks, data, samples, r.errors, heard ? total / heard : 1.0, worst);
    std::printf("  lecture : %ld relevés, écart moyen %.1f octets, %ld au-delà de 60, %ld dans un autre segment\n",
                reads, gap_sum / std::max(1L, reads), far, elsewhere);
    for (const auto& [f, c] : r.by_field) std::printf("  %6d x %s\n", c, f.c_str());
    return r.errors;
}

}  // namespace maupiti
