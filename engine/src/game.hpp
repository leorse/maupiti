// Partie en cours : logique du jeu (startup.cpp, scene.cpp, talk.cpp…) et services du moteur qui tiennent l'écran, le son
// et la souris, avec les données Atari (docs/architecture.md §14, §15).
#pragma once

#include <algorithm>
#include <array>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "face.hpp"
#include "logic/bridge.hpp"
#include "logic/host.hpp"
#include "pack.hpp"
#include "screen.hpp"
#include "screen_effect.hpp"
#include "state.hpp"

namespace maupiti {

class AtariMusic;

class Game {
public:
    Game(const Pack& pack, const std::filesystem::path& pack_dir, AtariMusic* music);
    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }

    bool start();                                   // démarre la logique (jusqu'à sa boucle principale)
    void update(uint32_t elapsed_ms);               // horloge (18,2 Hz) et une tranche d'exécution
    void click(int x, int y, int button = 1);
    // position de la souris (écran 320x200 ; x < 0 : hors de l'écran) : le curseur du jeu y est dessiné
    bool cursor_tick();
    void mouse(int x, int y) { mouse_x_ = x; mouse_y_ = y; mouse_moved_ = x >= 0 && y >= 0; }   // -1 : hors de l'écran
    bool cursor_drawn() const { return cursor_hide_ == 0 && cursor_shape_ >= 0 && cursor_shape_ <= 8 && cursor_shape_ != 5; }
    void render(Screen& scr) const;                 // écran de travail avec la palette courante
    bool changed() { const bool c = changed_; changed_ = false; return c; }
    // état du jeu (DS:0x166, mots little-endian) : lieu, demi-heure (GameTime), pas de 5 minutes, forme
    std::array<int, 4> state() {
        std::array<int, 4> s{};
        for (int i = 0; i < 4; ++i) s[i] = host_.cpu().rw(host_.zone() + 2 * i);
        return s;
    }
    // voix : réplique k (texte 1138 + k) avec les paramètres du service 30 (hauteur…)
    std::function<void(int, const std::vector<uint16_t>&)> on_voice;
    std::function<bool()> voice_busy;               // vrai tant que la réplique est jouée
    std::function<const VoiceShape*()> voice_shape; // sons et silences de cette réplique (nullptr : pas de voix enregistrée)
    std::function<double()> voice_position;         // millisecondes déjà entendues
    // sauvegarde (services 35 et 11) : fichier ; load_save = reprendre la partie sauvegardée au démarrage
    std::filesystem::path save_file = "sauvegardes/partie.mau";
    bool load_save = true;
    // trace des services non encore écrits (diagnostic)
    std::map<int, int> unknown_services;
    logic::Host& host() { return host_; }           // diagnostic
    bool blocked() const { return markers_moving_ || speaking_ || in_transition(); }
    bool in_transition() const { return !effects_.empty(); }
    int time_scale = 1;                             // tests : accélération de l'horloge du jeu

    // --- mode de test (debug.cpp) ---
    std::optional<GameState> from;                  // état de départ au lieu d'une nouvelle partie (avant start())
    struct Summon { int half_hour, person, room; };
    std::vector<Summon> summons;                    // personnages convoqués (avant start())
    int interrogate = -1;                           // personne à interroger dès que possible (présente dans le lieu)
    bool clock_stopped = false;                     // le temps ne s'écoule plus
    bool original_logic = false;                    // contrôles : la logique d'origine joue (avant start())
    static inline std::filesystem::path reference;  // contrôles : MAUPITI1.EXE de la version PC
    bool transitions = true;                        // faux : écrans montrés d'un coup (contrôles)
    bool original_voice = false;                    // voix de synthèse de l'Atari (on_voice la joue), sinon enregistrée
    bool quick_speech = false;                      // contrôles : n'attend pas la fin des répliques
    bool moving_sprites = true;                     // sprites mobiles du décor (sans effet sur la partie)
    GameState live();                               // état courant de la partie
    void set_live(const GameState& s);
    struct Talk {                                   // interrogatoire en cours
        bool active = false, refuses = false;       // refuses : ne répond plus sans argent, coups ou objet
        int person = -1, question = 0, item = 0, text = -1, mood = 0, pressure = 0;
    };
    const Talk& talk() const { return talk_; }
    bool on_map() const { return markers_[1].shown; }                // filature en cours
    std::array<int, 2> mouse_position() const { return {mouse_x_, mouse_y_}; }

private:
    Talk talk_;
    void on_wait(uint16_t where, uint32_t frame);
    void read_talk(uint32_t frame);
    void find_talk();

