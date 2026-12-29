// Contrôle des déplacements réécrits : chaque trajet est joué deux fois, avec la fonction de la logique d'origine
// puis avec travel.cpp ; les variables du jeu et l'image doivent être identiques. Disparaîtra avec l'émulateur.
#pragma once

#include <filesystem>

#include "pack.hpp"

namespace maupiti {

// part / parts : partage du travail entre plusieurs processus ; rend le nombre de trajets différents
int check_travel(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

// Actions et objets : dans chaque lieu, des suites d'actions tirées au sort (mêmes tirages d'une fois à l'autre) ;
// `aimed` : toutes les réponses particulières du lieu, bénitiers et objets à secret
int check_actions(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts, int length = 60, bool aimed = false);

// Emploi du temps : le temps passe dans chaque lieu, de la première à la dernière demi-heure
int check_clock(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

// Filatures : chaque personnage à chaque demi-heure, avec « Continuer », « Arrêter » et le bouton droit
int check_tails(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

// Interrogatoires : chaque personnage, questions et moyens de pression tirés au sort
int check_talks(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

// Énigmes, dangers et fins : questionnaire, piano, pertes de connaissance, écrans de fin, panneau de droite
int check_ends(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

// Barre de menus : survols, clics et temps qui passe tirés au sort ; sauvegarde puis reprise
int check_menus(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

// Lieux et documents : chaque objet lisible, page à page, chaque objet montré en grand, chaque lieu dans plusieurs états
int check_scenes(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

}  // namespace maupiti
