// Contrôle du pilote son (--controle-sons P/N) : compare SoundDriver au programme 68000 d'origine.
#pragma once

#include <filesystem>

namespace maupiti {

// Partie `part` sur `parts` ; renvoie le nombre d'écarts.
int check_sounds(const std::filesystem::path& sound_dir, int part, int parts);

}  // namespace maupiti
