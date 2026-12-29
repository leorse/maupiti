// Contrôle des décors animés : le programme d'origine, émulé (atari_reference.*), sert de référence.
// Chaque lieu est ouvert à une heure et dans un état tirés au sort ($12614), puis avance trame par trame ($12C98)
// pendant que l'heure passe ($D19C) et que des éléments sont actionnés ($10EF0). Sont comparés à chaque trame la place de
// chaque animation dans son programme, l'image montrée et la position des sprites ; à l'ouverture, les images elles-mêmes et
// le premier plan.
#include "decor_check.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "atari_reference.hpp"
#include "game.hpp"

namespace maupiti {

struct DecorCheck {
    using Memory = std::vector<uint8_t>;
    static constexpr uint32_t kData = 0x200000, kList = 0x220000, kRoom = 0x230000, kScratch = 0x280000, kScreen = 0x2B0000, kBack = 0x2C0000,
                              kMask = 0x2D0000, kPalette = 0x2E0000, kSound = 0x2F0000, kStub = 0x300000, kIdle = 0x3F0000;
    static constexpr int kFrames = 1500;

    static uint32_t word(const Memory& m, uint32_t a) { return static_cast<uint32_t>(m[a & 0x3FFFFF]) << 8 | m[(a + 1) & 0x3FFFFF]; }
    static uint32_t get32(const Memory& m, uint32_t a) { return word(m, a) << 16 | word(m, a + 2); }
    static int sword(const Memory& m, uint32_t a) { return static_cast<int16_t>(word(m, a)); }
    static void put16(Memory& m, uint32_t a, uint32_t v) { m[a] = static_cast<uint8_t>(v >> 8); m[a + 1] = static_cast<uint8_t>(v); }
    static void put32(Memory& m, uint32_t a, uint32_t v) { put16(m, a, v >> 16); put16(m, a + 2, v & 0xFFFF); }
    static int pixel(const Memory& m, uint32_t base, int x) {      // point x d'une ligne d'écran
        int v = 0;
        for (int p = 0; p < 4; ++p) v |= static_cast<int>(word(m, base + static_cast<uint32_t>(x / 16 * 8 + 2 * p)) >> (15 - x % 16) & 1) << p;
        return v;
    }

    const Pack& pack;
    Game game;
    AtariReference ref;
    std::mt19937 rng;
    int errors = 0;
    long frames = 0, moved = 0, events = 0, images = 0;

    DecorCheck(const Pack& p, const std::filesystem::path& dir) : pack(p), game(p, dir, nullptr), ref(dir / "atari") {}

    bool complain(const std::string& what) {
        if (++errors <= 12) std::printf("  %s\n", what.c_str());
        return false;
    }

    // état de chaque animation et de chaque sprite, de part et d'autre
    std::string difference(const Memory& m, const std::vector<uint32_t>& shown) {
        const uint32_t list = kList;
        for (const auto& run : game.anims_) {
            const uint32_t s = get32(m, list + 4 * static_cast<uint32_t>(run.a->slot)), base = s + 0x28, tables = base + static_cast<uint32_t>(run.a->program.size()) * 10 + 4;
            const int real[] = {static_cast<int>(get32(m, s + 6) - base) / 10, static_cast<int>(get32(m, s + 2) - base) / 10,
                                static_cast<int>(get32(m, s + 10) - tables) / 2, static_cast<int>(get32(m, s + 14) - tables) / 2, sword(m, s + 0x12), sword(m, s + 0x16),
                                sword(m, s + 0x1A), static_cast<int>(shown[static_cast<size_t>(run.a->slot)])};
            const int ours[] = {static_cast<int>(run.entry), static_cast<int>(run.loop), run.table, run.cur, run.c1, run.c2, run.c3, static_cast<int>(run.frame & 0xFFF0)};
            static const char* names[] = {"entrée", "reprise", "table", "image suivante", "délai", "pause", "répétitions", "image"};
            for (int k = 0; k < 8; ++k)
                if (real[k] != ours[k])
                    return "animation " + std::to_string(run.a->slot) + ", " + names[k] + " : " + std::to_string(real[k]) + " / " + std::to_string(ours[k]);
        }
        for (const auto& w : game.walkers_) {
            const uint32_t at = get32(m, list + 4 * static_cast<uint32_t>(w.s->slot));
            const bool alive = !(at & 0x80000000u);
            if (alive != w.alive) return "sprite " + std::to_string(w.s->slot) + (alive ? " disparu" : " resté");
            if (!alive) continue;
            const uint32_t s = (at & 0x7FFFFFFF) + 2, base = s + 0x38, tables = base + static_cast<uint32_t>(w.path.size()) * 18 + 4;
            const int real[] = {static_cast<int>(get32(m, s + 0x2C) - base) / 18, static_cast<int>(get32(m, s + 0x28) - base) / 18, static_cast<int>(get32(m, s + 0x1A) - tables) / 4,
                                static_cast<int>(get32(m, s + 0x1E) - tables) / 4, sword(m, s + 4), sword(m, s + 6), sword(m, s), sword(m, s + 0x36), sword(m, s + 0xC)};
            const int ours[] = {static_cast<int>(w.entry), static_cast<int>(w.loop), w.table, w.cur, w.x, w.y, w.delay, w.period, w.count};
            static const char* names[] = {"entrée", "reprise", "table", "image", "x", "y", "délai", "cadence", "reste"};
            for (int k = 0; k < 9; ++k)
                if (real[k] != ours[k])
                    return "sprite " + std::to_string(w.s->slot) + ", " + names[k] + " : " + std::to_string(real[k]) + " / " + std::to_string(ours[k]);
        }
        return {};
    }

