// Lecture des archives .ZIP : le joueur peut y laisser ses images de disquettes.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace maupiti {

struct ZipEntry {
    std::string name;                   // chemin dans l'archive, séparé par des '/' (codage quelconque)
    int method = 0;                     // 0 : tel quel, 8 : deflate
    bool encrypted = false;
    uint32_t crc = 0, packed = 0, size = 0, offset = 0;
};

// Les deux fonctions lèvent std::runtime_error (fichier tronqué, chiffré, abîmé...).
std::vector<ZipEntry> list_zip(const std::filesystem::path& zip);       // les fichiers, sans les dossiers
std::vector<uint8_t> read_zip(const std::filesystem::path& zip, const ZipEntry& entry);

}  // namespace maupiti
