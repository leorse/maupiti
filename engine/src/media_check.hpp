// Contrôles du son et de l'image : musiques et bruitages, visages, voix d'origine, transitions, décors animés sont
// recalculés et comparés à leurs empreintes (prints.hpp). part / parts : partage du travail entre plusieurs processus ;
// chaque fonction rend le nombre d'écarts.
#pragma once

#include <filesystem>

#include "pack.hpp"

namespace maupiti {

// dir : dossier des archives Atari extraites
int check_sounds(const std::filesystem::path& dir, int part, int parts);        // partitions, bruitages, ambiances, sons numérisés
int check_faces(const std::filesystem::path& dir, int part, int parts);         // images des visages, suite montrée par réplique
int check_voices(const std::filesystem::path& dir, int part, int parts);        // les 450 répliques de la synthèse d'origine
int check_effects(const std::filesystem::path& dir, int part, int parts);       // transitions d'écran, étape par étape
// dir : dossier de données ; 32 lieux à 12 heures tirées au sort, le temps qui passe et les éléments actionnés
int check_decors(const Pack& pack, const std::filesystem::path& dir, int part, int parts);

}  // namespace maupiti
