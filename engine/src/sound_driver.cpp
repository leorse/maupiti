// Pilote son Atari en C++. Les adresses entre parenthèses sont celles des routines d'origine (archive 2).
//
// L'original sait aussi faire des arpèges, des accords (modes 3 et 4) et suivre une molette de modulation : aucun des
// 140 instruments du jeu ne s'en sert, ces branches ne sont pas reprises.
#include "sound_driver.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <utility>

namespace maupiti {
namespace {

// tables de l'archive 2
constexpr uint32_t kDriver = 0x138, kDeltas = 0x1268, kLevelShifts = 0x60E, kChannelPrograms = 0x32B6,
                   kAlignedLoad = 0x3334, kSegments = 0x36FC, kReleaseSegments = 0x3734, kPitchCurve = 0x3742,
                   kPrescaleCost = 0x378C, kSilence = 0x3790, kExtraLists = 0x3840, kExtraScore = 0x3844;
// zones de travail
constexpr uint32_t kPlainLevels = 0x3524, kMusicLevels = 0x35BC, kEffectLevels = 0x3654;   // 152 octets chacune
constexpr uint32_t kTitleList = 0x385A, kMusicList = 0x389A, kEffectList = 0x38C2, kAmbienceList = 0x38DE,
                   kSegmentList = 0x3916;
constexpr uint32_t kTimerTable = 0x8484, kPrograms = 0x864C, kMusicBank = 0x956C, kEffectBank = 0x9E7C;
constexpr int kLevelCount = 0x98, kProgramSize = 90;
constexpr int kNativeFreq = 179;                         // ligne de la table des minuteries : 9600 Hz

// fiche d'un instrument
enum : uint32_t {
    kVelocity = 6,                                       // par voix (travail)
    kAttackTime = 0x0C, kAttack = 0x0E, kDecay = 0x0F, kDecayTime = 0x10, kFadeTime = 0x12, kFade = 0x14,
    kRelease = 0x15, kReleaseTime = 0x16, kProgram = 0x18, kSample = 0x19, kTune = 0x1A, kLow = 0x1B, kHigh = 0x1C,
    kEnding = 0x1D, kLooping = 0x1E, kSample2 = 0x1F, kThreshold = 0x20, kEnding2 = 0x21, kLooping2 = 0x22,
    kLegato = 0x25, kOptions = 0x26, kMode = 0x27, kGlideOptions = 0x2A, kHasGlide = 0x37, kVibDelay = 0x38,
    kVibRise = 0x3A, kVibDepth = 0x3C, kVibUp = 0x3E, kVibDown = 0x40, kVibRate = 0x42,
    kHeld = 0x46, kGlideRate = 0x54, kGlideTime = 0x55, kPitches = 0x60,
};
// quatre dernières notes de l'instrument (note, voix), de la plus récente à la plus ancienne
constexpr uint32_t kNotes[4] = {0x5A, 0x5C, 0x5E, 0x44};

int s8(int v) { return static_cast<int8_t>(v); }
int s16(int v) { return static_cast<int16_t>(v); }

}  // namespace

// ---------------------------------------------------------------------------------------------- chargements

void SoundDriver::load(int arc, int entry, uint32_t dest) {
    char name[64];
    std::snprintf(name, sizeof name, "arc%02d/entry%03d.bin", arc, entry);
    std::ifstream f(dir_ / name, std::ios::binary);
    const std::vector<char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (dest < kRamSize) std::copy_n(d.begin(), std::min<size_t>(d.size(), kRamSize - dest), ram.begin() + dest);
}

void SoundDriver::load_request(int request, int entry, uint32_t dest) {
    const size_t i = static_cast<size_t>(request + 0x1E);
    if (i < map_.size()) load(map_[i], entry, dest);
}

void SoundDriver::boot(const std::filesystem::path& dir, const std::vector<uint8_t>& map, bool game) {
    *this = SoundDriver{};
    dir_ = dir;
    map_ = map;
    ram.assign(kRamSize, 0);
    load(0, 0, 0xB66C);                                  // bibliothèque du moteur : volumes de la puce
    load(2, 0, kDriver);
    load(3, 0, kInstruments);
    for (int k = 0; k < 3; ++k) load(18, k, std::array<uint32_t, 3>{0x501A4, 0x5C4F4, 0x68844}[k]);   // sons du titre

    // musique du titre ($192)
    heap = heap_base = kTitleHeap;
    load_budget = be32(0x36EC);
    heap_limit = be32(0x334E);
    load_request(0x13, 0, kEffectBank);
    init_tables();
    prepare(kEffectBank, kEffectLevels);
    play_bank(tracks[0], kEffectBank, kTitleList);
    if (!game) return;

    // entrée dans le jeu ($314 puis $220) : les sons viennent des archives 60 et 61, à la demande
    in_game = true;
    load_budget = 0x4F5880;
    load_request(0x17, 0, 0x7C70);
    for (int k = 0; k < 146; ++k) byte(0x7C70 + 12 * k) = 0xE4;
    for (int k = 0; k < 76; ++k) byte(0x8350 + 4 * k) = 0xE3;
    heap_limit = 0x73ADC;
    const uint32_t first = be32(0x8350 + 0xA8) & 0xFFFFFF;                 // banques 42 à 75 : gardées en mémoire
    for (int k = 42; k < 77; ++k) {
        byte(0x8350 + 4 * k) = 0;
        put32(0x8350 + 4 * k, be32(0x8350 + 4 * k) - first);
    }
    byte(0x8350 + 4 * 76) = 0xE3;
    load_request(0x1E, 0, 0x73AF0);
    tracks[0].done = true;
    heap = heap_base = kGameHeap;                        // les sons du titre laissent leur place
}

// $DB2, $E8C, $C58
void SoundDriver::init_tables() {
    silence();
    // fréquences des minuteries : diviseur (4 ou 10) et compte
    int fine = 0x1D5, coarse = 0x255;
    uint32_t a = kTimerTable;
    auto put = [&](int v) { byte(a++) = static_cast<uint8_t>(v >> 8); byte(a++) = static_cast<uint8_t>(v); };
    for (int row = 0; row < 38; ++row) {
        put(fine--);
        put(coarse); coarse -= 2;
        for (int k = 0; k < 4; ++k) put(fine--);
    }
    // programmes : pour chaque note, l'instrument qui la joue
    for (int p = 0; p < 16; ++p) {
        std::fill_n(ram.begin() + kPrograms + kProgramSize * p, 88, uint8_t{0xFF});
        std::fill_n(ram.begin() + kPrograms + kProgramSize * p + 88, 2, uint8_t{0});
    }
    for (int i = kInstrumentCount - 1; i >= 0; --i) {
        const uint32_t ins = kInstruments + 100 * i;
        if (!byte(ins + kProgram)) continue;
        const uint32_t map = kPrograms + kProgramSize * (byte(ins + kProgram) - 1);
        for (int n = byte(ins + kLow); n <= byte(ins + kHigh); ++n) byte(map + n) = static_cast<uint8_t>(i);
    }
    for (int c = 0; c < 16; ++c) programs[c] = kPrograms + kProgramSize * byte(kChannelPrograms + c);
    std::fill_n(ram.begin() + kMusicLevels, kLevelCount, uint8_t{0x80});
    // sortie : l'original écrit, pour chaque somme, un triplet de volumes qui approche le niveau voulu ; des niveaux
    // voisins partagent parfois le même triplet, donc le même son
    const uint32_t vol = be32(0xB774);
    level_of_.resize(1024);
    for (int s = 0; s < 1024; ++s) {
        const int want = std::clamp(s - 384, 0, 255);
        int l = 0;
        while (l < want && !(byte(vol + l) == byte(vol + want) && byte(vol + 256 + l) == byte(vol + 256 + want) &&
                             byte(vol + 512 + l) == byte(vol + 512 + want))) ++l;
        level_of_[s] = static_cast<uint8_t>(l);
    }
}

// $8F0 : partition n
void SoundDriver::load_bank(int n, uint32_t dest) {
    const uint32_t e = 0x8350 + 4 * n, at = be32(e);
    if (at & 0x80000000) load_request(256 - static_cast<int>(at >> 24), n, dest);
    else for (uint32_t k = 0, len = (be32(e + 4) & 0xFFFFFF) - at; k < len && len < 0x10000; ++k) byte(dest + k) = byte(0x73AF0 + at + k);
    if (be16(dest) == 0x434F) unpack(dest);              // "CO"
}

// $958 : partition compressée. En-tête de 8 mots (après « CO ») : nombre d'événements, de notes, puis positions des
// tables (structure, bits, notes, vélocités en quartets, réglages).
void SoundDriver::unpack(uint32_t bank) {
    const uint32_t h = bank + 2, body = h + 16;
    const uint32_t work = (heap + 3) & ~3u;
    uint32_t src = 0;
    bool low = false;                                    // quartet suivant : bas de l'octet
    // $B64 : valeur en quartets, additionnés tant qu'ils valent 15
    auto nibbles = [&] {
        uint32_t v = 0;
        for (;;) {
            const int q = low ? byte(src++) & 15 : byte(src) >> 4;
            low = !low;
            v += q;
            if (q != 15) return v;
        }
    };
    // durées d'attente : `0x80` = case libre
    uint32_t words = (be16(h + 10) - be16(h + 8)) & 0xFFFF;
    words = ((words + (words >> 1)) & 0xFFFF) >> 2;
    std::fill_n(ram.begin() + work, 4 * (words + 1), uint8_t{0x80});
    const uint32_t out = work + 4 * (words + 1);
    // notes : chacune, puis sa fin à la distance lue
    uint32_t w = work;
    src = body + be16(h + 8);
    for (uint32_t k = be16(h + 2); k-- > 0;) {
        int note;
        if (!low) note = byte(src++);
        else { note = (byte(src) << 4 | byte(src + 1) >> 4) & 0xFF; ++src; }
        byte(w++) = static_cast<uint8_t>(note);
        byte(w + nibbles()) = static_cast<uint8_t>(note & 0x7F);
        if (k) while (byte(w) != 0x80) ++w;
    }
    // squelette de la partition : fins de segments et changements de réglage
    std::fill_n(ram.begin() + out, 4 * (be16(h) + 1), uint8_t{0x80});
    src = body + be16(h + 4);
    for (int k = s16(((be16(h + 6) - be16(h + 4)) & 0xFFFF) >> 1) - 2; k >= 0; --k, src += 2) byte(out + be16(src)) = 0x7F;
    // (la boucle d'origine passe au moins une fois)
    const uint32_t last = out + be16(src - 2) + 1;
    byte(last) = byte(src++);
    const int chan = byte(src);
    const uint32_t size = last - out;
    src = body + be16(h + 12);
    uint32_t at = 0;
    for (int left = s16(be16(h + 14) - be16(h + 12)); left > 0;) {
        const uint8_t value = byte(src++);
        --left;
        int d;
        do { d = byte(src++); --left; at += d; } while (d == 0xFF);
        const uint32_t p = out + at;
        at += 2;
        byte(p) = static_cast<uint8_t>(chan | 0xE0);
        byte(p + 1) = value;
        if (byte(src++)) byte(p + 2 + (byte(p + 2) == 0x7F)) = 0x81;
        --left;
    }
    for (uint32_t k = 0; k < be16(h + 4); ++k) byte(out + k) = byte(body + k);
    // remplissage : notes et attentes dans les cases libres
    uint32_t bits = body + be16(h + 6), p = out + be16(h + 4);
    int bit = 7;
    w = work;
    src = body + be16(h + 10);
    low = false;
    auto wait = [&](bool keep) {                         // attente, par tranches de 126 tics
        uint32_t v = nibbles();
        for (; s16(v) >= 0x7E; v -= 0x7E) byte(p++) = 0x7E;
        byte(p) = static_cast<uint8_t>(v);
        if (keep) ++p;
    };
    auto next_free = [&] {
        for (; byte(p) != 0x80 && p < kRamSize; ++p)
            if (byte(p) == 0x81) wait(false);
    };
    for (uint32_t k = be16(h); k > 0; --k) {
        next_free();
        const bool off = byte(bits) >> bit & 1;
        byte(p++) = static_cast<uint8_t>(chan | 0x80 | (off ? 0 : 0x10));
        byte(p++) = byte(w++);
        --bit;
        if (byte(bits) >> bit & 1) { next_free(); wait(true); }
        if (--bit <= 0) { bit = 7; ++bits; }
    }
    for (uint32_t k = 0; k <= size; ++k) byte(bank + k) = byte(out + k);
}

// $B98, $BB0 : relève les sons dont une banque a besoin, puis décode ceux qui manquent
void SoundDriver::prepare(uint32_t p, uint32_t levels) {
    if (levels == kEffectLevels) std::fill_n(ram.begin() + levels, kLevelCount, uint8_t{0x80});
    p += byte(p) + 1;
    uint32_t extra = p;                                  // volumes particuliers : (son, écart)
    p += (2 * byte(p) & 0xFF) + 1;
    const auto level = static_cast<uint8_t>(byte(p++) + bank_level);
    bank_level = 0;
    loops_left_ = s8(byte(p++));
    uint32_t list = kSegmentList;
    do {
        put32(list, p);
        list += 4;
        scan_segment(p, levels, level);
    } while (--loops_left_ > 0);
    end_repeats_ = s8(byte(p));
    put32(list, 0);

    for (int n = byte(extra++); n > 0; --n) {
        const int s = byte(extra++), d = byte(extra++);
        if (byte(levels + s) == 0x80) continue;
        byte(levels + s) += static_cast<uint8_t>(d);
        if (s >= 0x39 && s <= 0x47) byte(levels + s + 1) += static_cast<uint8_t>(d);
    }
    for (int s = 0; s < kLevelCount; ++s) {
        // déjà décodé pour la banque du dessous (bruitage par-dessus la musique)
        if (byte(levels + s) == 0x80 || byte(levels - kLevelCount + s) != 0x80) continue;
        decode_sample(s);
        if (byte(levels + s)) set_sample_level(s8(byte(levels + s)), s);
    }
}

// $F44 : un segment de partition, jusqu'à sa fin (0x7F)
void SoundDriver::scan_segment(uint32_t& p, uint32_t levels, uint8_t level) {
    while (p < kRamSize) {
        const int ev = byte(p++);
        if (ev == 0x7F) return;
        if (!(ev & 0x80)) continue;
        const int c = ev & 15;
        switch (ev & 0xF0) {
        case 0x80: case 0xB0: case 0xE0: ++p; break;
        case 0xC0: programs[c] = kPrograms + kProgramSize * byte(p++); break;
        case 0x90: {
            const int note = byte(p++);
            const uint32_t ins = kInstruments + 100 * byte(programs[c] + (note & 0x7F));
            int s = byte(ins + kSample);
            if (byte(ins + kThreshold)) {
                if (byte(ins + kEnding) == 4) byte(levels + s + 1) = level;
                else if (!(note & 0x80)) s = byte(ins + kSample2);
            }
            byte(levels + s) = level;
            break;
        }
        default: break;
        }
    }
}

// $102C : son n, décodé à la suite du tas. Résultat dans la table (16 octets) : début du son et de ses 2e et 3e
// segments, fin ; l'octet fort du 2e mot long est la hauteur propre du son.
void SoundDriver::decode_sample(int n) {
    const uint32_t desc = (in_game ? 0x7C70 : 0xA778) + 12 * n, out = kSampleTable + 16 * n;
    const uint32_t len[3] = {be16(desc + 6), be16(desc + 8), be16(desc + 10)};
    const uint32_t total = len[0] + len[1] + len[2] + 6;
    const uint32_t saved = heap;
    if (in_game && (heap & 0xFFFF) + total > 0xFFFF) heap = (heap & ~0xFFFFu) + 0x10000;   // ne chevauche pas 64 Ko
    const int type = s8(byte(desc + 5));
    const uint32_t end = heap + total;
    uint32_t src = (in_game ? 0 : 0x501A4) + be32(desc);
    bool fits = !in_game || end < heap_limit;
    if (in_game && fits && byte(desc)) {
        // son compressé, lu plus loin dans le tas : de quoi le décoder vers le début sans le rattraper
        const uint32_t packed = type == -1 ? total : type == -2 ? total - total / 4 : total / 2;
        fits = heap + (type < 0 ? 2 * packed : total) + 0x190 <= heap_limit;
        src = heap + 0x190 + packed;
    }
    if (!fits) {                                         // plus de place : silence
        for (int k = 0; k < 4; ++k) put32(out + 4 * k, kSilence + 4 * k);
        byte(out + 4) = 2;
        heap = saved;
        return;
    }
    put32(out, heap);
    put32(out + 4, heap + len[0] + 2);
    put32(out + 8, heap + len[0] + len[1] + 4);
    put32(out + 12, end);
    if (in_game && byte(desc)) load_request(256 - byte(desc), n, src);
    byte(out + 4) = byte(desc + 4);

    if (type == -1) {                                    // octets bruts
        for (uint32_t k = 0; k < total; ++k) byte(heap++) = byte(src++);
    } else if (type == -2) {                             // 6 bits
        for (uint32_t k = 0; k < total; ++k) {
            const int b0 = byte(src), b1 = byte(src + 1);
            switch (k & 3) {
            case 0: byte(heap++) = b0 & 0xFC; break;
            case 1: byte(heap++) = static_cast<uint8_t>(b0 << 6 | (b1 >> 2 & 0xFC)); ++src; break;
            case 2: byte(heap++) = static_cast<uint8_t>(b0 << 4 | (b1 >> 4 & 0xFC)); ++src; break;
            default: byte(heap++) = static_cast<uint8_t>(b0 << 2); ++src; break;
            }
        }
    } else {                                             // écarts sur 4 bits
        const uint32_t deltas = kDeltas + 32 * type;
        uint32_t v = 0x80;
        bool low = false;
        for (const uint32_t l : len) {
            for (uint32_t k = 0; k < l; ++k) {
                const int q = low ? byte(src++) & 15 : byte(src) >> 4;
                low = !low;
                v += be16(deltas + 2 * q);
                byte(heap++) = static_cast<uint8_t>(v);
            }
            byte(heap++) = 0;                            // fin de segment
            byte(heap++) = 0;
        }
    }
}

// $578 : volume d'un son décodé (-9 à +3), par décalages
void SoundDriver::set_sample_level(int level, int n) {
    const int k = std::clamp(level + 9, 0, 12);
    const int big = byte(kLevelShifts + 4 * k), small = byte(kLevelShifts + 4 * k + 2);
    const bool subtract = byte(kLevelShifts + 4 * k + 1) != 0;
    for (int seg = 0; seg < 3; ++seg) {
        const uint32_t a = be32(kSampleTable + 16 * n + 4 * seg) & 0xFFFFFF;
        const uint32_t b = be32(kSampleTable + 16 * n + 4 * seg + 4) & 0xFFFFFF;
        for (uint32_t p = a; p + 2 < b; ++p) {
            const int x = s8(byte(p) ^ 0x80);
            const int y = (x >> big) + (subtract ? -(x >> small) : (x >> small)) + 0x80;
            byte(p) = static_cast<uint8_t>(k > 9 ? std::clamp(y, 1, 255) : y);
        }
    }
}

// $886 : lance la banque préparée sur une piste ; son en-tête donne l'ordre des segments et le point de reprise
void SoundDriver::play_bank(Track& t, uint32_t bank, uint32_t list) {
    uint32_t p = list;
    const int n = byte(bank++);
    if (n == 0) {
        put32(p, be32(kSegmentList));
        p += 4;
        t.loop = list;
        t.next = p;
    } else {
        for (int k = 1; k < n; ++k, p += 4) put32(p, be32(kSegmentList + byte(bank++)));
        t.loop = list + byte(bank);
        t.next = list + 4;
    }
    put32(p, 0);
    t.pos = be32(list);
    t.repeats = static_cast<int16_t>(end_repeats_ < 0 ? 999 : end_repeats_);
    t.wait = 0;
    t.done = false;
}

// ---------------------------------------------------------------------------------------------- appels du jeu

bool SoundDriver::call(unsigned vector, uint32_t d0) {
    auto restart = [&](Track& t, int repeats) {
        t.repeats = static_cast<int16_t>(repeats);
        t.pos = be32(t.loop);
        t.wait = 0;
        t.done = false;
    };
    switch (vector) {
    case 0x138: {                                        // déclenche une piste d'ambiance, si elle est finie
        const int k = static_cast<int>(d0);
        if (k > 6) {                                     // passe à la fin de la piste sans fin
            if (tracks[3].done) break;
            restart(tracks[4], 1);
            tracks[3].done = true;
            tracks[3].wait = 0;
        } else if (Track& t = tracks[k == 6 ? 3 : 3 + k]; t.done) {
            restart(t, k == 6 ? 9999 : 1);
            ++ambience_active;
        }
        break;
    }
    case 0x13C: load_budget = (d0 & 0xFFFF) * 80000; break;   // part du processeur accordée au son
    case 0x144:                                          // banque n par-dessus la musique, si rien d'autre ne joue
        if (!tracks[0].done || !tracks[2].done) break;
        if (!tracks[8].done) return false;
        heap = heap_base;
        load_bank(static_cast<int>(d0), kEffectBank);
        prepare(kEffectBank, kEffectLevels);
        play_bank(tracks[2], kEffectBank, kEffectList);
        break;
    case 0x148:                                          // banque n à la place de la musique
        if (!tracks[8].done) return false;
        if (!tracks[0].done || !tracks[2].done) call(0x17E, 0);
        heap = heap_base;
        load_bank(static_cast<int>(d0), kEffectBank);
        prepare(kEffectBank, kEffectLevels);
        play_bank(tracks[0], kEffectBank, kTitleList);
        break;
    case 0x14C: {                                        // bruitage du son 131 (sur le tas, sans le garder)
        decode_sample(0x83);
        if (const int level = s8(bank_level & 0xFF)) { bank_level = 0; set_sample_level(level, 0x83); }
        Track& t = tracks[8];
        t.repeats = 1;
        t.loop = t.next = kExtraLists;
        t.pos = kExtraScore;
        t.wait = 0;
        t.done = false;
        ++ambience_active;
        break;
    }
    case 0x154:                                          // son 144, gardé
        decode_sample(0x90);
        heap_base = heap;
        set_sample_level(-2, 0x90);
        break;
    case 0x158: {                                        // séquence d'ambiance : une piste par segment, en attente
        prepare(d0, kEffectLevels);
        heap_base = heap;
        uint32_t list = kAmbienceList;
        for (int k = 0; k < 7 && be32(kSegmentList + 4 * k); ++k, list += 8) {
            Track& t = tracks[3 + k];
            t.pos = be32(kSegmentList + 4 * k);
            t.loop = list;
            t.next = list + 4;
            put32(list, t.pos);
            put32(list + 4, 0);
            t.done = true;
            t.wait = 0;
        }
        break;
    }
    case 0x15C:                                          // banque de musiques du lieu
        load_bank(static_cast<int>(d0), kMusicBank);
        if (!bank_level) bank_level = 2;
        prepare(kMusicBank, kMusicLevels);
        heap_base = heap;
        for (int k = 0; const uint32_t seg = be32(kSegmentList + 4 * k); ++k) {
            put32(kMusicList + 8 * k, seg);
            put32(kMusicList + 8 * k + 4, 0);
        }
        break;
    case 0x164: {                                        // séquence k de cette banque
        Track& t = tracks[1];
        t.loop = kMusicList + 8 * d0;
        t.next = t.loop + 4;
        restart(t, 999);
        break;
    }
    case 0x17E:                                          // coupe jingle et bruitage
        tracks[0].done = tracks[2].done = true;
        silence();
        break;
    default: break;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------- partition

// $2AE0
void SoundDriver::silence() {
    for (int i = 0; i < kInstrumentCount; ++i) {
        const uint32_t ins = kInstruments + 100 * i;
        for (uint32_t k = 0; k < 12; ++k) byte(ins + 0x58 + k) = 0;
        for (uint32_t k = 0; k < 4; ++k) byte(ins + 0x44 + k) = 0;
    }
    for (int k = 0; k < kVoices; ++k) {
        slots[k] = Slot{0, 0, static_cast<uint8_t>(3 - k), 0};
        previous[k] = -1;
        ended[k] = 0;
        voices[k] = Voice{};
        players[k].next = -1;
        players[k].pending = -1;
    }
    leader = -1;
    native_mask = 0;
}

// $1348
void SoundDriver::tick() {
    delayed_.clear();
    for (int v = 0; v < kVoices; ++v) {
        wanted[v] = -1;
        pending[v] = ended[v];
        if (ended[v]) voice_finished(v);
        ended[v] = 0;
    }
    // pistes : le titre et les jingles remplacent la musique et les bruitages longs
    ambience_new = ambience_active;
    if (!tracks[0].done) run_track(tracks[0]);
    else {
        if (!tracks[1].done) run_track(tracks[1]);
        if (!tracks[2].done) run_track(tracks[2]);
    }
    slot_priority = -1;                                  // les ambiances gardent leurs voix
    for (int k = 3; ambience_new > 0 && k < kTracks; ++k) {
        if (tracks[k].done) continue;
        if (run_track(tracks[k])) --ambience_active;
        --ambience_new;
    }
    slot_priority = 0;
    for (int v = 0; v < kVoices; ++v)
        if (voices[v].on) modulate(v);
    share_voices();
}

// $1CC6 : événements d'une piste jusqu'à la prochaine attente ; vrai si la piste se termine
bool SoundDriver::run_track(Track& t) {
    if (t.wait) { --t.wait; return false; }
    for (;;) {
        const int ev = byte(t.pos++);
        if (ev & 0x80) {
            channel = ev & 15;
            switch (ev & 0xF0) {
            case 0x80: note_off(byte(t.pos++)); break;
            case 0x90: note_on(byte(t.pos++)); break;
            case 0xC0: programs[channel] = kPrograms + kProgramSize * byte(t.pos++); break;
            case 0xB0: byte(programs[channel] + 89) = byte(t.pos); ++t.pos; break;
            case 0xE0: byte(programs[channel] + 88) = byte(t.pos); ++t.pos; break;   // hauteur du programme
            default: break;
            }
        } else if (ev != 0x7F) {
            t.wait = static_cast<uint8_t>(ev);
            return false;
        } else {                                         // fin de segment
            while (!(t.pos = be32(t.next))) {
                if (--t.repeats <= 0) { t.done = true; return true; }
                t.next = t.loop;
            }
            t.next += 4;
        }
    }
}

// $1AAC, $22CA
void SoundDriver::note_on(uint8_t note) {
    const int i = byte(programs[channel] + (note & 0x7F));
    if (i == 0xFF) return;
    const uint32_t ins = kInstruments + 100 * i;
    if (byte(ins + kThreshold)) {                        // deux sons selon la force : bit 7 de la note
        velocity = note & 0x80 ? 0x7E : 0;
        note &= 0x7F;
    }
    ++byte(ins + kHeld);

    legato_ = false;                                     // l'instrument joue-t-il encore une note tenue ?
    for (const Slot& s : slots) {
        if (!s.note || s.state > 0) break;
        if (s.instrument == i) { legato_ = true; legato_voice_ = s.voice; break; }
    }
    // mode 1 ou 2 : l'instrument ne joue que 2 notes ou une seule, et reprend la voix de la plus ancienne
    const int mode = byte(ins + kMode);
    const uint32_t oldest = ins + kNotes[mode == 1 ? 1 : 0];
    if (mode >= 1 && byte(oldest)) {
        const int v = byte(oldest + 1);
        reuse(ins, note, v);
        byte(oldest) = byte(oldest + 1) = 0;
        start(ins, note, v);
    } else {
        allocate(ins, note);
    }
}

// $2208 : prend la voix la plus ancienne parmi les libres, puis les non prioritaires
void SoundDriver::allocate(uint32_t ins, uint8_t note) {
    if (slots[3].note) {
        int k = 3;
        while (k >= 0 && slots[k].state < 0) --k;
        if (k >= 0) std::swap(slots[3], slots[k]);
        else if (!slot_priority) return;
        // la note chassée quitte la liste de son instrument
        const uint32_t old = kInstruments + 100 * slots[3].instrument;
        int h = 0;
        while (h < 3 && byte(old + kNotes[h] + 1) != slots[3].voice) ++h;
        for (; h < 3; ++h)
            for (int b = 0; b < 2; ++b) byte(old + kNotes[h] + b) = byte(old + kNotes[h + 1] + b);
        byte(old + kNotes[3]) = byte(old + kNotes[3] + 1) = 0;
    }
    const int v = slots[3].voice;
    std::rotate(slots, slots + 3, slots + 4);
    slots[0] = Slot{note, static_cast<uint8_t>((ins - kInstruments) / 100), static_cast<uint8_t>(v), slot_priority};
    start(ins, note, v);
}

// $234E
void SoundDriver::reuse(uint32_t ins, uint8_t note, int v) {
    int k = 0;
    while (k < 3 && slots[k].voice != v) ++k;
    std::rotate(slots, slots + k, slots + k + 1);
    slots[0] = Slot{note, static_cast<uint8_t>((ins - kInstruments) / 100), static_cast<uint8_t>(v), slot_priority};
}

// Pente d'une enveloppe : `delta` demi-pas en `duration` tics. Le reste de la division est appliqué d'emblée.
void SoundDriver::slope(Voice& v, int delta, uint32_t duration, bool first) {
    v.env_step = static_cast<int8_t>(delta > 0 ? 1 : delta < 0 ? -1 : 0);
    const int d = s16(delta < 0 ? -delta : delta);
    if (delta == 0) {
        v.env_period = v.env_count = static_cast<uint16_t>(duration);
    } else if (d <= s16(duration)) {
        v.env_period = v.env_count = static_cast<uint16_t>(duration / (d & 0xFFFF));
    } else {
        v.env_period = v.env_count = 1;
        if (duration == 0) {
            v.env = static_cast<int8_t>(v.env_target);
            v.env_step = 0;
        } else {
            const int q = d / static_cast<int>(duration), r = d % static_cast<int>(duration);
            const bool down = v.env_step < 0;
            v.env_step = static_cast<int8_t>(down ? -q : q);
            v.env = static_cast<int8_t>(first ? r : down ? v.env - r : v.env + r);   // (à l'attaque : sans signe)
        }
    }
}

// $24FC : la voix v commence une note
void SoundDriver::start(uint32_t ins, uint8_t note, int n) {
    byte(ins + kVelocity + n) = velocity;
    Voice& v = voices[n];
    const Voice from = voices[legato_voice_];
    v.on = true;
    v.instrument = ins;
    v.note = note;
    v.pitch = static_cast<uint8_t>(note << 1);

    if (!(byte(ins + kOptions) & 0x02)) {
        v.env_state = 0;
    } else if ((byte(ins + kLegato) & 0x02) && legato_) {
        v.env_state = from.env_state; v.env = from.env; v.env_period = from.env_period; v.env_count = from.env_count;
        v.env_step = from.env_step; v.env_target = from.env_target;
    } else {
        v.env_state = 4;
        v.env = 0;
        const int delta = s8(byte(ins + kAttack)) * 2;
        v.env_target = static_cast<uint8_t>(delta);
        slope(v, delta, be16(ins + kAttackTime), true);
    }
    if (!(byte(ins + kOptions) & 0x10)) {
        v.vib_state = 0;
    } else if ((byte(ins + kLegato) & 0x10) && legato_) {
        v.vib_state = from.vib_state; v.vib_count = from.vib_count; v.vib_rise = from.vib_rise; v.vib = from.vib;
        v.vib_hold = from.vib_hold; v.vib_depth = from.vib_depth; v.vib_step = from.vib_step; v.vib_turn = from.vib_turn;
    } else {
        v.vib_count = static_cast<int16_t>(be16(ins + kVibDelay));
        v.vib_state = 4;
    }
    // glissé depuis une note précédente
    v.glide = false;
    if (byte(ins + kHasGlide) && (byte(ins + kGlideOptions) & (s8(byte(ins + kHeld)) > 1 ? 0x40 : 0x20))) {
        v.glide_count = byte(ins + kGlideRate);
        const int mode = byte(ins + kMode);
        int from_pitch = byte(ins + kPitches + (mode == 0 ? 3 : mode == 1 ? 1 : 0));
        if (!from_pitch) from_pitch = std::max(0, s8(v.pitch) - 12);
        const int gap = v.pitch - from_pitch, time = byte(ins + kGlideTime);
        v.glide_offset = static_cast<int16_t>(std::abs(gap));
        v.glide_step = static_cast<int16_t>(gap ? time : 0);
        if (gap && time && std::abs(gap) / time) {
            v.glide = true;
            v.glide_offset = static_cast<int16_t>(std::abs(gap) - std::abs(gap) % time);
            if (gap > 0) v.glide_offset = static_cast<int16_t>(-v.glide_offset);
            else v.glide_step = static_cast<int16_t>(-time);
        }
    }
    v.note_index = v.detune = 0;
    for (int k = 3; k > 0; --k) {
        byte(ins + kPitches + k) = byte(ins + kPitches + k - 1);
        for (int b = 0; b < 2; ++b) byte(ins + kNotes[k] + b) = byte(ins + kNotes[k - 1] + b);
    }
    byte(ins + kPitches) = v.pitch;
    byte(ins + kNotes[0]) = note;
    byte(ins + kNotes[0] + 1) = static_cast<uint8_t>(n);
    pending[n] = 3;
}

// $2760
void SoundDriver::note_off(uint8_t note) {
    const int i = byte(programs[channel] + note);
    if (i == 0xFF) return;
    const uint32_t ins = kInstruments + 100 * i;
    --byte(ins + kHeld);
    for (const uint32_t h : kNotes)
        if (byte(ins + h) == note) release(ins, byte(ins + h + 1));
}

// $28C4 : fin de la tenue ; le son finit sa boucle, saute à son dernier segment ou s'arrête selon l'instrument
void SoundDriver::release(uint32_t ins, int n) {
    n &= 3;
    int k = 0;
    while (k < 3 && slots[k].voice != n) ++k;
    if (k < 3) {                                         // passe derrière les voix encore tenues
        slots[k].state = 1;
        for (; k < 3 && (slots[k + 1].note || slots[k + 1].instrument) && slots[k + 1].state <= 0; ++k)
            std::swap(slots[k], slots[k + 1]);
    }
    Voice& v = voices[n];
    if (v.env_state) {
        v.env_state = 20;
        const int delta = s8(byte(ins + kRelease)) * 2;
        v.env_target = static_cast<uint8_t>(v.env + delta);
        slope(v, delta, be16(ins + kReleaseTime), false);
    }
    uint32_t* queue = players[n].queue;
    auto segment = [&](int sample, int seg) { return be32(kSampleTable + 16 * sample + 4 * seg) & 0xFFFFFF; };
    int sample = byte(ins + kSample);
    int ending = s8(byte(ins + kEnding)), looping = byte(ins + kLooping);
    if (ending == 4) {                                   // le son suivant est la fin de celui-ci
        if (!queue[0]) return;
        if (queue[0] >= segment(sample, 2)) {
            queue[0] = segment(sample + 1, 2);
        } else {
            queue[0] = segment(sample + 1, 1);
            queue[1] = segment(sample + 1, 2);
        }
        return;
    }
    if (s8(byte(ins + kVelocity + n)) < s8(byte(ins + kThreshold))) {
        sample = byte(ins + kSample2);
        ending = s8(byte(ins + kEnding2));
        looping = byte(ins + kLooping2);
    }
    if (ending < 1) return;
    if (ending > 1) { queue[0] = 0; return; }
    const int seg = s8(byte(kReleaseSegments + 2 * looping));
    if (seg >= 0) *queue++ = segment(sample, seg);
    *queue = 0;
}

// $1E5A : le son de la voix est terminé
void SoundDriver::voice_finished(int n) {
    Voice& v = voices[n];
    v.on = false;
    const uint32_t ins = v.instrument;
    int h = 3;
    while (h > 0 && !(byte(ins + kNotes[h]) == v.note && byte(ins + kNotes[h] + 1) == n)) --h;
    for (; h < 3; ++h)
        for (int b = 0; b < 2; ++b) byte(ins + kNotes[h] + b) = byte(ins + kNotes[h + 1] + b);
    byte(ins + kNotes[3]) = byte(ins + kNotes[3] + 1) = 0;
    int k = 3;
    while (k > 0 && slots[k].voice != n) --k;
    std::rotate(slots + k, slots + k + 1, slots + 4);
    slots[3] = Slot{0, 0, static_cast<uint8_t>(n), 0};
}

// $1D58 : hauteur de la voix pour ce tic
void SoundDriver::modulate(int n) {
    Voice& v = voices[n];
    v.cur_pitch = v.pitch;
    v.detune = 0;
    envelope(v);
    vibrato(v);
    if (v.glide) {
        v.cur_pitch = static_cast<int16_t>(v.cur_pitch + v.glide_offset);
        if (s8(--v.glide_count) <= 0) {
            v.glide_count = byte(v.instrument + kGlideRate);
            v.glide_offset = static_cast<int16_t>(v.glide_offset + v.glide_step);
            if (!v.glide_offset) v.glide = false;
        }
    }
    to_frequency(n);
}

// $1EBC, $1FA4, $206A, $1F96, $20A0
void SoundDriver::envelope(Voice& v) {
    if (!v.env_state) return;
    v.cur_pitch = static_cast<int16_t>(v.cur_pitch + v.env);
    if (v.env_state == 16 || --v.env_count) return;
    v.env_count = v.env_period;
    v.env = static_cast<int8_t>(v.env + v.env_step);
    if (static_cast<uint8_t>(v.env) != v.env_target) return;
    if (v.env_state >= 12) { v.env_state = 16; return; }
    const bool decay = v.env_state == 4;
    v.env_state += 4;
    const int delta = s8(byte(v.instrument + (decay ? kDecay : kFade))) * 2;
    v.env_target = static_cast<uint8_t>(v.env + delta);
    slope(v, delta, be16(v.instrument + (decay ? kDecayTime : kFadeTime)), false);
}

// $20D6, $213E, $2168
void SoundDriver::vibrato(Voice& v) {
    const uint32_t ins = v.instrument;
    if (!v.vib_state) return;
    if (v.vib_state == 4) {
        if (--v.vib_count > 0) return;
        v.vib_count = static_cast<int16_t>(be16(ins + kVibDown));
        v.vib_hold = static_cast<int8_t>(byte(ins + kVibRate));
        v.vib_step = -1;
        v.vib_rise = byte(ins + kVibRise);
        if (v.vib_rise) {                                // l'amplitude augmente peu à peu
            v.vib_state = 8;
            v.vib_depth = 1;
            v.vib = 1;
            v.vib_turn = 0;
        } else {
            v.vib_state = 12;
            v.vib_depth = byte(ins + kVibDepth);
            const int half = v.vib_depth >> 1;
            v.vib = static_cast<int8_t>(half + (v.vib_depth & 1));
            v.vib_turn = static_cast<int8_t>(-half);
        }
        return;
    }
    if (v.vib_state == 8) {
        const int left = v.vib_rise - 1;
        v.vib_rise = static_cast<uint8_t>(left);
        if (left <= 0) {
            v.vib_rise = byte(ins + kVibRise);
            if (++v.vib_depth == byte(ins + kVibDepth)) v.vib_state = 12;
        }
    }
    v.detune = v.vib;
    if (--v.vib_count > 0) {
        if (--v.vib_hold > 0) return;
        v.vib_hold = static_cast<int8_t>(byte(ins + kVibRate));
        if (v.vib != v.vib_turn) v.vib = static_cast<int8_t>(v.vib + v.vib_step);
        return;
    }
    const int half = v.vib_depth >> 1, odd = v.vib_depth & 1;
    v.vib_step = static_cast<int8_t>(-v.vib_step);
    if (v.vib_step > 0) {
        v.vib_count = static_cast<int16_t>(be16(ins + kVibUp));
        v.vib = static_cast<int8_t>(-half);
        v.vib_turn = static_cast<int8_t>(half + odd);
    } else {
        v.vib_count = static_cast<int16_t>(be16(ins + kVibDown));
        v.vib = static_cast<int8_t>(half + odd);
        v.vib_turn = static_cast<int8_t>(-half);
    }
}

// $1D9C
void SoundDriver::to_frequency(int n) {
    Voice& v = voices[n];
    const uint32_t ins = v.instrument;
    if (byte(ins + kLegato) & 0x40)
        v.cur_pitch = static_cast<int16_t>(v.cur_pitch + s8(byte(kPrograms + kProgramSize * (byte(ins + kProgram) - 1) + 88)));
    const bool second = s8(byte(ins + kThreshold)) > s8(byte(ins + kVelocity + n));
    const int sample = byte(ins + (second ? kSample2 : kSample));
    v.note_index = static_cast<int16_t>(
        std::clamp(v.cur_pitch - 2 * byte(ins + kTune) + byte(kSampleTable + 16 * sample + 4), 0, 0x48));
    wanted[n] = static_cast<int16_t>(std::clamp(byte(kPitchCurve + v.note_index) + v.detune, 0, 0xE1));
}

// ---------------------------------------------------------------------------------------------- voix

// Charge du processeur si `fastest` mène : l'original la borne ($36EC), et ce choix s'entend
bool SoundDriver::within_budget(int fastest) {
    uint32_t load_sum = 0;
    for (int v = 0; v < kVoices; ++v) {
        if (wanted[v] < 0) continue;
        const uint32_t e = kTimerTable + 2 * wanted[v];
        const uint32_t cycles = byte(kPrescaleCost + byte(e)) * byte(e + 1);
        load_sum += 0x271000 / cycles * (v == fastest ? be16(kAlignedLoad + 2 * v) : 0x70);
    }
    return load_sum <= load_budget;
}

// $14CE : choisit la meneuse, allège au besoin, puis applique notes et fréquences
void SoundDriver::share_voices() {
    std::fill_n(halved, kVoices, uint8_t{0});
    int fastest;
    for (;;) {
        fastest = 0;
        for (int v = 1; v < kVoices; ++v)
            if (wanted[v] > wanted[fastest] || (wanted[v] == wanted[fastest] && v == leader)) fastest = v;
        if (wanted[fastest] < 0) {                       // plus aucune voix
            if (leader >= 0) stop_player(leader);
            leader = -1;
            std::fill_n(previous, kVoices, int16_t{-1});
            return;
        }
        if (within_budget(fastest)) break;
        if (halved[fastest]) {                           // déjà allégée : tout s'arrête
            for (int v = 0; v < kVoices; ++v) { stop_player(v); voices[v].on = false; previous[v] = -1; ended[v] = 0; }
            leader = -1;
            return;
        }
        halved[fastest] = 1;                             // une octave plus bas, en lisant un octet sur deux
        const Voice& v = voices[fastest];
        wanted[fastest] = static_cast<int16_t>(
            std::clamp(byte(kPitchCurve + std::clamp(v.note_index - 0x18, 0, 0x48)) + v.detune, 0, 0xE1));
    }

    const int old = leader;
    bool handled[kVoices] = {};
    handled[fastest] = true;
    if (fastest == old) {
        if (pending[fastest] == 3) start_note(fastest, true);
        else change_frequency(fastest);
    } else if (old < 0) {
        start_note(fastest, true);
    } else {
        stop_player(old);
        if (pending[fastest] == 3) {
            start_note(fastest, true);
        } else {                                         // la voix devient meneuse à sa prochaine échéance
            players[fastest].mode = Player::kLeader;
            players[fastest].step = 1 + halved[fastest];
            players[fastest].pending = wanted[fastest];
        }
        handled[old] = true;
        if (pending[old] == 3) {
            start_note(old, false);
        } else if (pending[old] < 2) {                   // l'ancienne meneuse continue comme les autres
            players[old].mode = Player::kFollower;
            players[old].step = 1 + halved[old];
            start_timer(old, wanted[old]);
        }
    }
    leader = fastest;
    for (int v = kVoices - 1; v >= 0; --v) {
        if (handled[v] || wanted[v] < 0) continue;
        if (pending[v] == 3) start_note(v, false);
        else change_frequency(v);
    }
    std::copy_n(wanted, kVoices, previous);

    // départs à 9600 Hz : chacun attend que la voix de référence change d'octet ($1760)
    constexpr double kHandover = 690.0 / 8010613.0;      // interruption de cette voix, puis boucle d'attente
    double t = now;
    for (const Delayed& d : delayed_) {
        if (native_mask) {
            int ref = 3;
            while (!(native_mask >> ref & 1)) --ref;
            const Player& p = players[ref];
            if (p.next >= 0 && p.period > 0) {
                double next = p.next;
                while (next <= t) next += p.period;
                t = next + kHandover;
            }
        }
        players[d.voice].period = timer_period(d.freq);
        players[d.voice].next = t + players[d.voice].period;
        native_mask |= 1 << d.voice;
    }
}

double SoundDriver::timer_period(int freq) const {
    constexpr int kPrescale[8] = {0, 4, 10, 16, 50, 64, 100, 200};
    const uint32_t e = kTimerTable + 2 * freq;
    return kPrescale[ram[e] & 7] * ram[e + 1] / 2457600.0;
}

// $3238…
void SoundDriver::stop_player(int v) {
    players[v].next = -1;
    players[v].pending = -1;
    players[v].value = 0x80;
    native_mask &= ~(1 << v);
}

void SoundDriver::start_timer(int v, int freq) {
    players[v].pending = -1;
    if (freq == kNativeFreq) {
        if (native_mask) { players[v].next = -1; delayed_.push_back({v, freq}); return; }
        native_mask |= 1 << v;
    }
    players[v].period = timer_period(freq);
    players[v].next = now + players[v].period;
}

// $1838 : segments du son à lire, puis départ
void SoundDriver::start_note(int n, bool lead) {
    const uint32_t ins = voices[n].instrument;
    Player& p = players[n];
    stop_player(n);
    ended[n] = 0;
    const bool second = s8(byte(ins + kThreshold)) > s8(byte(ins + kVelocity + n));
    const uint32_t segs = kSampleTable + 16 * byte(ins + (second ? kSample2 : kSample));
    const uint32_t order = kSegments + 8 * byte(ins + (second ? kLooping2 : kLooping)) +
                           4 * (byte(ins + (second ? kEnding2 : kEnding)) & 1);
    auto segment = [&](int k) { return be32(segs + 4 * byte(order + k)) & 0xFFFFFF; };
    p.pos = segment(0);
    for (int k = 0; k < 3; ++k) {
        if (byte(order + 1 + k) & 0x80) { p.queue[k] = 0; break; }
        p.queue[k] = segment(1 + k);
    }
    p.mode = lead ? Player::kLeader : Player::kFollower;
    p.step = 1 + halved[n];
    start_timer(n, wanted[n]);
}

// $1928 : la minuterie prend la nouvelle fréquence à sa prochaine échéance
void SoundDriver::change_frequency(int v) {
    if (wanted[v] == previous[v]) return;
    players[v].step = 1 + halved[v];
    players[v].pending = wanted[v];
}

double SoundDriver::next_player_event() const {
    double t = -1;
    for (const Player& p : players)
        if (p.next >= 0 && (t < 0 || p.next < t)) t = p.next;
    return t;
}

// $394A, $3BEA, $3AB0… : l'interruption d'une minuterie
bool SoundDriver::run_player_event() {
    int n = -1;
    for (int k = 0; k < kVoices; ++k)
        if (players[k].next >= 0 && (n < 0 || players[k].next < players[n].next)) n = k;
    if (n < 0) return false;
    Player& p = players[n];
    now = p.next;
    if (p.pending >= 0) { p.period = timer_period(p.pending); p.pending = -1; }
    p.next += p.period;

    int own = 0x80;
    if (p.mode != Player::kLeaderEnded) {
        while (!(own = byte(p.pos))) {                   // octet nul : segment suivant
            p.pos = p.queue[0];
            if (!p.pos) {
                p.value = 0x80;
                native_mask &= ~(1 << n);
                if (p.mode == Player::kFollower) { p.next = -1; ended[n] = 1; }
                else { p.mode = Player::kLeaderEnded; ended[n] = 2; }   // bat encore la mesure pour les autres
                return false;
            }
            if (n == 2 && p.mode == Player::kLeader) ++p.pos;           // (particularité de cette voix : $3B2A)
            p.queue[0] = p.queue[1];
            p.queue[1] = p.queue[2];
        }
        p.pos += p.step;
    }
    if (p.mode == Player::kFollower) { p.value = static_cast<uint8_t>(own); return false; }
    int sum = own;
    for (int k = 0; k < kVoices; ++k)
        if (k != n) sum += players[k].value;
    if (sum < static_cast<int>(level_of_.size())) level_ = level_of_[sum];
    return true;
}

}  // namespace maupiti
