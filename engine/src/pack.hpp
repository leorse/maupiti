// Lecture du dossier de données préparé par extract.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "lankhor_image.hpp"
#include "logic_tables.hpp"
#include "state.hpp"

namespace maupiti {

using Palette = std::array<uint16_t, 16>;   // mots ST 0x0RGB

// Animation Atari d'un lieu (moteur $128C8 / $12CDE, docs/architecture.md §13). Le programme est une suite
// d'entrées (table d'images, délai entre deux images, pause après la table, répétitions) découpée en segments
// par des marqueurs ; chaque valeur de table = décalage dans l'espace de travail ((v & 0xFFF0) / 2 octets,
// 160 octets par ligne), ses 4 bits bas = piste d'ambiance + 1 à déclencher ($138).
struct Anim {
    struct Entry {
        int table = -1;                      // indice dans `tables` ; -1 = marqueur de fin de segment (FFFE)
        int delay = 0, pause = 0, repeat = 0;
    };
    std::vector<Entry> program;
    std::vector<uint16_t> tables;
    int x = 0, y = 0, width = 0, height = 0; // position et taille à l'écran
    int slot = 0;                            // rang dans l'entrée 3, sprites compris (bit de Room::movers)
    const Image* work = nullptr;             // espace de travail (320 pixels de large), dans Room::workspaces
    // pixel (x, y) de l'image de décalage `v` (valeur de table)
    uint8_t pixel(unsigned v, int x, int y) const {
        const unsigned b = (v & 0xFFF0) >> 1;
        const int wx = static_cast<int>(b % 160) / 8 * 16 + x, wy = static_cast<int>(b / 160) + y;
        if (!work || wx >= work->width || wy >= work->height) return 0;
        return work->pixels[static_cast<size_t>(wy) * work->width + wx];
    }
};

// Sprite du décor (entrée 3, types 2, 6 et 10 ; Atari $12A10) : 16 points de large, il suit un parcours
struct RoomSprite {
    static constexpr int kMarker = 0xFFFE;   // `delay` d'une entrée qui termine un segment
    struct Step {
        int delay = 0;                       // trames entre deux images
        int table = 0, start = -1;           // images : début de la table, 1re image (-1 : garder le rang courant)
        int dx = 0, dy = 0, count = 0;       // déplacement, nombre de déplacements - 1
        int period = 0;                      // images entre deux déplacements
    };
    struct Frame { int row = 0, sound = 0; };        // 1re ligne dans `rows` (-1 : fin de table), piste d'ambiance + 1
    bool loops = false;                      // recommence en fin de parcours (sinon disparaît)
    int x = 0, y = 0, height = 0, slot = 0;
    std::vector<Step> path;
    std::vector<Frame> frames;
    std::shared_ptr<const std::vector<std::array<uint8_t, 16>>> rows;    // images à la suite ; 16 = transparent
};

struct Room {
    int id = 0;
    int atari_archive = 0;
    Image image;                             // décor ; sa palette intégrée = palette C
    Palette pal_a{}, pal_b{};                // palettes A (vérifiée sur capture Atari) et B
    std::vector<Image> sprites;
    // animations du lieu (entrée 3 de l'archive Atari, pack/atari) : pour chacune, ses images, déjà placées
    // (visionneuse)
    std::vector<std::vector<Image>> anims;
    std::vector<Anim> programs;              // les mêmes avec leur programme, exécuté par le jeu
    std::vector<std::unique_ptr<Image>> workspaces;
    std::vector<RoomSprite> walkers;         // sprites qui se déplacent (oiseaux, gouttes, animaux…)
    std::vector<uint8_t> front;              // 320x200, 1 : premier plan, cache animations et sprites (vide : aucun)
    // éléments mobiles (portes secrètes, grilles, lumières) : pour chacun, ses animations (bit n = programs[n]),
    // et ses changements d'état selon l'heure (0 fermé, 1 ouvert ; + 2 : en montrant le mouvement)
    std::vector<unsigned> movers;
    struct Move { int half_hour, mover, state; };
    std::vector<Move> moves;
};


struct Glyph {
    int x = 0, w = 0, advance = 0;
};

struct Font {
    int height = 0;
    int atlas_width = 0;
    std::vector<Glyph> glyphs;               // glyphe n° i+1
    std::vector<uint8_t> bitmap;             // atlas_width*height, 0/1
};

class Pack {
public:
    explicit Pack(const std::filesystem::path& dir);

    const std::vector<Room>& rooms() const { return rooms_; }
    const Font& font8() const { return font8_; }
    const Font& font7() const { return font7_; }
    const std::vector<std::vector<uint8_t>>& texts() const { return texts_; }   // indices de glyphes
    const std::vector<Image>& frame() const { return frame_; }      // morceaux du cadre
    const Image& menubar() const { return menubar_; }
    const Image& title() const { return title_; }
    // lieu du paquet pour un n° de ressource décor de la logique (lieu logique - 1), -1 si inconnu
    int room_for_resource(int res) const;
    const GameState& start_state() const { return start_; }              // nouvelle partie (archive Atari 23)
    const LogicTables& tables() const { return tables_; }                // tables de la logique (archive Atari 9)

private:
    std::vector<Room> rooms_;
    Font font8_, font7_;
    std::vector<std::vector<uint8_t>> texts_;
    std::vector<Image> frame_;
    Image menubar_, title_;
    std::vector<std::pair<int, int>> lieux_;   // (ressource, lieu du paquet), d'après la table du chargeur
    GameState start_;
    LogicTables tables_;
};

std::vector<uint8_t> read_file(const std::filesystem::path& p);

}  // namespace maupiti
