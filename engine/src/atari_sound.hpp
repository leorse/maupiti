// Musique et bruitages de la version Atari ST, produits pendant le jeu par le pilote son réécrit en C++
// (sound_driver.hpp) à partir des archives extraites des disquettes (dossier <données>/arcNN/entryKKK.bin et map.bin,
// la table du chargeur). Cette classe reçoit les demandes du jeu et rend le son dans le fil audio.
#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "sound_driver.hpp"

namespace maupiti {

class AtariSound {
public:
    // dir : dossier des archives Atari extraites. ok() est faux s'il manque le pilote ou une table.
    explicit AtariSound(const std::filesystem::path& dir);
    AtariSound(const AtariSound&) = delete;
    AtariSound& operator=(const AtariSound&) = delete;

    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }

    // Demandes (exécutées dans l'ordre par le fil audio)
    void title();                       // musique du titre (canal 0, banque de l'archive 19)
    void music(int bank, int seq = 0);  // musique : banque n de l'archive 60, séquence k (canal 1)
    // bruitage : banque n jouée par l'appel $148 (canal 0) ou $144 (canal 2 : bruitages longs, fouille) ;
    // duration >= 0 : appel $13C ensuite (comme le moteur après le jingle de la cabine)
    void effect(int bank, unsigned call = 0x148, int duration = -1);
    // décor, comme le moteur Atari ($BA48, cas général) : banque de sons n ($15C), $13C(0x41), séquence
    // d'ambiance du lieu (entrée 2 de son archive, $158) s'il en a une, $154 ; room_archive < 0 : sans ambiance
    void room(int bank, int room_archive);
    // ambiance sonore d'un lieu : entrée 2 de l'archive du lieu, dont les pistes sont rejouées en boucle
    void ambience(int room_archive);
    // son numérisé n (archive 61), joué tel quel à `rate` Hz
    void sample(int n, int rate);
    bool sample_playing() const { return raw_on_; }
    void stop();                        // silence
    // Fonction du pilote par-dessus ce qui joue (comme le jeu : $148, $144, $164, $17E…), désignée par l'adresse de
    // son vecteur dans l'original ; `level` : volume des sons qu'elle charge (0 : celui par défaut).
    // Hors jeu : pilote démarré d'abord.
    void call(unsigned vector, unsigned d0, int level = 0);

    // Produit n échantillons 16 bits mono à `rate` Hz (fil audio).
    void render(int16_t* out, int n, int rate);

    // État pour l'interface (lu sans verrou : indicatif)
    bool channel_busy(int ch) const;    // canal de partition en cours (0 = titre/jingles, 1 = musique)
    uint32_t score_position() const { return driver_.tracks[0].next; }   // change à chaque segment de la musique du titre
    double seconds() const { return driver_.now; }                       // temps écoulé depuis la dernière remise à zéro

    const SoundDriver& driver() const { return driver_; }                // (contrôle)
    int ambience_track_count(int room_archive) const;                    // pistes d'ambiance d'un lieu

private:
    struct Call {
        enum Kind : uint8_t { kBoot, kSilence, kLoad, kLevel, kSample, kDriver } kind;
        unsigned value = 0;             // kBoot : 1 = en jeu ; kLoad : archive du lieu ; kDriver : vecteur
        unsigned d0 = 0;
    };
    using Command = std::vector<Call>;
    void push(Command c, bool game, int ambience_tracks = 0);
    void run_commands();
    bool run(const Call& c);            // faux : à reprendre après le tic suivant

    std::filesystem::path dir_;
    std::vector<uint8_t> map_;          // n° de requête + $1E -> n° d'archive (table MAP du chargeur)
    bool ok_ = false;
    std::string error_;

    SoundDriver driver_;
    bool booted_ = false;               // sinon : silence
    double next_tick_ = 0;

    std::mutex mutex_;                  // demandes (fil principal -> fil audio)
    std::deque<Call> queue_;
    bool in_game_ = false;              // la dernière demande a mis le pilote en mode jeu
    int ambience_tracks_ = 0;           // ambiance en cours : pistes redéclenchées dès qu'elles se terminent

    double out_time_ = 0;               // début de l'échantillon en cours
    double dc_ = 0;                     // filtre passe-haut (supprime la composante continue)
    // lecture d'un son numérisé décodé
    std::vector<uint8_t> raw_;
    double raw_pos_ = 0;
    int raw_rate_ = 0;
    bool raw_on_ = false;
};

}  // namespace maupiti
