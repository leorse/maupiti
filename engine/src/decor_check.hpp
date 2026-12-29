// Contrôle des décors animés (--controle-decors P/N) : compare Game (zones animées, sprites, éléments mobiles) au
// programme 68000 d'origine, trame par trame.
#pragma once

#include <filesystem>

#include "pack.hpp"

namespace maupiti {

// Partie `part` sur `parts` ; renvoie le nombre d'écarts.
int check_decors(const Pack& pack, const std::filesystem::path& data_dir, int part, int parts);

}  // namespace maupiti
