// Extraction des données du jeu au lancement : fichiers d'origine -> dossier de données lu par Pack, AtariSound, Host…
#pragma once

#include <filesystem>
#include <vector>

namespace maupiti {

// Prépare le dossier de données `data`. S'il est complet (tous les fichiers listés dans `data/fichiers.txt` sont là,
// à la bonne taille), rien n'est lu ni écrit d'autre. Sinon les fichiers d'origine sont cherchés dans `sources`
// (et leurs sous-dossiers) et les données en sont extraites.
// Renvoie true s'il y a eu extraction ; lève std::runtime_error (message pour le joueur) si c'est impossible.
bool ensure_data(const std::filesystem::path& data, const std::vector<std::filesystem::path>& sources);

}  // namespace maupiti
