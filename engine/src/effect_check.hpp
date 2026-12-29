// Contrôle des transitions d'écran (--controle-transitions P/N) : compare ScreenEffect au programme 68000 d'origine.
#pragma once

#include <filesystem>

namespace maupiti {

// Partie `part` sur `parts` ; renvoie le nombre d'écarts.
int check_effects(const std::filesystem::path& atari_dir, int part, int parts);

}  // namespace maupiti
