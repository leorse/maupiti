// Contrôle des déplacements réécrits : chaque trajet est joué deux fois, avec la fonction de la logique d'origine
// puis avec travel.cpp ; les variables du jeu et l'image doivent être identiques. Disparaîtra avec l'émulateur.
#pragma once

#include <filesystem>

#include "pack.hpp"

namespace maupiti {

// part / parts : partage du travail entre plusieurs processus ; rend le nombre de trajets différents
int check_travel(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

}  // namespace maupiti
