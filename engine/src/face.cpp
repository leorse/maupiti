#include "face.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <utility>

namespace maupiti {
namespace {

// sons du script, dans l'ordre où la boucle de diction les distingue
enum Unit : uint8_t { kVoiced = 0, kNoise = 2, kLink = 4, kNoiseSoft = 6, kGap = 0x20, kStop = 0x2E, kEnd = 0x23, kLevel = 0x61, kPace = 0x66 };
// genre d'un phonème : 0-3 consonnes tenues, 4 autres consonnes, 5 voyelles, 6 voyelles modifiées, 9 silence
enum Kind : uint8_t { kOther = 4, kVowel = 5, kMixedVowel = 6, kSilence = 9 };

// tables de la bibliothèque
constexpr uint32_t kLibrary = 0xB66C, kOpenVoiced = 0xCD4E, kOpenNoise = 0xCD64, kPair = 0xCD88, kBaseVowel = 0xCD9A, kKinds = 0xCDAA,
                   kSoftened = 0xCDC4, kSoftNoise = 0xCDDE, kExpressionStart = 0xD0C6, kExpressions = 0xD0DE;

constexpr uint32_t kDeltas = 0xC2A0;                // seize écarts entre deux échantillons
constexpr double kFirstHalf = 328.1, kSecondHalf = 328.3;   // cycles d'un échantillon, sans l'attente
constexpr double kCyclesPerMs = 8010.613;           // 68000 d'un ST PAL

std::vector<uint8_t> read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

}  // namespace

// ---------------------------------------------------------------------------------------------- images

std::array<int, 2> FacePictures::corner(int person) {
    static constexpr std::array<std::array<int, 2>, 9> kCorner = {{{0x30, 0x46}, {0x40, 0x47}, {0x40, 0x48}, {0x30, 0x4E}, {0x40, 0x49},
                                                                   {0x40, 0x47}, {0x30, 0x41}, {0x30, 0x4A}, {0x30, 0x48}}};
    return kCorner.at(static_cast<size_t>(person));
}

void FacePictures::draw(const Image& im, int dx) {
    for (int y = 0; y < im.height; ++y)
        for (int x = 0; x < im.width; ++x) {
            const uint8_t v = im.pixels[static_cast<size_t>(y) * im.width + x];
            const int px = im.x + dx + x, py = im.y + y;
            if (v == im.transparent || v > 15 || px < 0 || px >= kSheet || py < 0 || py >= kHeight) continue;
            sheet_[static_cast<size_t>(py) * kSheet + px] = v;
        }
}

void FacePictures::build(std::span<const uint8_t> strip, const std::vector<Image>& mouths) {
    sheet_.clear();
    if (mouths.empty() || strip.size() < static_cast<size_t>(kWidth * kHeight)) return;
    sheet_.assign(static_cast<size_t>(kSheet) * kHeight, 0);
    for (int y = 0; y < kHeight; ++y)
        for (int k = 0; k < kCount; ++k)
            std::copy_n(strip.begin() + y * kWidth, kWidth, sheet_.begin() + y * kSheet + k * kWidth);
    draw(mouths[0], 0);
}

void FacePictures::bruise(const std::vector<Image>& marks) {
    if (!ready() || marks.empty()) return;
    for (int k = 0; k < kCount; ++k) draw(marks[0], (k - kCount) * kWidth);
}

// ---------------------------------------------------------------------------------------------- script

PhoneticScript::PhoneticScript(const std::filesystem::path& dir)
    : library_(read_all(dir / "arc00/entry000.bin")), bank_(read_all(dir / "arc16/entry000.bin")),
      script_(read_all(dir / "arc17/entry000.bin")) {
    ok_ = library_.size() > kExpressions - kLibrary + 0x68 && bank_.size() > 0x508 && script_.size() > 0x398;
}

int PhoneticScript::table(uint32_t address, int k) const {
    const size_t o = address - kLibrary + static_cast<size_t>(k);
    return o < library_.size() ? library_[o] : 0;
}

// Transforme les phonèmes en sons élémentaires, en regardant le précédent et le suivant ($BF7C, $C688 à $CD2D)
std::vector<uint8_t> PhoneticScript::units(int reply) const {
    struct Phoneme { uint8_t code = kGap, kind = kSilence, level = 0, pace = 0, hold = 0; };
    std::vector<uint8_t> out;
    if (!ok_ || reply < 1 || reply > kReplies) return out;
    auto put = [&](auto... v) { (out.push_back(static_cast<uint8_t>(v)), ...); };

    Phoneme before, now, next;
    now.kind = 0;
    auto shift = [&] { before = now; now = next; next = {}; };
    auto parse = [&](int word) {
        const int code = word & 0x3F;
        if (code == 0x3C) next.code = kGap;
        else if (code == 0x3D) next.code = kStop;
        else if (code == 0x3E) next.code = kEnd;
        else if (code < 0x16) { next.code = static_cast<uint8_t>(code); next.kind = code < 0x0E ? kVowel : kMixedVowel; }
        else { next.code = static_cast<uint8_t>(code - 0x16); next.kind = static_cast<uint8_t>(code > 0x2F ? kOther : table(kKinds, code - 0x16)); }
        next.hold = static_cast<uint8_t>(word >> 12);
        next.level = static_cast<uint8_t>(word >> 9 & 7);
        next.pace = static_cast<uint8_t>(word >> 6 & 7);
    };
    auto prosody = [&](const Phoneme& p) {          // $C7E6
        if (p.pace) put(kPace, p.pace - 4);
        if (p.level) put(kLevel, p.level - 1);
    };
    auto base = [&](int code) { return table(kBaseVowel, (code - 0x0E) * 2); };
    // voyelle vers laquelle une consonne se lie
    auto target = [&](const Phoneme& p) {
        const int v = p.kind == kVowel ? p.code : p.kind == kMixedVowel ? base(p.code) : p.kind == 3 ? 8 : 7;
        return v == 4 ? 3 : v;
    };

    auto vowel = [&] {
        const int glide = now.kind == kMixedVowel ? base(now.code) : 0, first = glide ? glide : now.code;
        if (before.kind >= kVowel) prosody(now);
        if (before.kind == kSilence) put(kLink, first, 0x16);
        const bool last = next.kind == kSilence;
        const int hold = now.hold;
        auto rise = [&] { put(kVoiced, now.code, 3); };
        auto fall = [&] { put(kVoiced, now.code, 4); if (last) put(kVoiced, now.code, 5); };
        if (hold == 0) {
            if (glide) put(kVoiced, now.code, last ? 0 : 1);
            else fall();
        } else if (hold <= 3) {
            for (int k = 1; k < hold; ++k) put(kVoiced, first, 3);
            rise();
            fall();
        } else {
            for (int k = 0; k < (hold < 7 ? hold - 4 : hold - 7); ++k) put(kVoiced, first, 3);
            if (hold < 7) rise();
            else if (glide) put(kVoiced, now.code, 0);
            else put(kVoiced, now.code, 4, kVoiced, now.code, 5);
        }
    };
    auto held = [&](int voice) {                    // consonnes de genre 2 et 3
        if (before.kind >= kVowel) prosody(now);
        if (before.kind == kSilence) put(kLink, voice, 0x16);
        for (int k = 0; k < now.hold; ++k) put(kVoiced, voice, 3);
        prosody(next);
        if (next.kind == kMixedVowel) put(kLink, base(next.code), now.code);
        else put(kLink, next.code == 4 ? 3 : next.code, now.code);
    };
    auto soften = [&] { if (table(kSoftened, now.code)) ++now.code; };
    auto consonant = [&] {                          // genres 0 et 1
        prosody(now);
        const int to = next.kind == 2 ? 7 : next.kind == 3 ? 8 : next.kind == kMixedVowel ? base(next.code) : next.kind == kVowel ? next.code : 10;
        bool soft = table(kSoftNoise, to * 0x1A + now.code) != 0;
        if (now.hold >= 5) { now.hold -= 5; soft = !soft; }
        const int noise = soft ? kNoiseSoft : kNoise;
        if (now.kind == 0) {
            if (now.code == 0x16) {
                if (before.code == 0x0A) put(kVoiced, 0x10, 4, kVoiced, 0x10, 5);
                if (before.code == 0x0A || before.code == 0x0E || before.code == 0x10 || before.code == 0x15) { now.kind = kSilence; return; }
            }
            for (int k = 0; k < now.hold; ++k) put(noise, now.code, 3);
            put(noise, now.code, 4);
        } else {
            put(noise, now.code, 3);
            for (int k = 0; k < now.hold; ++k) put(noise, now.code, 4);
        }
        if (next.kind == kSilence) { put(noise, now.code, 5); return; }
        if (now.code == 0x16) { now.kind = kSilence; return; }
        if (next.kind < 2 || next.kind == kOther) return;
        prosody(next);
        const int voice = target(next);
        soften();
        if (now.code == 0x11 || now.code == 0x12) now.code = 0x10;
        put(kLink, voice, now.code);
    };
    auto other = [&] {                              // genre 4
        prosody(now);
        for (int k = 0; k < now.hold; ++k) put(kNoise, now.code, 3);
        put(kNoise, now.code, 4);
        if (next.kind == kSilence) { put(kNoise, now.code, 5); return; }
        if (next.kind < 2 || next.kind == kOther) return;
        prosody(next);
        const int voice = target(next);
        soften();
        put(kLink, voice, table(kPair, (now.code - 0x1A) * 2 + 1));
    };
    auto say = [&] {
        if (now.kind == kSilence) { if (now.code != kEnd) for (int k = 0; k <= now.hold; ++k) put(now.code); }
        else if (now.kind >= kVowel) vowel();
        else if (now.kind == 2) held(7);
        else if (now.kind == 3) held(8);
        else if (now.kind == kOther) other();
        else consonant();
    };

    const int from = script16(static_cast<size_t>(reply - 1) * 2), to = script16(static_cast<size_t>(reply) * 2);
    for (int o = from; o < to; o += 2) {
        shift();
        parse(script16(0x398 + static_cast<size_t>(o)));
        say();
    }
    shift();
    say();
    put(kEnd);
    return out;
}

// Suit la boucle de diction ($C066) : échantillons et durée de chaque son élémentaire, image du visage
SpeechFaces PhoneticScript::read(int reply, int pitch, int expressions, SynthVoice* voice) const {
    SpeechFaces r;
    const auto in = units(reply);
    if (in.empty()) return r;
    double cycles = 0;
    int wait = std::max(0, 0x12 - 2 * pitch);       // boucle d'attente entre deux échantillons : hauteur de la voix

    const int sequence = table(kExpressionStart, (expressions & 3) * 2) << 8 | table(kExpressionStart, (expressions & 3) * 2 + 1);
    int step = 0, left = 0, expression = 0;
    auto change_expression = [&] {                  // $C63E : à chaque son, sauf les liaisons
        if (--left >= 0) return;
        if (table(kExpressions, sequence + step) & 0x80) step = 0;
        expression = table(kExpressions, sequence + step + 1);
        left = table(kExpressions, sequence + step + 3);
        step += 4;
    };
    auto show = [&](int opening, bool sound) {
        const auto picture = static_cast<uint8_t>(expression * 3 + opening);
        if (!r.steps.empty() && r.steps.back().picture == picture && r.steps.back().sound == sound) return;
        r.steps.push_back({cycles / kCyclesPerMs, picture, sound});
    };
    int loudness = 0;
    // échantillons de 4 bits, deux par octet : chacun est l'écart avec le précédent ($C248)
    auto play = [&](int from, int to) {
        int value = 0;
        auto sample = [&](int nibble) {
            if (!voice) return;
            const size_t o = kDeltas - kLibrary + static_cast<size_t>(nibble) * 2;
            value += static_cast<int16_t>(library_[o] << 8 | library_[o + 1]);
            const int v = loudness == 1 ? value - (value >> 1) : loudness == 2 ? value - (value >> 2)
                        : loudness == 3 ? value + (value >> 2) : loudness == 4 ? value + (value >> 1) : value;
            voice->levels.push_back({static_cast<float>(cycles / kCyclesPerMs), static_cast<uint8_t>(std::clamp(v + 128, 0, 255))});
        };
        for (int k = from; k < to; ++k) {
            const size_t o = 0x508 + static_cast<size_t>(k);
            const int two = o < bank_.size() ? bank_[o] : 0x88;
            sample(two >> 4);
            cycles += kFirstHalf + 10.0 * wait;
            sample(two & 15);
            cycles += kSecondHalf + 10.0 * wait;
        }
        if (to > from) cycles -= kSecondHalf + 10.0 * wait;     // pas d'attente après le dernier
    };

    for (size_t k = 0; k < in.size();) {
        const uint8_t unit = in[k++];
        // choix du son, avant ses échantillons (moyennes mesurées)
        cycles += unit == kLink ? 726 : unit == kLevel ? 90 : unit == kPace ? 150 : unit == kGap || unit == kStop ? 0 : 980;
        auto take = [&] { return k < in.size() ? static_cast<int>(in[k++]) : 0; };
        if (unit == kLevel) loudness = take();
        else if (unit == kPace) wait = std::max(0, 0x12 - static_cast<int8_t>(2 * pitch + take()));
        else if (unit == kVoiced || unit == kNoise || unit == kNoiseSoft) {
            const int code = take(), part = take();
            change_expression();
            show(std::min(2, table(unit == kVoiced ? kOpenVoiced : kOpenNoise, code)), true);
            const size_t at = (unit == kVoiced ? 0u : unit == kNoise ? 0x86u : 0x15Au) + static_cast<size_t>(code) * 6;
            const int a = bank16(at), b = bank16(at + 2), c = bank16(at + 4), d = bank16(at + 6);
            if (part == 0) play(a, d);
            else if (part == 1) play(a, c);
            else if (part == 2) play(b, d);
            else if (part == 3) play(a, b);
            else if (part == 4) play(b, c);
            else if (part == 5) play(c, d);
            else break;
        } else if (unit == kLink) {
            const int voice = take(), code = take();
            const size_t at = 0x22E + static_cast<size_t>(voice) * 2 + static_cast<size_t>(code) * 0x1C;
            play(bank16(at), bank16(at + 2));
        } else if (unit == kGap || unit == kStop) {
            show(0, false);
            cycles += unit == kGap ? 103225.0 : 2592404.0;
        } else break;
    }
    expression = 0;                                 // à la fin : visage au repos
    show(0, false);
    r.length = cycles / kCyclesPerMs;
    if (voice) voice->length = r.length;
    return r;
}

std::vector<int16_t> SynthVoice::wave(int rate) const {
    std::vector<int16_t> out(static_cast<size_t>(length * rate / 1000));
    const double step = 1000.0 / rate;
    double level = 128, dc = 0;
    size_t next = 0;
    for (size_t k = 0; k < out.size(); ++k) {       // niveau moyen pendant l'échantillon
        double at = static_cast<double>(k) * step, sum = 0;
        const double end = at + step;
        for (; next < levels.size() && levels[next].at < end; ++next) {
            const double when = std::max(at, static_cast<double>(levels[next].at));
            sum += level * (when - at);
            at = when;
            level = levels[next].value;
        }
        sum += level * (end - at);
        const double x = sum / step / 255.0 - 128 / 255.0;
        dc += (x - dc) * 0.0002;
        const double fade = std::min(1.0, static_cast<double>(out.size() - k) / (rate * 0.005));     // pas de claquement à la fin
        out[k] = static_cast<int16_t>(std::clamp((x - dc) * 52000.0 * fade, -32768.0, 32767.0));
    }
    return out;
}

// ---------------------------------------------------------------------------------------------- accord avec la voix

VoiceShape VoiceShape::of(std::span<const int16_t> samples, int rate) {
    VoiceShape v;
    const size_t slice = static_cast<size_t>(std::max(1.0, rate * kStepMs / 1000));
    std::vector<double> loud;
    for (size_t p = 0; p < samples.size(); p += slice) {
        const auto part = samples.subspan(p, std::min(slice, samples.size() - p));
        double sum = 0;
        for (int16_t s : part) sum += static_cast<double>(s) * s;
        loud.push_back(std::sqrt(sum / static_cast<double>(part.size())));
    }
    if (loud.empty()) return v;
    auto sorted = loud;
    const auto high = sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() * 9 / 10);
    std::nth_element(sorted.begin(), high, sorted.end());
    const double floor = *high * 0.08;
    for (double l : loud) v.sound.push_back(l > floor);
    // un creux de moins de 80 ms fait partie d'un mot (consonne)
    for (size_t k = 0; k < v.sound.size();) {
        size_t end = k;
        while (end < v.sound.size() && v.sound[end] == v.sound[k]) ++end;
        if (!v.sound[k] && k > 0 && end < v.sound.size() && end - k < 8) std::fill(v.sound.begin() + static_cast<std::ptrdiff_t>(k), v.sound.begin() + static_cast<std::ptrdiff_t>(end), uint8_t{1});
        k = end;
    }
    return v;
}

