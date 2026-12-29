// Tables de la logique du jeu (archive 9 de la version Atari) : 516 blocs. Où sont les personnages à chaque
// demi-heure, zones cliquables des décors, réponse de chaque action, contenants, objets, répliques et règles des
// interrogatoires. Lecture seule ; les n° de textes sont ceux du jeu (Pack::texts, à partir de 0).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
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
    static constexpr int kEndings = 797;            // premier texte de fin
    static constexpr int kReplies = 1137;           // répliques : valeur v (à partir de 1) = texte 1137 + v
    static constexpr std::array<int, kPersons> kBedroom{3, 5, 7, 20, 19, 21, 25, 27, 8};     // chambre de chaque personnage
    std::span<const uint8_t> block(int n) const;
    int word(int block, int i) const;               // -1 au-delà de la fin
    int byte(int block, int i) const;
    // octet i à partir du début du bloc, même au-delà de sa fin : la logique d'origine lit ainsi des tables dont le
    // nombre d'éléments dépasse la taille (zones du lieu 8, refus de « mettre » rangés un bloc trop loin)
    int beyond(int block, int i) const;

    // partie k d'une liste dont le bloc `counts` donne les nombres d'éléments : {premier, nombre}
    std::array<int, 2> section(int counts, int k) const;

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
    struct Noise { int text; std::vector<int> rooms; };           // bruits, et lieux d'où on les entend
    std::vector<Noise> noises(int half_hour) const;
    // images ajoutées au décor d'un lieu entre deux demi-heures incluses : {première, nombre}
    struct Extra { int from, to, image; };
    std::array<int, 2> extras(int room) const { return section(0x11C, room - 1); }
    Extra extra(int id) const { return {byte(0x11D, id), byte(0x11E, id), byte(0x11F, id)}; }
    int lookout(int room) const { return byte(9, room - 1); }     // filature : d'où le joueur surveille ce lieu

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
    // zones qu'une action sur cette zone active et désactive (n° de bloc)
    enum Effect { OnPress = 0x185, OnClose = 0x189, OnSearch = 0x18D, OnPut = 0x191, OnOpen = 0x195, OnTake = 0x199,
                  OnProbe = 0x19D, OnLift = 0x1A1, OnTurn = 0x1A5, OnDrop = 0x1A9 };
    std::vector<ZoneChange> effects(Effect action, int room, int zone) const;
    int toggle(int room, int zone) const;           // rang de la zone dans GameState::zone_on, -1 : toujours active
    struct Reply { int zone, text; };
    // réponses propres à certaines zones ; default_text : réponse des autres (-1 : le verbe ignore ces zones)
    std::vector<Reply> replies(Verb v, int room, bool scenery) const;
    int default_text(Verb v, bool scenery) const;
    // même réponse en valeur de la logique (narration, à partir de 1) et son rang dans la table, -1 : par défaut
    struct Answer { int text, index; };
    Answer reply(Verb v, bool scenery, int room, int zone) const;
    // messages qui empêchent une action sur une zone (n° de bloc) ; -1 : rien ne l'empêche
    enum Refusal { AlreadyClosed = 0x76, SearchClosed = 0x79, AlreadyOpen = 0x7C, PutClosed = 0x7F, HideRefused = 0xB4,
                   SearchRefused = 0xB7 };
    int refusal(Refusal action, int room, int zone) const;
    int box_key(int room, int zone, int half_hour) const;         // clef d'un meuble, -1 : aucune
    int openable(int room, int zone) const;         // rang de la zone dans openables(lieu), -1 : ne s'ouvre pas
    int first_openable(int room) const { return section(0x129, room - 1)[0]; }
    int first_takeable(int room) const { return section(0xC0, room - 1)[0]; }
    // zones qui s'ouvrent, dans l'ordre de GameState::open[lieu - 1]
    std::vector<int> openables(int room) const;
    bool opened_by(Verb v, int room, int zone) const;   // appuyer, soulever ou tourner ouvre cette zone
    struct Container { int zone, index; };              // index : GameState::containers ou hideouts
    std::vector<Container> containers(int room, bool scenery) const;
    struct Takeable { int zone, id, object; bool fixed; };   // id : GameState::takeables ; fixed : ne se prend pas
    std::vector<Takeable> takeables(int room) const;
    // Mettre : ce que la zone accepte (rang de sa réponse) face à la catégorie de l'objet
    enum Accepts { Nothing = 0xFF, Jars = 0xFE };
    int accepts(int reply_index) const { return byte(0x5D, reply_index); }
    int category(int object) const { return byte(0xC4, object); }
    int money(int object) const;                    // valeur d'un billet ou d'une liasse, 0 : objet ordinaire
    enum Sense { Touch = 0x1F6, Look = 0x1F7, Smell = 0x1F8 };
    int description(Sense s, int object) const { return word(s, object); }     // valeur de narration
    struct Document { int image, text; };           // image -1 : aucun ; text -1 : image seule
    Document document(int room, int zone) const;
    int observation(int room, int half_hour, bool hidden) const;   // « observer », -1 : rien de particulier
    // Ce qu'apprend un objet, un texte ou un endroit : questions et sujets (n° de bloc de la liste), indices
    struct Lesson { bool question; int id; };
    std::vector<Lesson> lessons(int list, int key, int detail = -1) const;
    struct Clue { int id, percent; };               // id : GameState::clue_seen
    std::vector<Clue> object_clues(int object) const;
    std::vector<Clue> text_clues(int text, int kind) const;       // kind : 2 narration ; marqués comme ceux des répliques
    std::vector<Clue> reply_clues(int reply) const;               // reply : valeur de la logique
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
    // Questionnaire final : premières questions, et une question (textes du groupe « questions ») ; suite -1 : aucune
    struct QuizQuestion { std::vector<int> answers; int right, points, if_right, if_wrong; };
    std::vector<int> quiz() const;
    QuizQuestion quiz_question(int question) const;
    // Les mêmes, en valeurs de la logique : rangs des règles d'une question dans GameState::rule_stage, et ce que chacune
    // demande à une étape (type 0 : contrainte seule)
    std::vector<int> rules_of(int question, int key) const;
    struct RuleStep { int type, key, said, pressure, reply; };
    std::optional<RuleStep> rule_step(int question, int rule, int stage) const;
    int question_rank(int question, int key) const;               // dans GameState::rule_reply, -1 : réponse fixe
    bool likes(int person, int object) const;       // cadeau qui le dispose à répondre
    int price(int person) const { return byte(0x0A, person); }    // somme qu'il accepte s'il est de bonne humeur

    // --- écran : clics simulés par le mode de test ---
    std::array<int, 2> person_click(int person) const;             // nom d'un personnage dans la lampe
    std::array<int, 2> question_click() const;                     // première ligne du menu qui s'ouvre alors

private:
    std::vector<uint8_t> data_;
    std::vector<size_t> starts_;
    std::vector<Rule> rules_;
    int key_in(int table, int room, int zone, int half_hour) const;
    void read_rules();
};

}  // namespace maupiti