    // --- dessin des lieux (scene.cpp) ---
    // groupes de textes : décalage dans la table des longueurs
    enum TextGroup { kInterfaceTexts = 0, kObjectNames = 0x1D6, kNarration = 0x276, kEndTexts = 0x63C, kObservations = 0x708,
                     kQuizTexts = 0x7D6, kReplyTexts = 0x8E4 };
    enum class Reveal { None, Later, Room };        // au joueur de voir le lieu ; Later : pas même la barre du haut
    void transition(int with_cursor, int mode, int effect, int x1, int y1, int x2, int y2);
    void erase(int x1, int y1, int x2, int y2);
    void say(int cursor, TextGroup group, int id, bool shown);
    void message(int id);
    void clear_text();
    void open_screen();
    void reveal_screen();
    void mouse_bounds(int x, int y, int x1, int y1, int x2, int y2);
    void free_mouse();
    void mouse_up();
    bool ground_used();
    void draw_ground();
    void draw_frame(bool whole);
    void panel(int id, bool menu);
    void close_panel();
    void leave_hiding();
    void set_palette();
    void grey_room();
    void prepare_screen(bool shown);
    void draw_room(Reveal reveal, bool entering = true, bool ground = true, int place = -1);
    void place_images(int place);
    void draw_openables();
    void draw_takeables(int place);
    std::array<int, 2> item_corner(int object) const;
    void draw_item(int object, uint32_t colours);
    void show_item(int object, bool shown);
    void show_item_on_paper(int object, bool page);
    void draw_portrait(int person);
    void draw_bruise(bool shown);
    void prepare_face(bool beaten);
    void start_lips(int reply, int pitch);
    void show_face(int picture);
    void draw_map(int person);
    // --- lecture des objets (documents.cpp) ---
    logic::Task<bool> read_object(int object, bool on_paper);
    void open_document(int image);
    void write_document(int id, int x, int y, int width, bool centred, uint8_t ink, int hidden = 0);
    void show_document();
    logic::Task<> leaf();
    logic::Task<> read_book(int book);
    std::vector<uint8_t> hidden_letters(const std::vector<uint8_t>& text, int hidden);
    // --- déplacements (travel.cpp) ---
    logic::Task<> travel(int exit);                 // ligne 0-5 du menu « Aller »
    enum class Pick { Zone, Background, Lens };     // fond seul (« lire », « se cacher »), loupe (« regarder »)
    logic::Task<bool> pick_zone(Pick what = Pick::Zone);
    logic::Task<> leave_room(GameState& s, int to);
    void end_with(int kind, int text);
    void set_cursor(int shape, int speed);
    int person_room(int half_hour, int person) const;             // avec les convocations du mode de test
    // --- actions et objets (actions.cpp) ---
    void begin_action(bool redraw_line = true);
    logic::Task<> clock_half_hour();
    logic::Task<bool> refuse(LogicTables::Refusal action, int zone);
    void redraw_room(bool ground);
    void load_image(int resource, int image);
    logic::Task<> wait_click(bool briefly);
    logic::Task<> press();
    logic::Task<> wait_action();
    logic::Task<> sleep();
    logic::Task<> close();
    logic::Task<> search();
    logic::Task<> read();
    logic::Task<> eat();
    logic::Task<> put();
    logic::Task<> observe();
    logic::Task<> open();
    logic::Task<> take();
    logic::Task<> look();
    logic::Task<> smell();
    logic::Task<> probe();
    logic::Task<> lift();
    logic::Task<> turn();
    void swap_bag();
    logic::Task<> hide_player();
    logic::Task<> drop();
    logic::Task<> examine_hand();
    logic::Task<> read_hand();
    int reply(Verb v, bool scenery, int zone, bool open_changes = false);
    bool locked();                                  // meuble fermé à clef, sans la clef
    void open_zone(int zone, LogicTables::Effect effect);
    void apply_effects(LogicTables::Effect effect, int zone);
    void draw_logic_image(uint32_t at, int right = 0, int down = 0, uint32_t colours = 0);     // colours : table de 16 couleurs
    uint32_t block_at(int n);                       // bloc des tables de la logique, en mémoire
    // image k d'une table de tailles : les images et leurs tailles sont encore celles que la logique d'origine a en
    // mémoire (seules tables qui diffèrent entre les deux versions)
    struct Slice { uint32_t offset, size; };
    Slice slice(int sizes, int k);
    void show_scene();                              // le décor de l'écran de travail, à l'écran
    void show_placed(int takeable);                 // l'objet remis à sa place réapparaît
    void set_glint(int slot, int takeable);
    void name_hand();
    void name_bag();
    void bank_sound(int n);                         // Atari $148 et $144
    void effect_sound(int n);
    // --- emploi du temps (schedule.cpp) ---
    struct Clock {
        bool now = false;                           // même si les 5 minutes ne sont pas écoulées
        bool hourly = false;                        // avec les événements de la demi-heure, même déjà entamée
        bool full_dial = false;                     // cadran à sa place, avec la date (sinon : interrogatoire)
        bool shown = false;                         // panneau et éclairage montrés aussitôt
        bool energy = false, energy_shown = false;  // forme redessinée
        bool extras = false;                        // suppléments du décor
        bool noises = false, again = false;         // bruits de la demi-heure ; again : même déjà entendus
    };
    static constexpr Clock kWholeClock{true, true, true, true, true, true, true, true, true};
    bool clock(Clock c);              // vrai : des bruits sont peut-être à entendre (hear_noises)
    logic::Task<> clock_and_noises(Clock c);
    void half_hour_events(const Clock& c);
    logic::Task<> hear_noises();
    void change_energy(int gain, bool drawn, bool shown = false);
    void show_present(bool shown);
    void show_dial(bool full, bool shown);
    void show_extras(bool once);
    void update_date();
    void label(int id, bool centred, int width, int x, int y, TextGroup group = kInterfaceTexts, int line_height = 8);
    void label_number(int value, int x, int y);
    void draw_interface(int k, int down = 0);
    // --- filatures (tail.cpp) ---
    enum class Tail { Over, Caught, Suspicious };
    logic::Task<Tail> tail(int person);
    logic::Task<> tail_from_menu(int person, uint32_t result);
    logic::Task<int> tail_choice();
    void leave_map();
    bool turns_round(int steps);
    int mark(int marker, int room, bool moving);
    void hide_marks();
    // --- interrogatoires (talk.cpp) ---
    struct Patch { int x1 = 0, y1 = 0, x2 = 0, y2 = 0; std::vector<uint8_t> pixels; };   // rectangle de l'écran de travail
    Patch keep(int x1, int y1, int x2, int y2) const;
    void put_back(const Patch& p, bool shown);
    struct Line { int x = 0, y = 0, id = -1; };     // ligne cliquable ; id -1 : absente
    void label(const Line& l, int width);
    void draw_panel(int style, int x, int y, int width);
    logic::Task<int> pick_line(const std::vector<Line>& lines, int width, int since);
    logic::Task<int> pick_note();
    logic::Task<int> pick_carried(int since, bool give);
    logic::Task<int> pick_amount(int since);
    struct Exchange {
        int person = 0, question = 0, key = 0, reply = 0;     // LogicTables::Question et sa clé, 0 : pas une question
        int mood = 0;                               // hostilité
        int refuses = 0;                            // ne répond pas (ou n'a encore fait qu'accueillir le joueur)
        int obliged = 0;                            // au-delà de 0x3E6 : ne refuse plus
        int hostile = 0;                            // le joueur a eu le dessous : refuse tout
        int since = 0;                              // début de l'interrogatoire
        bool can_refuse = true, gone = false;
    };
    struct Statement { int question = 0, key = 0, reply = 0; };
    enum class Means { Statement, Pressure };
    enum class Reason { None, Tailed, Wary };       // surpris à suivre le personnage, tout de suite ou auparavant
    logic::Task<> interrogate_person(int person, Reason reason);
    Exchange welcome(int person, Reason reason, bool intruding);
    logic::Task<bool> choose_question(Exchange& e);
    logic::Task<int> pick_question(const std::vector<Line>& lines, int width, const std::vector<Line>& titles, int title_width,
                                   const Line& heading, int heading_width, int since, bool with_cursor);
    std::vector<Line> hour_lines(std::vector<Line>& days) const;
    logic::Task<int> exchange(Exchange& e, int outcome);
    logic::Task<> speak(int reply, int person, bool on_screen = true);
    int apply_rule(const Exchange& e, Means means, const Statement& against, int pressure);
    int known_answer(int question, int key, int usual);
    void add_pressure(int n);
    void lose_confidence(int n);
    logic::Task<int> give(Exchange& e);
    logic::Task<int> show_object(Exchange& e);
    logic::Task<int> bribe(Exchange& e);
    logic::Task<int> threaten(Exchange& e);
    // --- barre de menus, sauvegarde (menus.cpp) ---
    enum class Titles { Main, Talk, Tail, Search, Book };
    logic::Task<> main_menu();
    void show_titles(Titles which);
    void show_hand();
    void show_action();
    std::vector<int> menu_texts(int block, int first, int count) const;
    void menu_list(const std::vector<int>& texts, TextGroup group, int x, int y, int on_left = 0, int style = 0, uint8_t ink = 0);
    int edge_tile(int place) const;
    void menu_lines(const std::vector<int>& texts, int base, int x, int y, int on_left, int style, uint8_t ink);
    void menu_number(int value, int x, int y, int style, uint8_t ink);
    bool save_game();
    bool load_game();                               // faux : pas de sauvegarde, on commence une nouvelle partie
    // --- déroulement et fins de la partie (endings.cpp) ---
    logic::Task<> run_game();                       // démarrage (startup.cpp), puis une partie après l'autre
    void lay_out_memory();
    logic::Task<> play_game();
    void begin_session();
    void enter_game(Reveal reveal, bool dial_shown);
    logic::Task<> lose_game();
    logic::Task<> wake_up();
    logic::Task<> act();
    logic::Task<> perform(bool self, int choice);
    static logic::Task<> nothing();
    logic::Task<> show_clues();
    logic::Task<Tail> meet(int person);
    logic::Task<> play_piano();
    logic::Task<> open_gate();
    logic::Task<bool> answer_quiz();
    logic::Task<> win_game();
    void empty_panel();
    void end_screen(int text);
    void draw_border();
    void clear_menu_bar();
    logic::Task<> pause(int frames);                // Atari $105D6 : n trames de 20 ms ; le décor continue de bouger
    logic::Task<> wait_tune();
    // étourdissement : l'image et son double qui tourne autour d'elle
    struct Swoon {
        struct Step { int dx, dy, fade; double ms; };
        std::vector<Step> steps;
        size_t at = 0;
        double elapsed = 0;
        bool waking = false;
        Palette palette{};
    };
    Swoon swoon_;
    logic::Task<> swoon(bool waking);
    void start_swoon(bool waking, const Palette& palette);
    Palette swoon_palette() const;
    bool swoon_step(uint32_t elapsed_ms);
    void render_swoon(Screen& scr) const;
    // --- fouille (search.cpp) ---
    enum class Place { Container, Hideout, Ground };
    int16_t& place(GameState& s, Place where, int index, int slot) const;
    logic::Task<> search_zone(int zone, bool scenery);
    logic::Task<> search_ground();
    logic::Task<int> object_dialog(Place where, int index, int slot);  // 0 : suivant (ou pris), 2 : arrêter
    void touch_mark(int marks, Place where, int index, int slot, int object, int& step);
    logic::Task<> look_closer(int object);
    // --- suites des actions (events.cpp) ---
    enum class Event { Open = 1, TurnScenery, Turn, Close, Put, Give, PutJar, PressScenery, Press, Read, Drop = 0xD,
                       Probe, Take };
    logic::Task<bool> event(Event kind, int zone, int extra = -1);     // faux : l'événement a déjà tout dit
    logic::Task<bool> read_document(int zone);
    logic::Task<bool> put_jar(int zone, int object);
    logic::Task<bool> pour_jar(int zone, int object);
    logic::Task<bool> turn_jar(int zone);
    logic::Task<bool> probe_jar(int zone);
    bool draw_jar(int zone);
    // variables de la logique d'origine (décalage dans son segment de données)
    uint32_t ds(int at) const { return host_.zone() - 0x166 + static_cast<uint32_t>(at); }
    uint8_t ds8(int at) { return host_.cpu().rb(ds(at)); }
    int ds16(int at) { return static_cast<int16_t>(host_.cpu().rw(ds(at))); }
    void set_ds8(int at, int v) { host_.cpu().wb(ds(at), static_cast<uint8_t>(v)); }
    void set_ds16(int at, int v) { host_.cpu().ww(ds(at), static_cast<uint16_t>(v)); }
    uint32_t ds32(int at) { return host_.cpu().rw(ds(at)) | static_cast<uint32_t>(host_.cpu().rw(ds(at + 2))) << 16; }
    void set_ds32(int at, uint32_t v) { set_ds16(at, lo(v)); set_ds16(at + 2, hi(v)); }
    static int hi(uint32_t a) { return static_cast<int>(a >> 16); }
    static int lo(uint32_t a) { return static_cast<int>(a & 0xFFFF); }
    int ticks() { return host_.be16(ds32(0xE0)); }  // horloge des actions
    void set_ticks(int t) { host_.set_be16(ds32(0xE0), static_cast<uint16_t>(t)); }
    // service du moteur, paramètres dans l'ordre où la logique les empile
    uint32_t call_service(int n, std::initializer_list<int> args) {
        std::vector<uint16_t> w(args.begin(), args.end());
        std::reverse(w.begin(), w.end());
        return service(n, w);
    }

