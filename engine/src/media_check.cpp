#include "media_check.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "atari_sound.hpp"
#include "face.hpp"
#include "game.hpp"
#include "prints.hpp"
#include "screen_effect.hpp"

namespace maupiti {
namespace {

constexpr int kRate = 44100;

struct Later { double at; unsigned vector, d0; int level; };
struct Scenario {
    std::string name;
    std::function<void(AtariSound&)> start;
    double seconds;
    std::vector<Later> later;
};

std::vector<uint8_t> entry(const std::filesystem::path& dir, int arc, int k) {
    char name[64];
    std::snprintf(name, sizeof name, "arc%02d/entry%03d.bin", arc, k);
    std::ifstream f(dir / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int64_t microseconds(double ms) { return static_cast<int64_t>(ms * 1000 + 0.5); }

int absent() { std::printf("données absentes\n"); return 1; }

}  // namespace

int check_sounds(const std::filesystem::path& dir, int part, int parts) {
    AtariSound snd(dir);
    if (!snd.ok()) return absent();
    std::vector<Scenario> all;
    all.push_back({"titre", [](auto& s) { s.title(); }, 150, {}});
    for (int bank = 0; bank < 42; ++bank) {
        // séquences de la banque : comptées par le pilote lui-même
        snd.music(bank);
        int16_t none = 0;
        snd.render(&none, 0, kRate);
        for (int q = 0; q < 14 && snd.driver().be32(0x389A + 8 * q); ++q)
            all.push_back({"banque " + std::to_string(bank) + " séquence " + std::to_string(q),
                           [=](auto& s) { s.music(bank, q); }, 20, {}});
    }
    for (int bank = 14; bank < 76; ++bank)
        for (unsigned vector : {0x148u, 0x144u})
            all.push_back({"effet " + std::to_string(bank) + (vector == 0x148 ? " (seul)" : " (par-dessus)"),
                           [=](auto& s) { s.effect(bank, vector); }, 12, {}});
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
                       [=](auto& s) { s.room(bank, arc); }, 12, later});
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
                       [=](auto& s) { s.room(bank, arc); }, 22, later});
        ++n;
    }


    PrintBook book("sons");
    int errors = 0;
    for (size_t i = static_cast<size_t>(part); i < all.size(); i += static_cast<size_t>(parts)) {
        const Scenario& sc = all[i];
        Print print;
        std::vector<int16_t> pcm(static_cast<size_t>(sc.seconds * kRate));
        sc.start(snd);
        size_t next = 0;
        constexpr size_t kStep = 441;
        for (size_t p = 0; p < pcm.size(); p += kStep) {
            for (; next < sc.later.size() && sc.later[next].at * kRate <= static_cast<double>(p); ++next)
                snd.call(sc.later[next].vector, sc.later[next].d0, sc.later[next].level);
            snd.render(pcm.data() + p, static_cast<int>(std::min(kStep, pcm.size() - p)), kRate);
        }
        print.bytes(pcm.data(), pcm.size() * sizeof pcm[0]);
        errors += book.check(std::to_string(i), print);
    }
    for (int k = part; k < 146; k += parts) {            // les sons numérisés, un par un
        snd.sample(k, 9600);
        std::vector<int16_t> pcm(static_cast<size_t>(kRate) * 2);
        snd.render(pcm.data(), static_cast<int>(pcm.size()), kRate);
        Print print;
        print.bytes(pcm.data(), pcm.size() * sizeof pcm[0]);
        errors += book.check("numerise" + std::to_string(k), print);
    }
    std::printf("sons, partie %d/%d : %d programmes ou sons, %d écarts\n", part, parts, book.count(), errors);
    return errors;
}

int check_faces(const std::filesystem::path& dir, int part, int parts) {
    const PhoneticScript script(dir);
    if (!script.ok()) return absent();
    PrintBook book("visages");
    int errors = 0;
    for (int person = 0; part == 0 && person < 9; ++person)
        for (const bool beaten : {false, true}) {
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
            Print print;
            for (int k = 0; k < FacePictures::kCount; ++k)
                for (int y = 0; y < FacePictures::kHeight; ++y)
                    for (int x = 0; x < FacePictures::kWidth; ++x) print.number(face.at(k, x, y));
            errors += book.check("images" + std::to_string(person) + (beaten ? "-coups" : ""), print);
        }
    for (int job = part; job < PhoneticScript::kReplies * 4; job += parts) {
        const int reply = job / 4 + 1, sequence = job % 4, pitch = job % 7 - 3;
        const SpeechFaces faces = script.read(reply, pitch, sequence);
        Print print;
        print.number(microseconds(faces.length));
        for (const auto& s : faces.steps) { print.number(microseconds(s.at)); print.number(s.picture); print.number(s.sound); }
        errors += book.check(std::to_string(reply) + "." + std::to_string(sequence), print);
    }
    std::printf("visages, partie %d/%d : %d répliques ou images, %d écarts\n", part, parts, book.count(), errors);
    return errors;
}

