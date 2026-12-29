// Transitions d'écran de l'Atari ($D424) : fondus, cadres qui s'ouvrent ou se ferment, trames.
// Un effet part de l'image affichée et mène à la suivante, étape par étape, dans le temps qu'y mettait le 68000.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "screen.hpp"

namespace maupiti {

// Les six trames de la bibliothèque (archive 0, $E08E) : à chaque passage, les points à recopier dans un bloc de 16 x 16
class EffectPatterns {
public:
    static constexpr int kPatterns = 6, kRows = 16;
    explicit EffectPatterns(const std::filesystem::path& atari_dir);
    EffectPatterns() = default;
    bool ok() const { return !words_.empty(); }
    // trame 0 à 5 : seize passages ; 6 à 11 : les mêmes, deux points à la fois, en huit passages
    uint16_t mask(int effect, int pass, int row) const;

private:
    uint16_t word(int pattern, int k) const { return words_[static_cast<size_t>(pattern * 2 * kRows + k)]; }
    std::vector<uint16_t> words_;
};

class ScreenEffect {
public:
    using Pixels = std::array<uint8_t, kScreenW * kScreenH>;
    enum Mode { kFadeIn = 0, kFadeOut = 1, kOpenFrame = 2, kCloseFrame = 3, kDissolveWithColours = 4, kDissolve = 5, kColours = 6 };
    struct Box { int x1, y1, x2, y2; };

    // `before` et `from` : ce qui est affiché ; `after` et `to` : ce qu'on veut montrer
    ScreenEffect(int mode, int effect, Box box, const Pixels& before, const Pixels& after, const Palette& from, const Palette& to,
                 const EffectPatterns& patterns);

    bool done() const { return step_ >= steps_; }
    double wait() const;                            // durée de l'étape qui vient, en millisecondes
    void advance();                                 // la joue
    const Pixels& pixels() const { return shown_; }
    const Palette& palette() const { return colours_; }

private:
    void mix(int calls);                            // rapproche les couleurs, une composante par appel ($DD6E)
    void outline(int inset);
    int inset() const;                              // écart entre le bord du rectangle et le cadre de cette étape

    int mode_, effect_;
    Box box_;
    Pixels shown_, after_;
    Palette from_, to_, colours_;
    const EffectPatterns* patterns_;
    int step_ = 0, steps_ = 0, mixed_ = 0;
    int bands_ = 0, columns_ = 0;                   // trames : rectangle en blocs de 16 x 16
};

}  // namespace maupiti
