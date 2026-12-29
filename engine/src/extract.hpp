// Extraction des données du jeu au lancement : fichiers d'origine -> dossier de données lu par Pack, AtariSound, Host…
#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace maupiti {

// Données absentes, et au moins une des deux disquettes Atari introuvable ; what() : le détail, pour la console
struct MissingDisks : std::runtime_error {
    MissingDisks(const std::string& what, bool other) : std::runtime_error(what), other_format(other) {}
    bool other_format;                  // il y a des images de disquettes, mais dans un format que le jeu ne lit pas
};

// Prépare le dossier de données `data`. S'il est complet (tous les fichiers listés dans `data/fichiers.txt` sont là,
// à la bonne taille), rien n'est lu ni écrit d'autre. Sinon les fichiers d'origine sont cherchés dans `sources`
// (leurs sous-dossiers et leurs zip compris) et les données en sont extraites.
// Renvoie true s'il y a eu extraction ; lève MissingDisks ou std::runtime_error si c'est impossible.
bool ensure_data(const std::filesystem::path& data, const std::vector<std::filesystem::path>& sources);

}  // namespace maupiti
