// Mémoire de la logique, ressources Atari, souris, horloge et hasard. Pour les contrôles seulement, exécute aussi la
// logique d'origine (load_reference : MAUPITI1.EXE et ses 51 services `int 0xFE`, docs/architecture.md §3, §7, §14),
// sur les mêmes données Atari ; le jeu n'en a pas besoin.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "x86.hpp"

namespace maupiti::logic {

class Host {
public:
    // dir : dossier des archives Atari (data/atari : map.bin, arcNN/entryKKK.bin)
    explicit Host(const std::filesystem::path& dir);
    // Contrôles : charge la logique d'origine, à exécuter ensuite par boot()
    bool load_reference(const std::filesystem::path& exe);
    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }

    // Démarrage : jusqu'à la mise en résident, puis reprise comme maup.exe. Renvoie faux en cas d'échec.
    bool boot(uint64_t max_steps = 200'000'000);
    // Fait tourner la logique jusqu'à ce qu'elle attende une action (ou max_steps).
    uint64_t run(uint64_t max_steps);

    // Service non traité par l'hôte : (n, mots de paramètres ; mots[0] = dernier empilé) -> résultat DX:AX
    std::function<uint32_t(int, const std::vector<uint16_t>&)> on_service;
    // Bloc de ressource chargé par la logique (service 25) : (id, sous-bloc, adresse, taille)
    std::function<void(int, int, uint32_t, uint32_t)> on_load;
    // Charge l'entrée `sub` de l'archive Atari de cette ressource (rend sa taille)
    uint32_t load_resource(int id, int sub, uint32_t dest);
    // Nouvelle partie (service 40) : contenu de DS:0x166 (GameState::to_logic)
    std::function<std::vector<uint8_t>()> new_game;
    // La logique lit la souris : adresse où elle reprendra dans la fonction qui attend un clic (segment 0
    // seulement, 0 sinon) et adresse linéaire du cadre (BP) de cette fonction
    std::function<void(uint16_t, uint32_t)> on_poll;
    // Trace de chaque appel (n, mots)
    std::function<void(int, const std::vector<uint16_t>&)> on_trace;

    // Mémoire (adresses linéaires 20 bits, valeurs big-endian comme les données d'origine)
    x86::Cpu& cpu() { return cpu_; }
    uint16_t be16(uint32_t a) const { return (cpu_.rb(a) << 8) | cpu_.rb(a + 1); }
    void set_be16(uint32_t a, uint16_t v) { cpu_.wb(a, v >> 8); cpu_.wb(a + 1, v & 0xFF); }
    uint32_t zone() const { return (static_cast<uint32_t>(mailbox_ds_) << 4) + 0x166; }   // DS:0x166 (état du jeu)

    // Entrée : enregistrement désigné par la logique au service 23 (+0 clic, +2 x, +4 y, +0x16 horloge à
    // 18,2 Hz), par défaut 0x5658A comme dans l'oracle
    uint32_t input = 0x5658A;
    uint32_t tick_addr() const { return input + 0x16; }
    bool tick_per_read = true;                           // vrai : un tic par lecture (oracle) ; faux : tick()
    // compteur du jeu : +2 tous les 36 appels (maup.exe 02DB:06F0) ; Game l'appelle à la cadence Atari, +2 toutes les 2,02 s
    void tick() {
        if (--tick_div_ > 0) return;
        tick_div_ = 36;
        // maup.exe ajoute 0x200 au mot en little-endian ; la logique le lit en big-endian (+2 toutes les 2 s,
        // divisé par 60 : 10 minutes de jeu par minute réelle)
        cpu_.ww(tick_addr(), static_cast<uint16_t>(cpu_.rw(tick_addr()) + 0x200));
    }
    void click(int x, int y, int button = 1);
    struct Input { int x = 0, y = 0, button = 0; };
    Input read_input();                                  // souris ; le clic lu est consommé
    int random(int lo, int hi);                          // hasard entre deux bornes incluses
    std::function<void(uint8_t)> on_trap;                // interruptions 0xFB à 0xFD (bridge.hpp)
    bool idle() const { return pending_clicks_.empty(); }   // tous les clics ont été lus
    // tranche d'exécution sans arrêt sur l'attente (jeu interactif)
    void run_slice(uint64_t steps) { cpu_.run(steps); }
    bool waiting() const { return idle_polls_ >= 3; }   // la logique attend une action
    void seed(uint32_t value) { rng_ = value; }          // hasard différent d'une partie à l'autre
    int random_mode = 0;                                 // 0 : hasard ; 1 : borne basse (tests)
    uint64_t service_calls = 0;

private:
    void on_int(x86::Cpu& c, uint8_t n);
    void next_click();
    void dos();
    uint32_t service(int n, const std::vector<uint16_t>& w);
    std::vector<uint8_t> read_resource(int id, int sub) const;
    uint32_t ptr(const std::vector<uint16_t>& w, size_t i) const {
        return ((static_cast<uint32_t>(w[i + 1]) << 16) | w[i]) & 0xFFFFF;
    }

    std::filesystem::path dir_;
    x86::Cpu cpu_;
    std::vector<uint8_t> image_;
    std::map<int, int> stack_bytes_;    // service -> octets de paramètres (enveloppes Pascal)
    std::vector<uint8_t> archives_;     // ressource -> archive (table du chargeur Atari)
    bool ok_ = false, resident_ = false;
    std::string error_;
    uint16_t mailbox_ds_ = 0x114C;      // segment des variables
    uint16_t resume_cs_ = 0, resume_ip_ = 0;
    std::vector<uint32_t> fixed_tables_;
    int idle_polls_ = 0;
    int tick_div_ = 36;
    uint32_t tick_reads_ = 0;
    uint32_t rng_ = 1991;
    std::vector<std::array<int, 3>> pending_clicks_;
};

}  // namespace maupiti::logic
