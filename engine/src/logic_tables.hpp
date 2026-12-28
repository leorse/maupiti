// Tables de la logique du jeu (archive 9 de la version Atari) : 516 blocs. Où sont les personnages à chaque
// demi-heure, zones cliquables des décors, réponse de chaque action, contenants, objets, répliques et règles des
// interrogatoires. Lecture seule ; les n° de textes sont ceux du jeu (Pack::texts, à partir de 0).
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace maupiti {

struct Rect { int x1, y1, x2, y2; };                // points de l'écran, bornes comprises

enum class Verb { Press, Close, Search, Read, Put, Open, Take, Look, Smell, Probe, Lift, Turn, Hide, Count };
constexpr int kVerbs = static_cast<int>(Verb::Count);

class LogicTables {
public:
    LogicTables() = default;
    explicit LogicTables(std::span<const uint8_t> arc09);

    static constexpr int kPersons = 9, kRooms = 30;
    std::span<const uint8_t> block(int n) const;
    int word(int block, int i) const;               // -1 au-delà de la fin
    int byte(int block, int i) const;

    // --- temps ---
    int person_room(int half_hour, int person) const;             // lieu, à partir de 1 ; -1 hors table
    struct ItemMove { int id; bool hideout, arrives; int place, object; };
    std::vector<ItemMove> item_moves(int half_hour) const;
    struct ZoneChange { int room, on, off; };
    std::vector<ZoneChange> zone_changes(int half_hour) const;
    struct VisitChange { int id, half_hour; bool disappears; int takeable; };
    std::vector<VisitChange> visit_changes(int room) const;
    // heures où rester (ou arriver) dans un lieu met fin à la partie ou fait assommer le joueur
    struct Danger { int half_hour, text; bool knocked; };
    std::vector<Danger> dangers(int room) const;

    // --- déplacements ---
    // Menu « Aller » : jusqu'à six lignes par lieu. OnScreen : le joueur montre une porte ; Death : la partie finit
    // sur le texte n° `room`
    struct Exit {
        enum Kind { None, Room, Death, OnScreen } kind = None;
        int text = -1, room = -1, duration = 0;     // durée : 60 = 5 minutes
        double minutes() const { return duration / 12.0; }
    };
    static constexpr int kExits = 6;
    Exit exit(int room, int line) const;
    struct ScreenExit { int room, text; };          // room -1 : l'endroit montré ne mène nulle part (text)
    ScreenExit screen_exit(int room, int zone) const;
    int door_key(int room, int zone, int half_hour) const;        // clef nécessaire à cette heure, -1 : aucune

    // --- lieux ---
    // zones : `scenery` faux = zones des meubles et objets (essayées d'abord), vrai = zones du fond
    std::vector<std::vector<Rect>> zones(int room, bool scenery) const;
    int replacement(int room, int zone) const;      // zone à prendre quand celle-ci est inactive (sinon elle-même)
    std::vector<ZoneChange> closing(int room, int zone) const;    // effets de la fermeture de cette zone
    int toggle(int room, int zone) const;           // rang de la zone dans GameState::zone_on, -1 : toujours active
    struct Reply { int zone, text; };
    // réponses propres à certaines zones ; default_text : réponse des autres (-1 : le verbe ignore ces zones)
    std::vector<Reply> replies(Verb v, int room, bool scenery) const;
    int default_text(Verb v, bool scenery) const;
    // zones qui s'ouvrent, dans l'ordre de GameState::open[lieu - 1]
    std::vector<int> openables(int room) const;
    bool opened_by(Verb v, int room, int zone) const;   // appuyer, soulever ou tourner ouvre cette zone
    struct Container { int zone, index; };              // index : GameState::containers ou hideouts
    std::vector<Container> containers(int room, bool scenery) const;
    struct Takeable { int zone, id, object; bool fixed; };   // id : GameState::takeables ; fixed : ne se prend pas
    std::vector<Takeable> takeables(int room) const;
    bool readable(int room, int zone) const;        // document affiché en grand

    static int room_text(int room);                 // « au bar-cuisine »… (-1 : lieu sans nom)
    int object_text(int object) const;              // nom de l'objet

    // --- interrogatoires ---
    enum Question { Schedule = 1, Noticed = 2, WhyHere = 3, Opinion = 4, Subject = 5 };
    static constexpr int kStride[6] = {0, 40, 40, 74, 9, 22};      // clé = personnage × pas + élément
    int items(Question q) const;                    // nombre d'éléments : tranches, demi-heures, personnes, sujets
    int item_text(Question q, int item) const;      // libellé (-1 pour les demi-heures de WhyHere)
    int answer(Question q, int item, int person) const;            // texte de la réplique, -1 : esquive au hasard
    int shown_object(int object, int person) const; // réaction à un objet montré
    static int greeting(int person) { return 1137 + 368 + person; }
    // Règles : opposer une déclaration (ou une contrainte) sur une question donne une nouvelle réponse
    struct Rule {
        Question question;
        int person, item, stage;
        int against_type, against_person, against_item, against_text;   // type 0 : contrainte seule
        int pressure;                               // contrainte nécessaire
        int text;                                   // nouvelle réponse
    };
    const std::vector<Rule>& rules() const { return rules_; }

    // --- écran : clics simulés par le mode de test ---
    std::array<int, 2> person_click(int person) const;             // nom d'un personnage dans la lampe
    std::array<int, 2> question_click() const;                     // première ligne du menu qui s'ouvre alors

private:
    std::vector<uint8_t> data_;
    std::vector<size_t> starts_;
    std::vector<Rule> rules_;
    std::array<int, 2> section(int counts, int k) const;           // {début, nombre} de la section k
    void read_rules();
};

}  // namespace maupiti
