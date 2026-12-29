// Écran de choix, avant le générique (il n'existe pas dans le jeu d'origine) : le trois-mâts du titre sort du noir, avec les
// sons de l'embarcadère, et l'on choisit l'édition. Seules les voix les distinguent aujourd'hui.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "pack.hpp"
#include "screen.hpp"

namespace maupiti {

class AtariMusic;

enum class Edition { Original, Improved };          // comme sur Atari ; voix enregistrées

class ModeChoice {
public:
    // music : nul pour une capture (sans son) ; `selected` : choix proposé d'abord
    ModeChoice(const Pack& pack, AtariMusic* music, Edition selected);

    void update(uint32_t elapsed_ms);               // fondus, sons
    bool changed() { const bool c = changed_; changed_ = false; return c; }
    void render(Screen& scr) const;

    void other();                                   // flèches : l'autre choix
    void hover(int x, int y);                       // souris, en pixels de l'écran 320 x 200
    void click(int x, int y);
    void accept();                                  // Entrée : l'écran repart vers le noir
    Edition selected() const { return selected_; }
    bool done() const { return leaving_ && level_ <= 0; }

    // dernier choix, gardé à côté des sauvegardes
    static Edition last(const std::filesystem::path& file);
    static void remember(const std::filesystem::path& file, Edition e);

private:
    // oiseau posé au bout du ponton : ses cris suivent le parcours de son sprite (Game::walker_step)
    struct Bird {
        const RoomSprite* s = nullptr;
        size_t entry = 0;
        int cur = 0, delay = 0, count = 0;
        int sound() const { return s->frames[static_cast<size_t>(cur)].sound; }
        void load(size_t at);
        void step();
    };
    const Pack& pack_;
    AtariMusic* music_;
    Edition selected_;
    std::vector<Bird> birds_;
    double level_ = 0;                              // 0 noir, 1 pleine lumière
    double frame_ms_ = 0;                           // temps depuis la dernière trame de 20 ms
    bool leaving_ = false, changed_ = true;

    int at(int x, int y) const;                     // choix sous la souris, ou -1
};

}  // namespace maupiti