    void pictures(const Memory& m, const Room& r, const std::string& name) {
        for (const auto& run : game.anims_) {
            const uint32_t work = get32(m, get32(m, kList + 4 * static_cast<uint32_t>(run.a->slot)) + 0x24);
            int wrong = 0;
            for (const uint16_t v : run.a->tables) {
                if (v & 0x8000 && v >= 0xFFF0) continue;
                ++images;
                for (int y = 0; y < run.a->height; ++y)
                    for (int x = 0; x < run.a->width; ++x) {
                        const int X = run.a->x + x, Y = run.a->y + y;
                        if (X < run.clip[0] || X >= run.clip[2] || Y < run.clip[1] || Y >= run.clip[3]) continue;
                        const int real = pixel(m, work + ((v & 0xFFF0u) >> 1) + static_cast<uint32_t>(y) * 160, x), mine = run.a->pixel(v, x, y);
                        wrong += real != mine;
                    }
            }
            if (wrong) complain(name + "animation " + std::to_string(run.a->slot) + " : " + std::to_string(wrong) + " points différents");
        }
        for (const auto& w : game.walkers_) {
            const uint32_t bank = get32(m, (get32(m, kList + 4 * static_cast<uint32_t>(w.s->slot)) & 0x7FFFFFFF) + 2 + 0x30);
            int wrong = 0;
            for (const auto& f : w.s->frames) {
                if (f.row < 0) continue;
                ++images;
                for (int y = 0; y < w.s->height; ++y)
                    for (int x = 0; x < 16; ++x) {
                        const uint32_t line = bank + static_cast<uint32_t>(f.row + y) * 10;
                        const auto row = static_cast<size_t>(f.row + y);
                        const int ours = row < w.s->rows->size() ? (*w.s->rows)[row][static_cast<size_t>(x)] : 16;
                        wrong += (word(m, line + 8) >> (15 - x) & 1 ? pixel(m, line, x) : 16) != ours;
                    }
            }
            if (wrong) complain(name + "sprite " + std::to_string(w.s->slot) + " : " + std::to_string(wrong) + " points différents");
        }
        int wrong = 0;
        for (int y = r.image.y; y < std::min(r.image.y + r.image.height, 174); ++y)
            for (int x = r.image.x; x < r.image.x + r.image.width; ++x) {
                const bool hidden = !(word(m, kMask + static_cast<uint32_t>(y * 40 + x / 16 * 2)) >> (15 - x % 16) & 1);
                wrong += hidden != (!r.front.empty() && r.front[static_cast<size_t>(y) * 320 + x]);
            }
        if (wrong) complain(name + "premier plan : " + std::to_string(wrong) + " points différents");
    }

