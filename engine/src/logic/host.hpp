// Mémoire du jeu, ressources Atari, souris, horloge et hasard.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "memory.hpp"

namespace maupiti::logic {

class Host {
public:
    // dir : dossier des archives Atari (data/atari : map.bin, arcNN/entryKKK.bin)
    explicit Host(const std::filesystem::path& dir);
    bool ok() const { return error_.empty(); }
    const std::string& error() const { return error_; }

    // Charge l'entrée `sub` de l'archive Atari de cette ressource (rend sa taille) ; on_load : (id, sub, adresse, taille)
    uint32_t load_resource(int id, int sub, uint32_t dest);
    std::function<void(int, int, uint32_t, uint32_t)> on_load;

    // Mémoire (adresses de 20 bits) ; mots gros-boutistes, comme les données d'origine
    Memory& memory() { return memory_; }
    uint16_t be16(uint32_t a) const { return static_cast<uint16_t>(memory_.rb(a) << 8 | memory_.rb(a + 1)); }
    void set_be16(uint32_t a, uint16_t v) { memory_.wb(a, v >> 8); memory_.wb(a + 1, v & 0xFF); }
    uint32_t zone() const { return 0x114C0 + 0x166; }     // état de la partie (GameState::to_logic)

    // Entrée : enregistrement fixé au démarrage (+0 clic, +2 x, +4 y, +0x16 horloge)
    uint32_t input = 0x5658A;
    // compteur du jeu : +2 tous les 36 appels ; Game l'appelle à la cadence Atari, +2 toutes les 2,02 s
    void tick() {
        if (--tick_div_ > 0) return;
        tick_div_ = 36;
        const uint32_t at = input + 0x16;
        memory_.ww(at, static_cast<uint16_t>(memory_.rw(at) + 0x200));
    }
    void click(int x, int y, int button = 1) { pending_clicks_.push_back({x, y, button}); }
    struct Input { int x = 0, y = 0, button = 0; };
    Input read_input();                                  // souris ; le clic lu est consommé
    bool idle() const { return pending_clicks_.empty(); }   // tous les clics ont été lus

    int random(int lo, int hi);                          // hasard entre deux bornes incluses
    void seed(uint32_t value) { rng_ = value; }          // hasard différent d'une partie à l'autre

private:
    std::filesystem::path dir_;
    Memory memory_;
    std::vector<uint8_t> archives_;     // ressource -> archive (table du chargeur Atari)
    std::string error_;
    int tick_div_ = 36;
    uint32_t rng_ = 1991;
    std::vector<std::array<int, 3>> pending_clicks_;
};

}  // namespace maupiti::logic
