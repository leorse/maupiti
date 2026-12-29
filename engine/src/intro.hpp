// Générique d'introduction de la version Atari ST : le programme de démarrage (archive 1, chargé en $73DE8)
// exécute un petit script ($7483E) sur l'image du trois-mâts (archive 10, entrée 2). Commandes (table $73F6E) :
//   0 restaure       écran de travail = image propre ($740DE)
//   4 image n x y    image n de l'archive 10 posée dans l'écran de travail, décalée de (x, y)
//   8 révèle y1 y2   rectangle x 48..271, lignes y1..y2, recopié à l'écran par dissolution ($D424 mode 5)
//  12 texte n y      texte n (banque du programme, 5 bits) centré sur 319 points, police 8 lignes, ombré
//  16 attente n      boucle de n tours (subq/bgt : 18 cycles à 8 MHz)
//  20 musique        attente de l'événement suivant de la musique du titre ($182 -> canal 0 du pilote, $37A0 :
//                    le mot long en +$A change) : le générique est calé sur la partition
// Fin du script : attente d'une touche, d'un clic ou de la fin de la musique (octet $37A0 non nul). Détail : docs/architecture.md §16.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

#include "pack.hpp"
#include "screen.hpp"

namespace maupiti {

class Intro {
public:
    Intro(const Pack& pack, const std::filesystem::path& atari_dir);
    bool ok() const { return ok_; }
    void update(uint32_t elapsed_ms);   // avance le script ; vrai changement d'image -> changed()
    bool done() const { return ok_ && pc_ >= script_.size() && !dissolving_ && wait_us_ <= 0 && !music_wait_; }
    // avancée de la musique du titre (AtariMusic::score_position) ; sans elle, l'attente de la musique dure 1 s
    std::function<uint32_t()> score_position;
    std::function<bool()> title_over;   // la musique du titre est finie
    // lancement de la musique du titre : le pilote reste suspendu ($17C = 1) jusqu'à la fin de la première
    // dissolution (clr.w $17C en $73EE4)
    std::function<void()> start_music;
    // fin du générique comme l'Atari : script terminé et musique du titre finie (la partie démarre seule)
    bool finished() const { return done() && title_over && title_over(); }
    bool changed() { const bool c = changed_; changed_ = false; return c; }
    void render(Screen& scr) const;

private:
    struct Op { int code, a, b, c; };
    const Pack& pack_;
    bool ok_ = false, changed_ = true;
    std::vector<Op> script_;
    size_t pc_ = 0;
    std::vector<std::vector<uint8_t>> texts_;   // glyphes
    std::vector<Image> images_;                 // archive 10 : 2 fond, 3 titre, 4 logo
    Palette pal_{};
    std::array<uint16_t, 32> pattern_{};        // $E08E : masque de chaque ligne (bit 15 = point de gauche)
    std::vector<uint8_t> clean_, work_, screen_;
    double wait_us_ = 0;
    bool music_wait_ = false;                   // commande 20 en cours
    uint32_t music_mark_ = 0;                   // valeur de $37AA au début de l'attente
    double music_waited_us_ = 0;
    double clock_ms_ = 0;                       // temps écoulé (trace MAUPITI_DEBUG)
    bool music_started_ = false;
    // dissolution en cours : 16 pas ; durée d'un pas = celle de la boucle de masquage
    bool dissolving_ = false;
    int dx1_ = 0, dy1_ = 0, dx2_ = 0, dy2_ = 0, step_ = 0;

    void start_dissolve(int x1, int y1, int x2, int y2);
    void dissolve_step();
    void draw_text(int n, int y);
    void glyphs(const std::vector<uint8_t>& g, int x, int y, uint8_t color);
    void draw_image(const Image& im, int dx, int dy);
};

}  // namespace maupiti
