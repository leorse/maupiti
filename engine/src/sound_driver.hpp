// Pilote son de la version Atari, réécrit en C++ d'après le code 68000 de l'archive 2 (docs/architecture.md §12) :
// partition (10 pistes), instruments, enveloppes, partage de 4 voix d'échantillons entre les notes, et lecture
// des échantillons au rythme des 4 minuteries du MFP. Aucun code d'origine n'est exécuté : l'archive 2 ne sert
// que pour ses tables, les autres pour les partitions, les instruments et les sons numérisés.
//
// Les données restent aux adresses de l'Atari dans `ram` : les partitions, tables et sons s'y désignent par leur
// adresse, et le contrôle (sound_check.cpp) peut ainsi comparer directement avec le programme d'origine.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace maupiti {

class SoundDriver {
public:
    static constexpr int kVoices = 4, kTracks = 10;
    static constexpr double kTickHz = 50.0533;           // trame PAL : un tic de partition par trame
    static constexpr uint32_t kRamSize = 0xA0000;
    static constexpr uint32_t kAmbience = 0x90000;       // séquence d'ambiance du lieu (zone libre)
    static constexpr uint32_t kInstruments = 0x74C48;    // archive 3 : 140 instruments de 100 octets
    static constexpr int kInstrumentCount = 140;
    static constexpr uint32_t kSampleTable = 0x8BEC;     // 16 octets par son décodé (voir decode_sample)
    static constexpr uint32_t kTitleHeap = 0x178F4, kGameHeap = 0x501A4;   // tas des sons décodés

    // Piste de partition. 0 : titre et jingles ; 1 : musique du lieu ; 2 : bruitages longs ; 3 à 9 : ambiances
    struct Track {
        bool done = true;
        uint8_t wait = 0;                                // tics avant l'événement suivant
        uint32_t pos = 0;                                // événement suivant
        uint32_t loop = 0, next = 0;                     // liste des segments : reprise, segment suivant
        int16_t repeats = 0;
    };
    struct Voice {
        bool on = false;
        uint8_t note = 0, pitch = 0;                     // hauteur en demi-pas
        uint32_t instrument = 0;                         // adresse de la fiche
        uint8_t env_state = 0;                           // 0 aucune, 4, 8, 12 phases, 16 tenue, 20 relâche
        int8_t env = 0, env_step = 0;
        uint8_t env_target = 0;
        uint16_t env_period = 0, env_count = 0;
        uint8_t vib_state = 0;                           // 0 aucun, 4 attente, 8 montée, 12 plein
        int16_t vib_count = 0;
        uint8_t vib_rise = 0, vib_depth = 0;
        int8_t vib = 0, vib_hold = 0, vib_turn = 0, vib_step = 0;
        bool glide = false;                              // glissé depuis la note précédente
        uint8_t glide_count = 0;
        int16_t glide_offset = 0, glide_step = 0;
        int16_t cur_pitch = 0, detune = 0, note_index = 0;
    };
    // Lecture d'un échantillon par une minuterie. Une seule voix, la « meneuse » (la plus rapide), écrit la somme
    // des quatre sur la sortie ; les autres ne font que déposer leur octet.
    struct Player {
        enum Mode : uint8_t { kFollower, kLeader, kLeaderEnded } mode = kFollower;
        uint32_t pos = 0;
        uint32_t queue[3] = {};                          // segments suivants (0 : fin)
        uint8_t step = 1;                                // 2 : un octet sur deux (allègement du processeur)
        uint8_t value = 0x80;
        double next = -1, period = 0;                    // échéance et période en secondes (-1 : arrêtée)
        int pending = -1;                                // fréquence à prendre à la prochaine échéance (-1 : aucune)
    };
    // Attribution des voix, de la plus récente à la plus ancienne
    struct Slot { uint8_t note = 0, instrument = 0, voice = 0; int8_t state = 0; };   // 1 relâchée, -1 prioritaire

    // Remet tout à zéro et charge les données communes ; `dir` : dossier des archives Atari, `map` : table du chargeur
    void boot(const std::filesystem::path& dir, const std::vector<uint8_t>& map, bool in_game);
    // Fonction du pilote, désignée par l'adresse de son vecteur dans l'original ($138…$17E). Faux : elle doit
    // attendre la fin du bruitage de la piste 8 et être rappelée au tic suivant.
    bool call(unsigned vector, uint32_t d0);
    void decode_sample(int n);                           // son numérisé n : décodé dans le tas ($102C)
    void load(int arc, int entry, uint32_t dest);

