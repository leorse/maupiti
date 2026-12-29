// État d'une partie et écoulement du temps, écrits en C++ d'après la version Atari : l'état de départ est
// l'archive 23 (3060 octets, mots big-endian, drapeaux sur un mot). La logique d'origine (src/logic), tant
// qu'elle sert, travaille sur une copie de cet état (DS:0x166, 0x9A3 octets) : to_logic / from_logic.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace maupiti {

class LogicTables;

// Temps : demi-heures depuis le 31.01 à 0 h, et pas de 5 minutes (0-5)
struct GameTime {
    static constexpr int kFirst = 20;               // 31.01 à 10:00, début de la partie
    static constexpr int kLast = 93;                // 01.02 à 22:30 ; au-delà (23:00) la partie est perdue
    int half_hour = kFirst, step = 0;

    int five_minutes() const { return half_hour * 6 + step; }        // pas de 5 minutes depuis le 31.01 à 0 h
    int of_day() const { return ((five_minutes() % 288) + 288) % 288; }   // pas de 5 minutes depuis minuit
    int day() const { return half_hour / 48; }                        // 0 = 31.01, 1 = 01.02
    int hour() const { return of_day() / 12; }
    int minute() const { return of_day() % 12 * 5; }
    std::string str() const;                                          // « 31.01 10:05 »
};

struct GameState {
    int16_t room = 26;                              // lieu, à partir de 1 (26 = votre cabine)
    int16_t half_hour = GameTime::kFirst, step = 0;
    int16_t energy = 79, confidence = 50;
    // « Mémoriser » : neuf déclarations (personnage, réplique, type de question, clé)
    std::array<int16_t, 9> note_person{}, note_reply{}, note_type{}, note_key{};
    std::array<uint8_t, 94> rule_stage{};           // règles des interrogatoires : étape atteinte…
    std::array<int16_t, 94> rule_pressure{};        // … et pression accumulée
    std::array<int16_t, 75> rule_reply{};           // nouvelle réponse obtenue pour une question
    std::array<std::array<int16_t, 5>, 66> containers{};    // objets des meubles (-1 : place libre)
    std::array<std::array<int16_t, 5>, 12> hideouts{};      // objets cachés dans le décor
    std::array<std::array<int16_t, 5>, 30> ground{};        // objets posés par terre, par lieu
    std::array<int16_t, 5> bag{};                   // objets portés
    int16_t hand = -1;                              // objet en main
    std::array<uint8_t, 9> beaten{};                // personnages tabassés
    std::array<uint8_t, 141> zone_on{};             // zones du décor à deux états : active ou non
    std::array<uint8_t, 15> questions{};            // questions proposées (liste 0x105)
    std::array<uint8_t, 20> subjects{};             // sujets de conversation (liste 0x106)
    std::array<uint8_t, 37> slots{};                // tranches horaires des emplois du temps (liste 0x107)
    int16_t threat = 0;                             // feuille du piano imprimée : demi-heures avant d'être tué (31 janvier), -1 : sans danger (1er février)
    int16_t money = 0;
    int16_t clues = 0, clues_shown = 0;             // pourcentage d'indices, et celui affiché (revu aux heures justes)
    std::array<uint8_t, 28> clue_seen{};            // indices déjà comptés
    std::array<int16_t, 55> takeables{};            // objets visibles : 0 présent, 1 absent, 2 pris
    std::array<uint8_t, 8> visits_done{};           // changements d'objets à l'entrée d'un lieu, déjà faits
    std::array<uint8_t, 11> moves_done{};           // déplacements d'objets par les personnages, déjà faits
    std::array<std::array<uint8_t, 11>, 30> open{}; // portes, tiroirs… ouverts, par lieu
    std::array<int16_t, 30> exits_open{};           // nombre de lignes ouvertes du menu « Aller » de chaque lieu
    std::array<int16_t, 30> last_visit{};           // demi-heure où le joueur a quitté chaque lieu
    std::array<int16_t, 3> jars{};                  // énigme des bénitiers : contenus (1-3)…
    std::array<int16_t, 3> jars_at{};               // … et places
    std::array<int16_t, 2> lids{};

    static constexpr size_t kLogicSize = 0x9A3;     // taille de la copie de travail de la logique d'origine

    GameTime time() const { return {half_hour, step}; }
    static GameState from_atari(std::span<const uint8_t> arc23);
    static GameState from_logic(std::span<const uint8_t> d);
    std::vector<uint8_t> to_logic() const;
    static constexpr size_t kAtariSize = 0xBF2;     // sauvegarde de l'Atari
    std::vector<uint8_t> to_atari() const;

    // Amène l'état au moment `t` comme si le joueur avait attendu ailleurs : objets que les personnages
    // déplacent, zones qui changent (version Atari : traitement de chaque demi-heure). L'état ne peut
    // qu'avancer.
    void advance_to(GameTime t, const LogicTables& tables);
    // Objets que les personnages déplacent à cette demi-heure ; rend le nombre de ceux qui manquent parce que le
    // joueur les a pris
    int move_items(const LogicTables& tables);
    // Entrée dans le lieu courant : objets qui y apparaissent ou en disparaissent à cette heure. Rend le nombre
    // de ceux qui manquent parce que le joueur les a pris : il est démasqué
    int enter_room(const LogicTables& tables);
    // Quelqu'un est passé dans le lieu courant : referme portes et tiroirs ; rend le nombre de ceux laissés ouverts
    int close_all(const LogicTables& tables);
    void set_tide();                                // bassin : chemin de la statue ouvert ou non selon la marée
    void reset_jar(int jar);                        // reprend ce qui est posé dans le bénitier 1 ou 2
    bool carries(int object) const;                 // en main ou dans le sac
    bool free_hand();                               // range dans le sac l'objet tenu ; faux si le sac est plein
    void take_from_bag(int slot);                   // échange avec la main, puis tasse le sac
    template <class Changes> void apply(const LogicTables& tables, const Changes& zones);   // LogicTables::ZoneChange
    void learn(const LogicTables& tables, int list, int key, int detail = -1);
    void read_text(const LogicTables& tables, int text, int kind);     // indices donnés par un texte affiché     // questions et sujets (LogicTables::lessons)
    void find_clues(const LogicTables& tables, int object);       // indices donnés par un objet
    void hear(const LogicTables& tables, int reply);              // … et par une réplique
    // Change une zone et un objet visible : rangs dans zone_on et takeables, -1 : rien
    void change(int on, int off, int show, int hide);

    // Zone du lieu courant sous ce point de l'écran (-1 : aucune) ; les zones inactives du mobilier sont ignorées
    int zone_at(const LogicTables& tables, int x, int y, bool scenery) const;
    bool zone_active(const LogicTables& tables, int in_room, int zone) const;
    // zone qui remplace celle-ci quand elle est inactive (porte fermée devant un tiroir…)
    int reachable(const LogicTables& tables, int in_room, int zone) const;
    void unlock_interrogations();                   // toutes les questions, tous les sujets et horaires
};

// Le puits et le bassin ne sont praticables qu'à marée basse, de 4 h à 5 h, matin et soir
inline bool low_tide(int half_hour) { return half_hour % 24 == 8 || half_hour % 24 == 9; }

}  // namespace maupiti