    void summon_in_tables(uint32_t dest, uint32_t size);
    uint32_t service(int n, const std::vector<uint16_t>& w);
    void fill(int x1, int y1, int x2, int y2, uint8_t c);
    void line(int x0, int y0, int x1, int y1, uint8_t c);
    void plot(int x, int y, uint8_t c) {
        if (x >= 0 && y >= 0 && x < kScreenW && y < kScreenH) {
            work_[static_cast<size_t>(y) * kScreenW + x] = c;
            dirty_ = {std::min(dirty_[0], x), std::min(dirty_[1], y), std::max(dirty_[2], x), std::max(dirty_[3], y)};
        }
    }
    std::array<int, 4> dirty_{};
    // couleur passée par la logique : n° de couleur de maup.exe, dans son ordre VGA (4 bits inversés,
    // table 0A42:0EAF) -> n° de couleur Atari de nos images et palettes
    static uint8_t vga_color(int c) {
        static constexpr uint8_t kRev[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
        return kRev[c & 15];
    }                    // rectangle modifié (x1, y1, x2, y2)
    void draw_image(const Image& im, int dx, int dy, const uint8_t* colours = nullptr);
    // align (paramètre du service 9) : > 0 centré, < 0 justifié, 0 à gauche
    // police du texte : la version Atari n'en utilise qu'une, celle de 7 lignes (« Maup », archive 0, pointée par
    // $13F70 = $11202) ; la hauteur passée par la logique ne sert que d'espacement des lignes
    const Font& text_font() const { return pack_.font7(); }
    // hidden : message caché (documents.cpp), dont les lettres sont écrites en noir
    void text(int id, int x, int y, int width, int align, uint8_t color, int height, int hidden = 0);
    // glyphes donnés (texte n° id, ou nombre) ; box > 0 : centré verticalement dans une hauteur de box points
    void glyph_text(const std::vector<uint8_t>& glyphs, int x, int y, int width, int align, uint8_t color,
                    int height, int box = 0, const std::vector<uint8_t>& marks = {});
    std::array<int, 4> last_fill_{-1, -1, -1, -1};
    std::array<int, 4> last_panel_{-1, -1, -1, -1};  // dernier panneau (service 10) : x1, y1, x2, y2  // dernier rectangle effacé (service 13) : x1, y1, x2, y2
    uint32_t ptr(const std::vector<uint16_t>& w, size_t i) const {
        return i + 1 < w.size() ? (((static_cast<uint32_t>(w[i + 1]) << 16) | w[i]) & 0xFFFFF) : 0;
    }
    // blocs chargés en mémoire par la logique : adresse -> (ressource, sous-bloc, taille)
    struct Loaded {
        int id, sub;
        uint32_t size;
    };
    const Loaded* loaded_at(uint32_t addr, uint32_t* base) const;

    const Pack& pack_;
    logic::Host host_;
    logic::Bridge bridge_{host_};
    AtariMusic* music_;
    std::filesystem::path atari_dir_;
    bool ok_ = false;
    std::string error_;
    std::array<uint8_t, kScreenW * kScreenH> work_{};
    // écran affiché : maup.exe dessine dans l'écran de travail et n'en recopie que des rectangles (service 18,
    // ou services 8, 13, 14, 36, 39 appelés sans tampon) ; les états intermédiaires ne se voient pas
    std::array<uint8_t, kScreenW * kScreenH> screen_{};
    void flip(int x1, int y1, int x2, int y2);
    // Transitions d'écran : la logique dessine d'avance l'écran suivant (screen_) ; les effets sont joués l'un après
    // l'autre pendant qu'elle attend, et les sons demandés après un effet partent à leur tour
    struct Pending {
        std::optional<ScreenEffect> effect;
        std::function<void()> action;
        bool cursor = false;
        std::array<bool, 2> markers{};              // ce qui se voyait par-dessus l'écran
    };
    std::deque<Pending> effects_;
    double effect_ms_ = 0;
    EffectPatterns patterns_;
    Palette lit_{};                                 // couleurs de l'écran après les effets en attente ; pal_ : celles que veut la logique
    bool closed_ = false;                           // écran noirci par le cadre qui se ferme
    void screen_transition(int mode, int effect, ScreenEffect::Box box);
    bool effect_step(uint32_t elapsed_ms);          // vrai tant qu'un effet est en cours
    void after_effects(std::function<void()> action);
    void sound(std::function<void(AtariMusic&)> play);
    const ScreenEffect::Pixels& displayed() const { return effects_.empty() ? screen_ : effects_.front().effect->pixels(); }
    std::array<uint8_t, kScreenW * 64> skin_{};     // planche des tuiles de menus (64 premières lignes, service 23)
    uint32_t ticks_ = 0;                            // compteur d'interruptions (choix des tuiles de bord)
    int text_width(int id, int height) const;
    void menu_bar(int x, int y, int width, int style, int tile);
    Palette pal_{};
    std::array<Palette, 3> pal_set_{};              // palettes A, B, C de l'écran courant (choisies selon l'heure)
    bool pal_set_ok_ = false;
    std::vector<Image> atari_entry(int arc, int entry) const;
    std::vector<uint8_t> atari_map_;
    std::map<std::pair<int, int>, std::vector<Image>> atari_cache_;
    // marqueurs de la carte (service 17) : formes 7 et 8 du curseur, dessinées à l'écran par-dessus l'image
    struct Marker {
        bool shown = false, pending = false;
        double x = 0, y = 0;
        int tx = 0, ty = 0;
    };
    std::array<Marker, 2> markers_{};
    bool markers_moving_ = false;
    // curseur (maup.exe : forme [0xA6], compteur d'affichage [0x656] : visible à 0) ; animation de la
    // bibliothèque Atari : rang dans la séquence de la forme ($12F0A), compteur de trames ($12F0E), vitesse
    int cursor_shape_ = 3, cursor_hide_ = 0;
    int cursor_step_ = 0, cursor_count_ = 0, cursor_speed_ = 5, cursor_image_ = 5;
    int mouse_x_ = -1, mouse_y_ = -1;
    bool mouse_moved_ = false;
    bool changed_ = true;
    double tick_acc_ = 0;
    // animations du décor Atari ($12CDE, une étape par trame à 50 Hz) : l'écran de travail garde l'image de
    // départ (les sauvegardes de rectangles de la logique restent cohérentes) ; l'image courante est superposée
    // au rendu là où l'écran montre encore cette image de départ (pas sous un menu ou un panneau)
    struct AnimRun {
        const Anim* a = nullptr;
        size_t entry = 0, loop = 1;                 // entrée courante, entrée de reprise en fin de segment
        int table = 0, cur = 0;                     // début de la table courante, image suivante
        int c1 = 0, r1 = 0, c2 = 0, r2 = 0, c3 = 0, r3 = 0;   // délai, pause, répétitions (compteur, valeur)
        unsigned frame = 0;                         // valeur de table affichée
        std::vector<uint8_t> base;                  // image de départ, telle que dessinée dans l'écran de travail
        int clip[4] = {0, 0, 0, 0};                 // rectangle du décor (x1, y1, x2, y2 exclus) : l'animation n'en sort pas
    };
    std::vector<AnimRun> anims_;
    // sprites mobiles du décor (Atari $12D9A pour une étape, $10AC6 pour le dessin)
    struct Walker {
        const RoomSprite* s = nullptr;
        std::vector<RoomSprite::Step> path;         // copie : la cadence du lieu 19 dépend de l'heure
        size_t entry = 0, loop = 0;                 // entrée courante, début du segment
        int table = 0, cur = 0, x = 0, y = 0;
        int delay = 0, period = 0, count = 0;
        bool alive = true;
    };
    std::vector<Walker> walkers_;
    std::vector<uint8_t> scene_;                    // décor seul, tel que dessiné : là où l'écran le montre encore
    void walker_load(Walker& k, size_t entry);
    bool walker_step(Walker& k);
    bool scene_shown() const;                       // le décor est à l'écran (ni carte, ni document, ni interrogatoire)
    double anim_acc_ = 0;
    friend struct DecorCheck;                       // decor_check.cpp
    void start_decor(int room, int resource);
    void start_anims(const Room& r);
    void anim_load(AnimRun& run, size_t entry);
    // éléments mobiles du décor (Atari $10DB8, $10E30, $10EF0) : état et heure du dernier changement par le joueur,
    // gardés d'une visite à l'autre pour les lieux de la table $10E54
    struct Mover { int state = 0, half_hour = 0; };
    std::array<std::array<Mover, 10>, 32> movers_{};
    int movers_hour_ = 0;
    static int kept_movers(int resource);           // rang dans movers_, -1 : rien n'est gardé
    void place_movers();                            // à l'entrée dans le lieu
    void move_with_time(int half_hour, int step);
    void toggle_mover(int mover);                   // service 50
    void run_segment(int mover, int segment, bool chained = true);
    int decor_step();                               // une trame ($12C98) ; nombre d'images qui changent
    bool anim_step(AnimRun& run);                   // vrai si l'image affichée change
    bool anim_block_shown(const AnimRun& run, int y, int bx) const;   // bloc de 16 pixels où superposer l'image
    std::map<uint32_t, Loaded> loaded_;
    std::map<int, int> room_of_resource_;           // ressource décor -> lieu du paquet (lieux.txt)
    int current_room_ = -1;
    int current_room_res_ = -1;                     // ressource PC du décor courant (service 24)
    // musique (services 45, 47, 48) : comme le moteur Atari ($BA48, $B88C)
    int music_context_ = -1;                        // [0x66B] : ressource du lieu, 0x1F carte, 0x20 interrogatoire
    bool cabin_started_ = false, cabin_jingle_ = false;
    int cabin_toggle_ = 0, map_cycle_ = 0, ff_cycle_ = 0, jingle_cycle_ = 0;
    void context_music();
    // service 46 (heure, à l'entrée dans un lieu) = Atari $BB12 : séquence de la banque du lieu selon l'heure,
    // bruitages des heures marquantes, bruitages d'ambiance au hasard
    void hour_sound(int half_hours);
    int room_code_ = -1;                            // banque de sons du lieu (table $BAF0, après -0x14), -1 : aucune
    std::array<bool, 5> special_done_{};            // heures marquantes déjà sonnées ($10E97)
    bool sample83_done_ = false;                    // $10E96
    int random_fx_ = -1;                            // $BC5C
    bool search_sound_ = false;                     // bruitage de fouille en cours (entre les deux effacements du cadran)
    bool jingle_on_ = false;                        // jingle (lettre…) en cours : coupé au retour au décor
    void stop_effects();                            // Atari $17E : arrête les bruitages, garde l'ambiance
    uint32_t rng_ = 12345;
    bool speaking_ = false, frozen_ = false;        // frozen_ : réplique d'origine, la musique et le compteur sont arrêtés
    // visage de celui qui parle (Atari $120C2, $BEA4)
    FacePictures face_;
    std::optional<PhoneticScript> script_;          // lu à la première réplique
    LipSync lips_;
    int expressions_ = -1;                          // suite d'expressions de la réplique qui vient ; -1 : le visage ne bouge pas
    int face_shown_ = 0;
    uint64_t clock_ms_ = 0, speak_start_ = 0, speak_min_ = 1500;
    int last_res_ = -1;                             // dernière ressource chargée
    uint32_t pal_mem_ = 0;                          // palette courante de la logique (adresse, service 42)
    uint32_t text_table_ = 0;                       // adresse de la table des longueurs des textes
    int text_base(uint32_t entry) const {           // n° du premier texte du groupe désigné par une entrée
        return text_table_ && entry >= text_table_ ? static_cast<int>((entry - text_table_) / 2) : 0;
    }
public:
    int interlocutor_ = -1;                         // personnage interrogé (service 26)
private:
};

}  // namespace maupiti