int check_voices(const std::filesystem::path& dir, int part, int parts) {
    const PhoneticScript script(dir);
    if (!script.ok()) return absent();
    PrintBook book("voix");
    int errors = 0;
    for (int job = part; job < PhoneticScript::kReplies; job += parts) {
        SynthVoice voice;
        script.read(job + 1, job % 7 - 3, 0, &voice);
        Print print;
        print.number(microseconds(voice.length));
        for (const auto& l : voice.levels) { print.number(microseconds(l.at)); print.number(l.value); }
        errors += book.check(std::to_string(job + 1), print);
    }
    std::printf("voix, partie %d/%d : %d répliques, %d écarts\n", part, parts, book.count(), errors);
    return errors;
}

int check_effects(const std::filesystem::path& dir, int part, int parts) {
    const EffectPatterns patterns(dir);
    if (!patterns.ok()) return absent();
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
    PrintBook book("transitions");
    int errors = 0;
    long steps = 0;
    for (size_t n = 0; n < cases.size(); ++n) {
        const Case c = cases[n];
        ScreenEffect::Pixels before{}, after{};
        for (auto& v : after) v = static_cast<uint8_t>(any(0, 15));
        if (c.mode != 2) for (auto& v : before) v = static_cast<uint8_t>(any(0, 15));     // l'ouverture part d'un écran noir
        Palette from{}, to{};
        for (auto& v : from) v = static_cast<uint16_t>(any(0, 0x777) & 0x777);
        for (auto& v : to) v = static_cast<uint16_t>(any(0, 0x777) & 0x777);
        if (static_cast<int>(n) % parts != part) continue;
        ScreenEffect effect(c.mode, c.effect, c.box, before, after, from, to, patterns);
        Print print;
        for (; !effect.done(); ++steps) {
            print.number(microseconds(effect.wait()));
            effect.advance();
            print.bytes(effect.pixels().data(), effect.pixels().size());
            for (const uint16_t colour : effect.palette()) print.number(colour);
        }
        errors += book.check(std::to_string(n), print);
    }
    std::printf("transitions, partie %d/%d : %d effets, %ld étapes, %d écarts\n", part, parts, book.count(), steps, errors);
    return errors;
}

struct DecorCheck {
    static constexpr int kFrames = 1500;
    const Pack& pack;
    Game game;
    std::mt19937 rng;
    long moved = 0, events = 0;

    DecorCheck(const Pack& p, const std::filesystem::path& dir) : pack(p), game(p, dir, nullptr) {}
    int pick(int lo, int hi) { return lo + static_cast<int>(rng() % static_cast<unsigned>(hi - lo + 1)); }

    Print visit(int resource) {
        Print print;
        const int room = pack.room_for_resource(resource);
        if (room < 0) return print;
        const Room& r = pack.rooms()[static_cast<size_t>(room)];
        int hour = pick(GameTime::kFirst, GameTime::kLast - 12);
        auto set_hour = [&](int h) {
            GameState s = game.live();
            s.half_hour = static_cast<int16_t>(h);
            game.set_live(s);
        };
        set_hour(hour);
        const int store = Game::kept_movers(resource);      // éléments actionnés lors d'une visite précédente
        for (size_t k = 0; store >= 0 && k < r.movers.size() && k < game.movers_[0].size(); ++k) {
            const int state = pick(0, 1);
            game.movers_[static_cast<size_t>(store)][k] = {state, pick(20, hour)};
        }
        game.start_decor(room, resource);
        for (int frame = 0; frame < kFrames; ++frame) {
            for (const auto& run : game.anims_) {
                for (const auto v : {static_cast<int>(run.entry), static_cast<int>(run.loop), run.cur, run.c1, run.c2, run.c3, static_cast<int>(run.frame)}) print.number(v);
                if (frame) continue;
                for (const uint16_t v : run.a->tables)
                    for (int y = 0; v < 0xFFF0 && y < run.a->height; ++y)
                        for (int x = 0; x < run.a->width; ++x) print.number(run.a->pixel(v, x, y));
            }
            for (const auto& w : game.walkers_)
                for (const int v : {static_cast<int>(w.entry), static_cast<int>(w.loop), w.cur, w.x, w.y, w.delay, w.period, w.count, w.alive ? 1 : 0}) print.number(v);
            if (!frame) for (const auto v : r.front) print.number(v);
            moved += game.decor_step();
            if (pick(0, 149) || r.movers.empty()) continue;
            ++events;
            if (pick(0, 2)) game.toggle_mover(pick(0, static_cast<int>(r.movers.size()) - 1));
            else if (hour < GameTime::kLast) { set_hour(++hour); game.move_with_time(hour, pick(0, 5)); }
        }
        return print;
    }
};

int check_decors(const Pack& pack, const std::filesystem::path& dir, int part, int parts) {
    DecorCheck c(pack, dir);
    c.game.quick_speech = c.game.clock_stopped = true;
    if (!c.game.start()) return absent();
    PrintBook book("decors");
    int errors = 0;
    for (int job = part; job < 32 * 12; job += parts) {
        c.rng.seed(static_cast<unsigned>(job) + 1);
        const Print print = c.visit(job % 32);
        errors += book.check(std::to_string(job % 32 + 1) + "." + std::to_string(job / 32), print);
    }
    std::printf("décors, partie %d/%d : %d visites, %ld changements d'image, %ld événements, %d écarts\n", part, parts, book.count(), c.moved, c.events, errors);
    return errors;
}

}  // namespace maupiti
