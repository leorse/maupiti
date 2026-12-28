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

}  // namespace

Palette lit_palette(const std::array<Palette, 3>& set, int resource, GameTime time) {
    const Palette &dusk = set[0], &night = set[1], &day = set[2];
    const int t = time.of_day();                    // $D14A : demi-heures × 6 + pas ; $D232 : ramené à un jour
    if (resource >= 0 && resource < 34 && kIndoor[resource] && t >= 0x5B) {
        if (t < 0xFC) return day;                                          // jusqu'à 21:00
        if (t < 0x10C) return mix(day, dusk, (t - 0xFA) >> 1);
        if (t < 0x113) return mix(dusk, night, t - 0x10B);                 // jusqu'à 22:55
        return night;
    }
    if (t < 0x3C) return night;                                            // jusqu'à 5:00
    if (t < 0x4C) return mix(night, dusk, (t - 0x3A) >> 1);
    if (t < 0x5B) return mix(dusk, day, (t - 0x4A) >> 1);                  // jusqu'à 7:35
    if (t < 0xE5) return day;                                              // jusqu'à 19:05
    if (t < 0xED) return mix(day, dusk, t - 0xE4);
    if (t < 0x10A) return mix(dusk, night, (t - 0xE9) >> 2);               // jusqu'à 22:10
    return night;
}

}  // namespace maupiti
