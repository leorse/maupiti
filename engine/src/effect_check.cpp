// Contrôle des transitions d'écran : la routine d'origine ($D424), émulée (atari_reference.*), sert de référence.
// Images et palettes au hasard ; après chaque étape, l'écran et les couleurs sont comparés, et la durée de l'étape relevée.
#include "effect_check.hpp"

#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "atari_reference.hpp"
#include "screen_effect.hpp"

namespace maupiti {
namespace {

using Memory = std::vector<uint8_t>;
constexpr uint32_t kSource = 0x200000, kShown = 0x210000, kColours = 0x220000;

void put16(Memory& m, uint32_t a, int v) { m[a] = static_cast<uint8_t>(v >> 8); m[a + 1] = static_cast<uint8_t>(v); }

void to_planes(Memory& m, uint32_t base, const ScreenEffect::Pixels& px) {
    for (uint32_t y = 0; y < kScreenH; ++y)
        for (uint32_t block = 0; block < kScreenW / 16; ++block)
            for (uint32_t plane = 0; plane < 4; ++plane) {
                int v = 0;
                for (uint32_t x = 0; x < 16; ++x) v = v << 1 | (px[y * kScreenW + block * 16 + x] >> plane & 1);
                put16(m, base + y * 160 + block * 8 + plane * 2, v);
            }
}

ScreenEffect::Pixels from_planes(const Memory& m, uint32_t base) {
    ScreenEffect::Pixels px{};
    for (uint32_t y = 0; y < kScreenH; ++y)
        for (uint32_t x = 0; x < kScreenW; ++x) {
            const uint32_t a = base + y * 160 + x / 16 * 8 + (x & 15) / 8;
            for (uint32_t plane = 0; plane < 4; ++plane) px[y * kScreenW + x] |= static_cast<uint8_t>((m[a + plane * 2] >> (7 - x % 8) & 1) << plane);
        }
    return px;
}

}  // namespace

int check_effects(const std::filesystem::path& dir, int part, int parts) {
    AtariReference ref(dir);
    const EffectPatterns patterns(dir);
    if (!ref.ok() || !patterns.ok()) { std::printf("données absentes %s\n", ref.error().c_str()); return 1; }
    using Box = ScreenEffect::Box;
    struct Case { int mode, effect; Box box; };
    const Box full{0, 0, 0x13F, 0xC7};
    std::vector<Case> cases = {{0, 0, full}, {1, 0, full}, {2, 2, full}, {3, 1, full}, {6, 0, full}};
    std::mt19937 rng(19900501);
    auto any = [&](int lo, int hi) { return lo + static_cast<int>(rng() % static_cast<unsigned>(hi - lo + 1)); };
    // les rectangles du jeu, puis d'autres
    const Box boxes[] = {full, {4, 0x0C, 0x13B, 0xAE}, {4, 0x0C, 0x103, 0xAE}, {4, 0x0C, 0x13B, 0xC3}, {0x108, 0x6C, 0x13B, 0xC3}, {0x109, 0xB4, 0x13B, 0xC3},
                         {3, 0x0B, 0x13F, 0xC7}, {4, 0xB4, 0x103, 0xC3}, {4, 0x91, 0x13B, 0xC3}, {0x109, 0x6D, 0x13B, 0x76}, {0x93, 0x54, 0x11B, 0x7D}};
    for (int effect = 0; effect < 12; ++effect)
        for (const Box& b : boxes) cases.push_back({4 + (effect + static_cast<int>(&b - boxes)) % 2, effect, b});
    for (int k = 0; k < 60; ++k) {
        const int x = any(0, 300), y = any(0, 190);
        cases.push_back({any(4, 5), any(0, 11), {x, y, any(x, 319), any(y, 199)}});
    }
    int errors = 0, played = 0;
    long steps = 0;
    double slowest = 0, real_total = 0, our_total = 0;
    for (size_t n = 0; n < cases.size(); ++n) {
        const Case c = cases[n];
        ScreenEffect::Pixels before{}, after{};
        for (auto& v : after) v = static_cast<uint8_t>(any(0, 15));
        if (c.mode != 2) for (auto& v : before) v = static_cast<uint8_t>(any(0, 15));     // l'ouverture part d'un écran noir
        Palette from{}, to{};
        for (auto& v : from) v = static_cast<uint16_t>(any(0, 0x777) & 0x777);
        for (auto& v : to) v = static_cast<uint16_t>(any(0, 0x777) & 0x777);
        if (static_cast<int>(n) % parts != part) continue;
        ++played;
        ScreenEffect ours(c.mode, c.effect, c.box, before, after, from, to, patterns);
        const std::string name = "mode " + std::to_string(c.mode) + ", effet " + std::to_string(c.effect) + ", rectangle " + std::to_string(c.box.x1) + "," +
                                 std::to_string(c.box.y1) + "-" + std::to_string(c.box.x2) + "," + std::to_string(c.box.y2);
        int wrong = 0;
        double last = -1, expected = 0;
        auto compare = [&](const Memory& m, bool colours) {
            if (from_planes(m, kShown) != ours.pixels() || (colours && ref.palette() != ours.palette())) ++wrong;
        };
        auto prepare = [&](Memory& m) {
            to_planes(m, kSource, after);
            to_planes(m, kShown, before);
            for (uint32_t k = 0; k < 16; ++k) { put16(m, kColours + 2 * k, to[k]); ref.set_colour(static_cast<int>(k), from[k]); }
        };
        auto hook = [&](unsigned, double ms, Memory& m, const AtariReference::Registers&) {
            if (c.mode >= 4 && ref.palette() != ours.palette()) ++wrong;     // couleurs laissées par le passage d'avant
            expected = ours.wait();
            ours.advance();
            ++steps;
            compare(m, c.mode < 4);
            if (last >= 0) {
                real_total += ms - last;
                our_total += expected;
                slowest = std::max(slowest, std::abs(ms - last - expected));
                if (std::getenv("MAUPITI_DEBUG")) std::printf("%d %d %d %d %d %.3f %.3f\n", c.mode, c.effect, (c.box.x2 >> 4) - (c.box.x1 >> 4) + 1,
                                                                 c.box.y2 - c.box.y1 + 1, static_cast<int>(steps), ms - last, expected);
            }
            last = ms;
        };
        const auto arg = [](int v) { return static_cast<uint32_t>(v); };
        ref.routine(0xD424, {arg(c.mode), arg(c.effect), kColours, kSource, kShown, arg(c.box.x1), arg(c.box.y1), arg(c.box.x2), arg(c.box.y2)}, prepare, hook,
                    {0xD53A, 0xD584, 0xD6E6, 0xD8C6, 0xDFF8});
        if (!ours.done()) { std::printf("  %s : pas le même nombre d'étapes\n", name.c_str()); ++errors; }
        else {
            compare(ref.memory(), true);
            if (wrong) { std::printf("  %s : %d étapes différentes\n", name.c_str(), wrong); ++errors; }
        }
    }
    std::printf("transitions, partie %d/%d : %d effets, %ld étapes ; %d écarts ; durée original / C++ : %.3f, écart d'une étape au plus %.2f ms\n", part, parts,
                played, steps, errors, real_total / std::max(0.001, our_total), slowest);
    return errors;
}

}  // namespace maupiti
