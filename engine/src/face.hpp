// Visage du personnage qui parle, en interrogatoire (Atari : images préparées en $120C2, réplique en $BEA4).
// Neuf images de 32 x 42 points : 3 expressions x 3 ouvertures de la bouche (fermée, mi-ouverte, ouverte).
// Chaque son du script phonétique (archive 17) choisit l'ouverture ; l'expression suit l'une des quatre suites
// de l'original, tirée au sort à chaque réplique.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include "lankhor_image.hpp"

namespace maupiti {

// Les neuf images du visage d'un personnage
class FacePictures {
public:
    static constexpr int kWidth = 32, kHeight = 42, kCount = 9;
    static std::array<int, 2> corner(int person);   // place à l'écran ($11F9E)

    // strip : le visage au repos, tel qu'il est à l'écran (kWidth x kHeight) ; mouths : entrée 3 x personnage + 2
    void build(std::span<const uint8_t> strip, const std::vector<Image>& mouths);
    void bruise(const std::vector<Image>& marks);   // marque des coups, sur les neuf images ($1226E)
    void clear() { sheet_.clear(); }
    bool ready() const { return !sheet_.empty(); }
    uint8_t at(int picture, int x, int y) const { return sheet_[static_cast<size_t>(y) * kSheet + picture * kWidth + x]; }

private:
    static constexpr int kSheet = 320;
    void draw(const Image& im, int dx);
    std::vector<uint8_t> sheet_;                    // planche de 320 x 42, une image tous les 32 points
};

// Ce que montre le visage pendant une réplique, au rythme de la synthèse vocale de l'original
struct SpeechFaces {
    struct Step {
        double at;                                  // début, en millisecondes
        uint8_t picture;                            // 0 à 8 : expression x 3 + ouverture
        bool sound;                                 // faux : silence entre deux mots ou deux phrases
    };
    std::vector<Step> steps;
    double length = 0;
};

// Hauteur de la voix de chaque personnage (ordre du menu)
inline constexpr std::array<int, 9> kVoicePitch = {3, 3, 2, -1, 0, -2, -2, -1, -3};

// Voix de l'original : niveaux envoyés à la puce sonore, chacun gardé jusqu'au suivant
struct SynthVoice {
    struct Level { float at; uint8_t value; };      // instant en millisecondes ; 128 : silence
    std::vector<Level> levels;
    double length = 0;
    std::vector<int16_t> wave(int rate) const;      // même volume que la musique (AtariSound::render)
};

// Lecteur du script phonétique
class PhoneticScript {
public:
    explicit PhoneticScript(const std::filesystem::path& atari_dir);
    static constexpr int kReplies = 450;            // les dix derniers emplacements de la table sont vides
    bool ok() const { return ok_; }
    // réplique (à partir de 1), hauteur de la voix du personnage (-3 à 3), suite d'expressions (0 à 3)
    SpeechFaces read(int reply, int pitch, int expressions, SynthVoice* voice = nullptr) const;     // voice : le son aussi
    // sons élémentaires de la réplique ($BF7C) : octets lus ensuite par la boucle de diction ($C066)
    std::vector<uint8_t> units(int reply) const;

private:
    int bank16(size_t o) const { return o + 1 < bank_.size() ? bank_[o] << 8 | bank_[o + 1] : 0; }
    int script16(size_t o) const { return o + 1 < script_.size() ? script_[o] << 8 | script_[o + 1] : 0; }
    int table(uint32_t address, int k) const;       // octet d'une table de la bibliothèque (archive 0, chargée en $B66C)

    std::vector<uint8_t> library_, bank_, script_;
    bool ok_ = false;
};

// Voix enregistrée : où elle sonne et où elle se tait, par tranches de 10 ms
struct VoiceShape {
    static constexpr double kStepMs = 10;
    std::vector<uint8_t> sound;
    static VoiceShape of(std::span<const int16_t> samples, int rate);
};

// Accorde les images d'une réplique à la voix jouée. Sans voix (nullptr) : au rythme de l'original.
class LipSync {
public:
    void start(SpeechFaces faces, const VoiceShape* voice);
    void stop() { faces_ = {}; sung_.clear(); }
    bool active() const { return !faces_.steps.empty(); }
    int picture(double ms) const;                   // image à montrer, `ms` après le début de la réplique

private:
    SpeechFaces faces_;
    std::vector<double> sung_;                      // durée de voix déjà entendue au début de chaque tranche ; vide : sans voix
    std::vector<uint8_t> sound_;
    double spoken_ = 0;                             // durée des sons (sans les silences) du script
};

}  // namespace maupiti