    void tick();                                         // un tic de partition ($168), à l'instant `now`
    double next_player_event() const;                    // prochaine échéance d'une minuterie (-1 : aucune)
    bool run_player_event();                             // exécute cette échéance ; vrai si la sortie change
    int output_level() const { return level_; }          // 0 à 255

    uint32_t be16(uint32_t a) const { return a + 1 < kRamSize ? (ram[a] << 8 | ram[a + 1]) : 0; }
    uint32_t be32(uint32_t a) const { return be16(a) << 16 | be16(a + 2); }

    // --- état (public pour le contrôle)
    std::vector<uint8_t> ram;
    double now = 0;
    Track tracks[kTracks];
    Voice voices[kVoices];
    Player players[kVoices];
    Slot slots[kVoices];
    uint8_t ended[kVoices] = {};                         // échantillon terminé depuis le tic précédent (1, ou 2 : meneuse)
    uint8_t pending[kVoices] = {};                       // idem pendant le tic ; 3 : note à lancer
    int16_t wanted[kVoices] = {-1, -1, -1, -1}, previous[kVoices] = {-1, -1, -1, -1};
    uint8_t halved[kVoices] = {};
    int leader = -1;
    uint8_t native_mask = 0;                             // voix lancées à 9600 Hz, à garder en phase (bits A, D, C, B)
    uint8_t ambience_new = 0, ambience_active = 0;       // pistes d'ambiance à traiter ; en cours
    uint32_t programs[16] = {};                          // par canal : table note -> instrument
    uint8_t channel = 0, velocity = 0;
    int8_t slot_priority = 0;
    int16_t bank_level = 0;                              // variable $17A : volume pour le prochain chargement
    uint32_t heap = 0, heap_base = 0, heap_limit = 0;    // $170, $174, $334E
    uint32_t load_budget = 0;                            // $36EC
    bool in_game = false;

private:
    uint8_t& byte(uint32_t a) { return a < kRamSize ? ram[a] : sink_; }
    void put32(uint32_t a, uint32_t v) { for (int k = 0; k < 4; ++k) byte(a + k) = static_cast<uint8_t>(v >> (24 - 8 * k)); }
    void load_request(int request, int entry, uint32_t dest);

    // données
    void init_tables();
    void load_bank(int n, uint32_t dest);
    void unpack(uint32_t bank);
    void prepare(uint32_t bank, uint32_t levels);
    void scan_segment(uint32_t& p, uint32_t levels, uint8_t level);
    void set_sample_level(int level, int n);
    void play_bank(Track& t, uint32_t bank, uint32_t list);

    // partition
    void silence();
    bool run_track(Track& t);
    void note_on(uint8_t note);
    void note_off(uint8_t note);
    void release(uint32_t ins, int v);
    void voice_finished(int v);
    void allocate(uint32_t ins, uint8_t note);
    void reuse(uint32_t ins, uint8_t note, int v);
    void start(uint32_t ins, uint8_t note, int v);
    void slope(Voice& v, int target_delta, uint32_t duration, bool first);
    void modulate(int v);
    void envelope(Voice& v);
    void vibrato(Voice& v);
    void to_frequency(int v);

    // voix
    void share_voices();
    bool within_budget(int fastest);
    void stop_player(int v);
    void start_player(int v, bool lead);
    void start_timer(int v, int freq);
    void change_frequency(int v);
    void start_note(int v, bool lead);
    double timer_period(int freq) const;

    std::filesystem::path dir_;
    std::vector<uint8_t> map_;
    std::vector<uint8_t> level_of_;                      // somme des voix (0-1023) -> niveau de sortie
    struct Delayed { int voice, freq; };
    std::vector<Delayed> delayed_;                       // départs à 9600 Hz à caler sur une voix en cours
    bool legato_ = false;
    int legato_voice_ = 0;
    int level_ = 128;
    int loops_left_ = 0, end_repeats_ = 0;               // fin de séquence de la banque préparée
    uint8_t sink_ = 0;
};

}  // namespace maupiti
