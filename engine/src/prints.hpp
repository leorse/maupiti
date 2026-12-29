// Empreintes du jeu : les contrôles (--controle-…) rejouent des parties, des sons ou des images, et comparent ce qu'ils
// obtiennent aux empreintes notées dans controles/empreintes.txt. Elles ont été prises le 29/12/2026, quand le jeu donnait
// le même résultat que les programmes d'origine émulés (retirés depuis) ; un changement voulu se note avec --noter.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace maupiti {

// Empreinte (FNV-1a, 64 bits) de tout ce qu'on lui ajoute, dans l'ordre
class Print {
public:
    void bytes(const void* data, size_t size);
    void number(int64_t v) { bytes(&v, sizeof v); }
    void text(const std::string& s) { number(static_cast<int64_t>(s.size())); bytes(s.data(), s.size()); }
    void step(const std::string& label) const;      // MAUPITI_DEBUG : empreinte à cette étape, pour trouver la première différence
    uint64_t value() const { return h_; }

private:
    uint64_t h_ = 0xCBF29CE484222325u;
};

class PrintBook {
public:
    static inline std::filesystem::path file;       // empreintes attendues
    static inline bool record = false;              // --noter : les écrit sur la sortie standard au lieu de comparer
    explicit PrintBook(std::string check);
    int check(const std::string& key, const Print& print);           // 1 si elle est différente ou inconnue
    int count() const { return count_; }

private:
    std::string check_;
    std::map<std::string, uint64_t> known_;
    int count_ = 0;
};

}  // namespace maupiti
