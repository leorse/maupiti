// Éclairage des décors selon l'heure, écrit d'après la version Atari ($D14A, $D210, $D232, $D34E).
#pragma once

#include <array>

#include "pack.hpp"
#include "state.hpp"

namespace maupiti {

// Palette d'un lieu à un moment donné. set : palettes A (crépuscule), B (nuit) et C (jour, celle de l'image) ;
// resource : n° de ressource du lieu (lieu - 1). Les intérieurs s'assombrissent plus tard que l'extérieur.
Palette lit_palette(const std::array<Palette, 3>& set, int resource, GameTime time);

// Vrai quand la palette est un mélange de deux : aube, crépuscule, tombée de la nuit.
bool light_changing(int resource, GameTime time);

}  // namespace maupiti