void LipSync::start(SpeechFaces faces, const VoiceShape* voice) {
    stop();
    faces_ = std::move(faces);
    spoken_ = 0;
    for (size_t k = 0; k < faces_.steps.size(); ++k)
        if (faces_.steps[k].sound) spoken_ += (k + 1 < faces_.steps.size() ? faces_.steps[k + 1].at : faces_.length) - faces_.steps[k].at;
    if (!voice || spoken_ <= 0 || std::find(voice->sound.begin(), voice->sound.end(), 1) == voice->sound.end()) return;
    sound_ = voice->sound;
    double heard = 0;
    for (uint8_t s : sound_) { sung_.push_back(heard); heard += s ? VoiceShape::kStepMs : 0; }
    sung_.push_back(heard);
}

int LipSync::picture(double ms) const {
    if (faces_.steps.empty()) return 0;
    if (sung_.empty()) {                            // rythme de l'original
        int picture = 0;
        for (const auto& s : faces_.steps) { if (s.at > ms) break; picture = s.picture; }
        return picture;
    }
    // la voix a dit telle part de ses sons : le script en est à la même part des siens ; bouche fermée quand elle se tait
    const auto slice = static_cast<size_t>(std::max(0.0, ms) / VoiceShape::kStepMs);
    if (slice >= sound_.size()) return 0;
    double want = (sung_[slice] + (sound_[slice] ? std::fmod(std::max(0.0, ms), VoiceShape::kStepMs) : 0)) / sung_.back() * spoken_;
    int picture = 0;
    for (size_t k = 0; k < faces_.steps.size(); ++k) {
        if (!faces_.steps[k].sound) continue;
        picture = faces_.steps[k].picture;
        want -= (k + 1 < faces_.steps.size() ? faces_.steps[k + 1].at : faces_.length) - faces_.steps[k].at;
        if (want < 0) break;
    }
    return sound_[slice] ? picture : picture / 3 * 3;
}

}  // namespace maupiti
