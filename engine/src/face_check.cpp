// Contrôle du visage qui parle : le programme d'origine, émulé (atari_reference.*), sert de référence.
//   1. Images : $120C2 prépare les neuf images de chaque personnage, avec et sans la marque des coups ; comparées
//      point par point à FacePictures.
//   2. Répliques : $BEA4 dit les 450 répliques, avec les quatre suites d'expressions ; sont comparés les sons
//      élémentaires, la suite exacte des images montrées, et leur instant.
#include "face_check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "atari_reference.hpp"
#include "face.hpp"

namespace maupiti {
namespace {

using Memory = std::vector<uint8_t>;
constexpr uint32_t kImages = 0x200000, kBank = 0x210000, kScript = 0x280000, kUnits = 0x2A0000, kScreen = 0x2B0000, kOther = 0x2C0000,
                   kWork = 0x2D0000, kPalette = 0x2F0000;
constexpr int kStride = 160;

void put32(Memory& m, uint32_t a, uint32_t v) { for (int k = 0; k < 4; ++k) m[a + static_cast<uint32_t>(k)] = static_cast<uint8_t>(v >> (24 - 8 * k)); }
int word(const Memory& m, uint32_t a) { return m[a] << 8 | m[a + 1]; }
uint32_t get32(const Memory& m, uint32_t a) { return static_cast<uint32_t>(word(m, a)) << 16 | static_cast<uint32_t>(word(m, a + 2)); }

Memory entry(const std::filesystem::path& dir, int arc, int k) {
    char name[64];
    std::snprintf(name, sizeof name, "arc%02d/entry%03d.bin", arc, k);
    std::ifstream f(dir / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int pixel(const Memory& m, uint32_t base, int x, int y) {
    const uint32_t a = base + static_cast<uint32_t>(y * kStride + x / 16 * 8);
    int v = 0;
    for (int p = 0; p < 4; ++p) v |= (word(m, a + static_cast<uint32_t>(2 * p)) >> (15 - x % 16) & 1) << p;
    return v;
}

int check_pictures(AtariReference& ref, const std::filesystem::path& dir) {
    int errors = 0;
    for (int person = 0; person < 9; ++person)
        for (int beaten = 0; beaten < 2; ++beaten) {
            auto prepare = [&](Memory& m) {
                put32(m, 0x12EFE, kScreen);
                put32(m, 0x12EF6, kOther);
                for (uint32_t skip : {0x1233Au, 0xBCD2u, 0xBCA8u}) { m[skip] = 0x4E; m[skip + 1] = 0x75; }     // chargeur, son : rts
            };
            auto hook = [&](unsigned pc, double, Memory& m, const AtariReference::Registers& r) {
                if (pc != 0x1233A || (r.d[0] & 0xFFFF) != 4) return;            // chargement d'une image (archive 15)
                const Memory data = entry(dir, 15, word(m, 0x1103E));
                std::copy(data.begin(), data.end(), m.begin() + get32(m, 0x11034));
            };
            ref.routine(0x120C2, {kBank, kScript, static_cast<uint32_t>(person), static_cast<uint32_t>(beaten), kImages, kWork, kPalette}, prepare, hook, {0x1233A});

            std::vector<uint8_t> screen(320 * 200, 0);
            auto draw = [&](int k, int dx, int dy) {
                const Image im = decode_image_run(entry(dir, 15, k)).at(0);
                for (int y = 0; y < im.height; ++y)
                    for (int x = 0; x < im.width; ++x) {
                        const uint8_t v = im.pixels[static_cast<size_t>(y) * im.width + x];
                        const int px = im.x + dx + x, py = im.y + dy + y;
                        if (v != im.transparent && v < 16 && px >= 0 && px < 320 && py >= 0 && py < 200) screen[static_cast<size_t>(py) * 320 + px] = v;
                    }
            };
            draw(0, 0, 0);
            draw(3 * person + 1, 0x1C, -1);
            const auto [cx, cy] = FacePictures::corner(person);
            std::vector<uint8_t> strip;
            for (int y = 0; y < FacePictures::kHeight; ++y)
                for (int x = 0; x < FacePictures::kWidth; ++x) strip.push_back(screen[static_cast<size_t>(cy + y) * 320 + cx + x]);
            FacePictures face;
            face.build(strip, decode_image_run(entry(dir, 15, 3 * person + 2)));
            if (beaten) face.bruise(decode_image_run(entry(dir, 15, 3 * person + 3)));
            int wrong = 0, moving = 0;
            for (int k = 0; k < FacePictures::kCount; ++k)
                for (int y = 0; y < FacePictures::kHeight; ++y)
                    for (int x = 0; x < FacePictures::kWidth; ++x) {
                        wrong += face.at(k, x, y) != pixel(ref.memory(), kImages, k * FacePictures::kWidth + x, y);
                        moving += face.at(k, x, y) != face.at(0, x, y);
                    }
            if (wrong) { std::printf("  images du personnage %d%s : %d points différents\n", person, beaten ? " (coups)" : "", wrong); ++errors; }
            if (!moving) { std::printf("  images du personnage %d : toutes identiques\n", person); ++errors; }
        }
    return errors;
}

}  // namespace

int check_faces(const std::filesystem::path& dir, int part, int parts) {
    AtariReference ref(dir);
    const PhoneticScript script(dir);
    if (!ref.ok() || !script.ok()) { std::printf("données absentes %s\n", ref.error().c_str()); return 1; }
    int errors = part == 0 ? check_pictures(ref, dir) : 0;
    const Memory bank = entry(dir, 16, 0), text = entry(dir, 17, 0);
    long said = 0, shown = 0, timed = 0;
    double ratio_sum = 0, ratio_low = 9, ratio_high = 0, worst = 0;
    for (int job = part; job < PhoneticScript::kReplies * 4; job += parts) {
        const int reply = job / 4 + 1, sequence = job % 4, pitch = job % 7 - 3;
        auto prepare = [&](Memory& m) {
            std::copy(bank.begin(), bank.end(), m.begin() + kBank);
            std::copy(text.begin(), text.end(), m.begin() + kScript);
            put32(m, 0x12EEE, kOther);
        };
        Memory units;
        SpeechFaces real;
        auto hook = [&](unsigned pc, double cycles, Memory& m, const AtariReference::Registers& r) {
            if (pc == 0xBFF2) {                     // script transformé en sons élémentaires
                units.assign(m.begin() + kUnits, m.begin() + (r.a[4] & 0xFFFFFF) + 1);
                real.length = cycles;               // début de la diction
            }
            if (pc != 0xC5CC && pc != 0xC620 && pc != 0xC62E && pc != 0xC63C) return;
            const auto picture = static_cast<uint8_t>((r.a[2] - kImages) / 16);
            const bool sound = pc != 0xC5CC;
            if (!real.steps.empty() && real.steps.back().picture == picture && real.steps.back().sound == sound) return;
            real.steps.push_back({cycles - real.length, picture, sound});
        };
        ref.routine(0xBEA4, {kScript, kBank, kScreen, static_cast<uint32_t>(sequence), kImages, 0, 0, kUnits, static_cast<uint32_t>(pitch), static_cast<uint32_t>(reply)}, prepare, hook, {0xBFF2, 0xC5CC, 0xC620, 0xC62E, 0xC63C});
        const SpeechFaces ours = script.read(reply, pitch, sequence);
        ++said;
        const std::string name = "réplique " + std::to_string(reply) + ", suite " + std::to_string(sequence);
        if (const auto u = script.units(reply); u != units) {
            const size_t k = static_cast<size_t>(std::mismatch(u.begin(), u.begin() + static_cast<std::ptrdiff_t>(std::min(u.size(), units.size())), units.begin()).first - u.begin());
            std::printf("  %s : sons différents à partir du %zu (%zu / %zu octets)\n", name.c_str(), k, units.size(), u.size());
            ++errors;
            continue;
        }
        const bool same = std::equal(real.steps.begin(), real.steps.end(), ours.steps.begin(), ours.steps.end(),
                                     [](const auto& a, const auto& b) { return a.picture == b.picture && a.sound == b.sound; });
        shown += static_cast<long>(real.steps.size());
        if (!same) { std::printf("  %s : images différentes (%zu / %zu)\n", name.c_str(), real.steps.size(), ours.steps.size()); ++errors; continue; }
        if (ours.steps.size() < 2 || ours.length <= 0) continue;
        const double ratio = real.steps.back().at / ours.steps.back().at;
        ratio_sum += ratio;
        ++timed;
        ratio_low = std::min(ratio_low, ratio);
        ratio_high = std::max(ratio_high, ratio);
        for (size_t k = 0; k < ours.steps.size(); ++k) worst = std::max(worst, std::abs(real.steps[k].at - ours.steps[k].at));
    }
    std::printf("visages, partie %d/%d : %ld répliques, %ld images ; %d écarts ; durée original / C++ : %.4f (de %.4f à %.4f), "
                "écart d'instant au plus %.1f ms\n",
                part, parts, said, shown, errors, ratio_sum / std::max(1L, timed), ratio_low, ratio_high, worst);
    return errors;
}

int check_voices(const std::filesystem::path& dir, int part, int parts) {
    AtariReference ref(dir);
    const PhoneticScript script(dir);
    if (!ref.ok() || !script.ok()) { std::printf("données absentes %s\n", ref.error().c_str()); return 1; }
    const Memory bank = entry(dir, 16, 0), text = entry(dir, 17, 0);
    int errors = 0;
    long said = 0, levels = 0, loud = 0;
    double worst = 0;
    for (int job = part; job < PhoneticScript::kReplies; job += parts, ++said) {
        const int reply = job + 1, pitch = job % 7 - 3;
        SynthVoice real, ours;
        double start = 0;
        auto prepare = [&](Memory& m) {
            std::copy(bank.begin(), bank.end(), m.begin() + kBank);
            std::copy(text.begin(), text.end(), m.begin() + kScript);
            put32(m, 0x12EEE, kOther);
        };
        auto hook = [&](unsigned pc, double ms, Memory&, const AtariReference::Registers& r) {
            if (pc == 0xC05E) start = ms;           // début de la diction
            else if (pc == 0xC26E) { real.levels.push_back({static_cast<float>(ms - start), static_cast<uint8_t>(r.d[0])}); }
            else if (pc == 0xC100) real.length = ms - start;
        };
        ref.routine(0xBEA4, {kScript, kBank, kScreen, 0, kImages, 0, 0, kUnits, static_cast<uint32_t>(pitch), static_cast<uint32_t>(reply)}, prepare, hook,
                    {0xC05E, 0xC26E, 0xC100});
        script.read(reply, pitch, 0, &ours);
        const size_t n = std::min(real.levels.size(), ours.levels.size());
        size_t k = 0;
        while (k < n && real.levels[k].value == ours.levels[k].value) ++k;
        if (k < n || real.levels.size() != ours.levels.size() || !n) {
            std::printf("  réplique %d : voix différente au niveau %zu (%zu / %zu niveaux)\n", reply, k, real.levels.size(), ours.levels.size());
            ++errors;
            continue;
        }
        levels += static_cast<long>(n);
        for (k = 0; k < n; ++k) {
            loud += real.levels[k].value < 64 || real.levels[k].value > 192;
            worst = std::max(worst, std::abs(static_cast<double>(real.levels[k].at - ours.levels[k].at)));
        }
    }
    std::printf("voix, partie %d/%d : %ld répliques, %ld niveaux (%ld forts) ; %d écarts ; écart d'instant au plus %.2f ms\n", part, parts, said, levels,
                loud, errors, worst);
    return errors;
}

}  // namespace maupiti
