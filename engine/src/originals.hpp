// Lecture des fichiers d'origine du jeu : disquettes Atari ST (.STX, format Lankhor).
// Portage de tools/maupiti/atari/*.py, tools/re/unlzexe.py ; formats décrits dans
// docs/formats.md. Toutes les fonctions lèvent std::runtime_error si les données sont incohérentes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace maupiti::originals {

using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;

// --- disquettes Atari -------------------------------------------------------------------------------------------

// Une disquette : pistes logiques Lankhor (0-79 face 0, 80-159 face 1), 5842 octets bruts chacune.
struct Disk {
    int number = 0;                       // 1 ou 2, d'après l'en-tête des pistes (pas le nom du fichier)
    std::map<int, Bytes> tracks;
    int bad_tracks = 0;                   // sommes de contrôle ou numéros de piste faux
    Bytes boot;                           // secteurs 1 à 9 de la piste 0 (disquette 1 : amorce + chargeur)
};
Disk read_disk(View stx);

struct Archives {
    Bytes map;                                      // table MAP du chargeur : n° de requête -> archive
    std::map<int, std::map<int, Bytes>> entries;    // archive -> entrée -> données décompressées
};
Archives read_archives(const Disk& disk1, const Disk& disk2);

// Décor d'un lieu : palettes A et B, puis image.
bool is_room(View data);

// Contrôles seulement : logique de la version PC, à laquelle la réécriture est comparée
Bytes unlzexe(View exe);                  // exécutable LZEXE 0.91 -> image mémoire

}  // namespace maupiti::originals
