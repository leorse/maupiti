// Démarrage : place des données en mémoire, chargement des tables et de l'interface, cadre, puis une partie après
// l'autre. Mêmes adresses que la logique d'origine (0xEF3C, 0x2722, 0x86D9), pour que les contrôles les comparent.
#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {
using namespace vars;

namespace {
constexpr uint32_t kDataZone = 0x40000;             // premières données ; pointeurs : mot haut, mot bas
constexpr int kTextLengths = 0x28, kLogicTables = 0x2A, kInterfaceImages = 0x27;                    // ressources
constexpr int kMenuBar = 1, kMenuTiles = 5, kHiddenPiece = 6, kLensPiece = 7, kGroundPiece = 8;     // entrées de l'interface
}  // namespace

void Game::lay_out_memory() {
    // variable qui désigne chaque zone, et distance de la zone suivante
    static constexpr struct { int pointer; uint32_t size; } kZones[] = {
        {0xA4, 0x6CE + 0x240 + 0x239E + 0x270C + 0x104A + 0x6A0 + 0x46C0},      // textes compressés (Pack les lit)
        {kTextTables, 0x1D6 + 0xA0 + 0x3C6 + 0xCC + 0xCE + 0x10E + 0x386},
        {kTables, 0xA39E}, {kShownPalette, 0x20}, {kWork, 0}, {0xD4, 0}, {kLens, 0x154}, {0xFC, 0x84}, {kGroundImage, 0x102},
        {kHiddenImage, 0}, {0xD8, 0x126}, {kInput, 0x16}, {kTicks, 4}, {kVoiceOption, 1}, {0x94, 1}, {kSubtitleOption, 2},
        {kBagNames, 0x0A}, {kHandName, 2}, {kGlintImage, 0x14}, {kGlintX, 0x0A}, {kGlintY, 0x0A}, {kPageTiles, 0x6E0},
        {kInterface, 0x11F8}, {0xE8, 0x280}, {kLoaded, 0x2134}, {kPalette, 0x1F68}, {kBuffer, 0x6D60}, {kOpenImages, 0x7918 - 0x6D60},
        {0xF0, 0x978E + 4}, {0xF4, 0}};
    uint32_t at = kDataZone;
    for (const auto& zone : kZones) {
        set_ds32(zone.pointer, at);
        at += zone.size;
    }
    set_ds32(kScreen, 0);
    set_ds32(0x9C, host_.zone());                   // état de la partie
}

logic::Task<> Game::run_game() {
    lay_out_memory();
    host_.load_resource(kTextLengths, 0, ds32(kTextTables));
    host_.load_resource(kLogicTables, 0, ds32(kTables));
    // les tailles des blocs, cumulées, deviennent leurs places
    const uint32_t tables = ds32(kTables);
    for (uint32_t k = 1, count = host_.be16(tables) / 2u; k < count; ++k)
        host_.set_be16(tables + 2 * k, static_cast<uint16_t>(host_.be16(tables + 2 * k - 2) + host_.be16(tables + 2 * k)));
    const std::pair<int, int> pieces[] = {{0, kInterface}, {kLensPiece, kLens}, {kGroundPiece, kGroundImage}, {kMenuTiles, kLoaded}};
    for (const auto& [entry, pointer] : pieces) host_.load_resource(kInterfaceImages, entry, ds32(pointer));
    draw_logic_image(ds32(kLoaded));                // planche des tuiles et des curseurs, que la souris garde
    host_.load_resource(kInterfaceImages, kHiddenPiece, ds32(kHiddenImage));
    free_mouse();
    const uint32_t images = ds32(kOpenImages), palette = ds32(kPalette), work = ds32(kWork), input = ds32(kInput);
    call_service(23, {hi(images), lo(images), hi(palette), lo(palette), 0, 0, hi(work), lo(work), hi(work), lo(work), hi(input), lo(input)});
    host_.load_resource(kInterfaceImages, kMenuBar, ds32(kLoaded));
    draw_logic_image(ds32(kLoaded));
    const uint32_t tiles = ds32(kPageTiles);        // barre vide, que clear_menu_bar remet
    call_service(36, {0, 0, 0, 0, hi(tiles), lo(tiles), 0, 0, 0, 0, 0, 0x13F, 0, 0x0A});
    erase(0, 0, 0x13F, 0xC7);
    for (int k = 5; k <= 0x0D; ++k)
        if (k != 8 && slice(0xEC, k).size) draw_interface(k);
    while (true) co_await play_game();
}

}  // namespace maupiti
