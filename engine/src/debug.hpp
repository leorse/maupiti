// Mode de test (F9) : fenêtre à part de la partie. Aller n'importe où à n'importe quelle heure, voir les zones et
// les actions possibles d'un lieu, interroger n'importe qui, parcourir toutes les répliques.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "game.hpp"
#include "pack.hpp"
#include "screen.hpp"

namespace maupiti {

class DebugPanel {
public:
    static constexpr int kWidth = 480, kHeight = 400;
    enum Tab { Go, Place, Talk, Lines };

    explicit DebugPanel(const Pack& pack);

    // relance la partie dans cet état ; interrogate : personne à interroger aussitôt (-1 : personne)
    std::function<void(const GameState&, const std::vector<Game::Summon>&, int interrogate)> restart;
    std::function<void(bool original)> set_voices;  // voix de l'original ou voix enregistrées
    std::function<void(int text, int person)> say;  // dit une réplique avec la voix du personnage

    void draw(Screen& scr, Game* game);             // game nul : pas de partie en cours
    void overlay(Screen& scr, Game& game) const;    // zones cliquables par-dessus l'écran du jeu
    void click(int x, int y);
    void wheel(int lines) { scroll_ -= 3 * lines; }
    void tick(Game& game);                          // valeurs bloquées ; à appeler avant chaque Game::update

    // État pour aller dans un lieu à un moment donné à partir de l'état actuel. Revenir en arrière repart de
    // l'état de départ, en gardant ce que le joueur porte, sait et a fait dire.
    GameState travel(const GameState& now, int room, GameTime when) const;
    void interview(const GameState& now, int person);
    void select(Tab t) { tab_ = t; scroll_ = 0; picked_ = {}; }
    void select_person(int p) { person_ = p; }
    void select_question(int q) { question_ = q; }

    bool show_zones = false;

private:
    using Glyphs = std::vector<uint8_t>;
    struct Button { int x1, y1, x2, y2; std::function<void()> action; };
    struct Line { Glyphs text; uint32_t color; std::function<void()> action; bool selected = false; };
    struct ZoneRef {
        int zone = -1;
        bool scenery = false;
        bool operator==(const ZoneRef&) const = default;
    };

    const Pack& pack_;
    std::vector<Button> buttons_;
    Tab tab_ = Go;
    int scroll_ = 0;
    std::optional<GameTime> target_;                // heure visée (absente : celle de la partie)
    int verb_ = -1;                                 // action affichée (-1 : ce qui change l'état du lieu)
    ZoneRef picked_;                                // zone choisie dans la liste
    int person_ = 0, question_ = LogicTables::Schedule, line_ = -1;
    std::optional<std::array<int, 2>> frozen_;      // confiance et énergie bloquées

    Glyphs text(int id) const;
    Glyphs join(const std::string& before, int id, const std::string& after = "") const;
    Glyphs room_name(int room) const;
    Glyphs objects(const std::array<int16_t, 5>& list) const;
    int button(Screen& scr, int x, int y, const std::string& label, bool on, std::function<void()> action);
    void write(Screen& scr, int x, int y, const Glyphs& g, uint32_t color, int width) const;
    int paragraph(Screen& scr, int y, const Glyphs& g, uint32_t color) const;
    void list(Screen& scr, int y1, int y2, const std::vector<Line>& lines);
    void draw_go(Screen& scr, Game& game, const GameState& s);
    void draw_place(Screen& scr, Game& game, const GameState& s);
    void draw_talk(Screen& scr, Game& game, const GameState& s);
    void draw_lines(Screen& scr);
    ZoneRef zone_at(const GameState& s, int x, int y) const;
    bool active(const GameState& s, int zone) const;    // zone du mobilier active dans l'état actuel
    std::vector<Line> effects(const GameState& s);
    void zone_details(Screen& scr, int y, const GameState& s, ZoneRef z) const;
};

}  // namespace maupiti
