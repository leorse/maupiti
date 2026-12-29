// Version du jeu : seul endroit où la changer (le Makefile la lit ici pour nommer les paquets).
// Une version publiée porte l'étiquette git « v » + ce numéro ; voir engine/README.md, « Publier une version ».
#pragma once

#define MAUPITI_VERSION "1.0.0"

namespace maupiti {
constexpr const char* kWindowTitle = "Maupiti Island (v" MAUPITI_VERSION ")";
}  // namespace maupiti