    void visit(int resource, int half_hour) {
        const int room = pack.room_for_resource(resource);
        if (room < 0) return;
        const Room& r = pack.rooms()[static_cast<size_t>(room)];
        char path[64];
        std::snprintf(path, sizeof path, "arc%02d/entry003.bin", r.atari_archive);
        std::ifstream f(data / path, std::ios::binary);
        const Memory entry{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
        if (entry.size() < 8) return;
        const std::string name = "lieu " + std::to_string(resource + 1) + ", demi-heure " + std::to_string(half_hour) + " : ";
        auto pick = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };

        // éléments déjà actionnés lors d'une visite précédente
        std::vector<Game::Mover> kept(r.movers.size());
        for (auto& k : kept)
            if (pick(0, 1)) k = {pick(0, 1), pick(20, half_hour)};
        auto set_hour = [&](int h) {
            GameState s = game.live();
            s.half_hour = static_cast<int16_t>(h);
            game.set_live(s);
        };
        set_hour(half_hour);
        const int store = Game::kept_movers(resource);
        const bool keeps = store >= 0;
        for (size_t k = 0; k < kept.size() && k < game.movers_[0].size(); ++k)
            if (keeps) game.movers_[static_cast<size_t>(store)][k] = kept[k];
        game.start_decor(room, resource);

        auto prepare = [&](Memory& m) {
            std::copy(entry.begin(), entry.end(), m.begin() + kData);
            for (int y = 0; y < r.image.height; ++y)
                for (int x = 0; x < r.image.width; ++x) {
                    const int X = r.image.x + x, Y = r.image.y + y, v = r.image.pixels[static_cast<size_t>(y) * r.image.width + x];
                    if (X >= 320 || Y >= 200 || v > 15) continue;
                    for (int p = 0; p < 4; ++p)
                        if (v >> p & 1)
                            for (const uint32_t base : {kScreen, kBack}) m[base + static_cast<uint32_t>(Y * 160 + X / 16 * 8 + 2 * p + X % 16 / 8)] |= static_cast<uint8_t>(0x80 >> X % 8);
                }
            std::fill_n(m.begin() + kMask, 0x4000, uint8_t{0xFF});
            for (const auto& [at, v] : {std::pair{0x12C88u, kList}, {0x12C90u, kRoom}, {0x123EEu, kData}, {0x11034u, kData - 2}, {0x11040u, kScratch},
                                        {0x12EFEu, kScreen}, {0x12EF6u, kBack}, {0x12EF2u, kMask}, {0x12EEEu, kSound},
                                        {0xD3B4u, kPalette}, {0xD3B8u, 0xD3C4u}, {0xD3BCu, 0xD3E4u}, {0xD3C0u, 0xD404u}})
                put32(m, at, v);
            for (uint32_t vector = 0x130; vector < 0x1A0; vector += 4) put32(m, vector, kStub + 0x80);                 // pilote de son
            for (uint32_t skip : {0x100DAu, 0xBC8Au, 0xB906u}) put16(m, skip, 0x4E75);       // effacement du masque, sons
            put16(m, 0x12C82, static_cast<uint32_t>(resource));
            put16(m, 0xFA94, static_cast<uint32_t>(resource));
            std::fill_n(m.begin() + 0x12C0A, 0x40, uint8_t{0});         // sinon : restes du lieu précédent
            // type 6 : la bande est décodée sur ce qui traînait dans la mémoire de travail ; ici, des points transparents (couleur 4)
            for (uint32_t at = kScratch + 0x1388; at < kScreen; at += 8) put16(m, at + 4, 0xFFFF);
            put16(m, 0x12C7C, 0xFFFF);
            put16(m, 0x12C72, 0);
            m[0x10DB2] = static_cast<uint8_t>(half_hour);
            if (keeps && !kept.empty()) {
                const uint32_t at = 0x10E75u + m[0x10E54u + static_cast<uint32_t>(resource)];
                for (size_t k = 0; k < kept.size(); ++k) {
                    m[at + 2 * static_cast<uint32_t>(k)] = static_cast<uint8_t>(kept[k].state);
                    m[at + 2 * static_cast<uint32_t>(k) + 1] = static_cast<uint8_t>(kept[k].half_hour);
                }
            }
            // jsr $12614 ; jsr $12C98 ; moveq #n,d0 ; jsr X ; bra
            const uint16_t code[] = {0x4EB9, 1, 0x2614, 0x4EB9, 1, 0x2C98, 0x7000, 0x4EB9, kStub >> 16, (kStub & 0xFFFF) + 0x80, 0x60F0};
            for (size_t k = 0; k < std::size(code); ++k) put16(m, kStub + 2 * static_cast<uint32_t>(k), code[k]);
            put16(m, kStub + 0x80, 0x4E75);
            put32(m, kStub + 0x90, 0x588F4E75);                                                                    // fin : addq #4,a7 ; rts
            // l'heure passe : moveq #n,d2 (laissé par le dessin de l'horloge), puis les arguments de $D19C, qu'il dépile
            for (int k = 0; k < 16; ++k)
                for (const uint32_t at : {0xD3C4u, 0xD3E4u, 0xD404u}) put16(m, at + 2 * static_cast<uint32_t>(k), 0x777);
            const uint16_t time[] = {0x7400, 0x4878, 0, 0x4878, 0, 0x4879, kPalette >> 16, kPalette & 0xFFFF, 0x4EB9, 0, 0xD19C, 0x4E75};
            for (size_t k = 0; k < std::size(time); ++k) put16(m, kStub + 0xA0 + 2 * static_cast<uint32_t>(k), time[k]);
        };
        std::vector<uint32_t> shown(40, 0);
        int frame = -1, hour = half_hour;
        std::string last = "ouverture";
        bool over = false;
        uint32_t current = 0;
        auto slot_of = [&](const Memory& m, uint32_t s) {
            uint32_t k = 0;
            while (k < 39 && (get32(m, kList + 4 * k) & 0x7FFFFFFF) != s) ++k;
            return k;
        };
        auto hook = [&](unsigned pc, double, Memory& m, const AtariReference::Registers& reg) {
            if (pc == 0x1284C) { shown[slot_of(m, reg.a[0])] = reg.d[0] & 0xFFF0; return; }        // image de départ
            if (pc == 0x12D4A) { current = slot_of(m, reg.a[0]); return; }
            if (pc == 0x12D54) { shown[current] = reg.d[0] & 0xFFF0; return; }
            // $12C98 : une trame commence, la précédente est complète
            put16(m, 0x105BE, 0);
            if (over) return;
            if (frame < 0) pictures(m, r, name);
            if (const std::string d = difference(m, shown); !d.empty()) {
                complain(name + "trame " + std::to_string(frame) + " (après : " + last + ") : " + d);
                over = true;
            }
            if (++frame >= kFrames) over = true;
            uint32_t call = kStub + 0x80;
            if (over) call = kStub + 0x90;
            else {
                ++frames;
                moved += game.decor_step();
                if (pick(0, 149) == 0 && !r.movers.empty()) {
                    ++events;
                    // un élément sans segments 2 et 3 n'est jamais actionné par le jeu : l'original y lirait hors de ses données
                    const int n = pick(0, static_cast<int>(r.movers.size()) - 1);
                    const bool moves = std::all_of(r.programs.begin(), r.programs.end(), [&](const Anim& a) {
                        return !(r.movers[static_cast<size_t>(n)] >> a.slot & 1) ||
                               std::count_if(a.program.begin(), a.program.end(), [](const Anim::Entry& e) { return e.table < 0; }) >= 3;
                    });
                    if (pick(0, 2) && keeps && moves) {
                        m[kStub + 13] = static_cast<uint8_t>(n);
                        call = 0x10EF0;
                        game.toggle_mover(n);
                        last = "élément " + std::to_string(n) + " actionné, trame " + std::to_string(frame);
                    } else if (hour < GameTime::kLast) {
                        ++hour;
                        const int step = pick(0, 5);
                        m[kStub + 0xA1] = hour % 2 && step ? 0x7F : 0;
                        put16(m, kStub + 0xA4, static_cast<uint32_t>(step));
                        put16(m, kStub + 0xA8, static_cast<uint32_t>(hour));
                        call = kStub + 0xA0;
                        set_hour(hour);
                        game.move_with_time(hour, step);
                        last = "demi-heure " + std::to_string(hour) + ", trame " + std::to_string(frame);
                    }
                }
            }
            put32(m, kStub + 16, call);
        };
        ref.routine(kStub, {}, prepare, hook, {0x1284C, 0x12D4A, 0x12D54, 0x12C98});
        if (frame < kFrames && !over) complain(name + "l'original ne répond plus");
    }

    std::filesystem::path data;
};

int check_decors(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    DecorCheck c(pack, dir);
    c.data = dir / "atari";
    c.game.quick_speech = c.game.clock_stopped = true;
    if (!c.ref.ok() || !c.game.start()) { std::printf("données absentes %s\n", c.ref.error().c_str()); return 1; }
    c.rng.seed(static_cast<unsigned>(part) + 1);
    int visits = 0;
    for (int job = part; job < 32 * 12; job += parts, ++visits) c.visit(job % 32, std::uniform_int_distribution<int>(GameTime::kFirst, GameTime::kLast - 12)(c.rng));
    std::printf("décors, partie %d/%d : %d visites, %ld trames, %ld changements d'image, %ld événements, %ld images ; %d écarts\n", part, parts, visits, c.frames,
                c.moved, c.events, c.images, c.errors);
    return c.errors;
}

}  // namespace maupiti
