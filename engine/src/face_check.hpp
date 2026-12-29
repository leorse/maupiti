// Contrôle du visage qui parle (--controle-visages P/N) : compare face.* au programme 68000 d'origine.
#pragma once

#include <filesystem>

namespace maupiti {

// Partie `part` sur `parts` ; renvoie le nombre d'écarts.
int check_faces(const std::filesystem::path& atari_dir, int part, int parts);
// Voix de l'original (--controle-voix P/N) : chaque niveau envoyé à la puce sonore, et son instant
int check_voices(const std::filesystem::path& atari_dir, int part, int parts);

}  // namespace maupiti
