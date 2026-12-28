#include "travel_check.hpp"

#include <cstdio>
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
    game.original_travel = original;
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

}  // namespace maupiti
