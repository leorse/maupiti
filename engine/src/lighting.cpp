#include "lighting.hpp"

namespace maupiti {

namespace {

// $D34E : (a × (8 - k) + b × k) / 8 pour chaque composante
Palette mix(const Palette& a, const Palette& b, int k) {
    Palette out{};
    for (int i = 0; i < 16; ++i) {
        uint16_t v = 0;
        for (int sh : {8, 4, 0}) {
            const int ca = (a[i] >> sh) & 7, cb = (b[i] >> sh) & 7;
            v |= static_cast<uint16_t>(((ca * (8 - k) + cb * k) >> 3) << sh);
        }
        out[i] = v;
    }
    return out;
}

// $D210, indexé par le n° de ressource du lieu
constexpr uint8_t kIndoor[34] = {1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0};

// $D232 : palettes entre lesquelles on se trouve (0 A, 1 B, 2 C) et avancement en huitièmes (0 : la première seule)
struct Light { int from, to, step; };
Light light(int resource, GameTime time) {
    constexpr int kDusk = 0, kNight = 1, kDay = 2;
    const int t = time.of_day();                    // $D14A : demi-heures × 6 + pas ; $D232 : ramené à un jour
    if (resource >= 0 && resource < 34 && kIndoor[resource] && t >= 0x5B) {
        if (t < 0xFC) return {kDay, kDay, 0};                              // jusqu'à 21:00
        if (t < 0x10C) return {kDay, kDusk, (t - 0xFA) >> 1};
        if (t < 0x113) return {kDusk, kNight, t - 0x10B};                  // jusqu'à 22:55
        return {kNight, kNight, 0};
    }
    if (t < 0x3C) return {kNight, kNight, 0};                              // jusqu'à 5:00
    if (t < 0x4C) return {kNight, kDusk, (t - 0x3A) >> 1};
    if (t < 0x5B) return {kDusk, kDay, (t - 0x4A) >> 1};                   // jusqu'à 7:35
    if (t < 0xE5) return {kDay, kDay, 0};                                  // jusqu'à 19:05
    if (t < 0xED) return {kDay, kDusk, t - 0xE4};
    if (t < 0x10A) return {kDusk, kNight, (t - 0xE9) >> 2};                // jusqu'à 22:10
    return {kNight, kNight, 0};
}

}  // namespace

Palette lit_palette(const std::array<Palette, 3>& set, int resource, GameTime time) {
    const Light l = light(resource, time);
    return l.step ? mix(set[static_cast<size_t>(l.from)], set[static_cast<size_t>(l.to)], l.step) : set[static_cast<size_t>(l.from)];
}

bool light_changing(int resource, GameTime time) { return light(resource, time).step != 0; }

}  // namespace maupiti
