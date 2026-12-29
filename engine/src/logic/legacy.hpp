// Ce qui reste de la logique d'origine (MAUPITI1.EXE) dans sa réécriture : l'adresse de départ et celles
// de ses variables. Disparaîtra avec l'émulateur.
#pragma once

#include <cstdint>

namespace maupiti::legacy {

constexpr uint16_t kPlay = 0xEBC8;                  // une partie, du début à la fin : la seule fonction remplacée
// bruitages vides dans la version PC : l'Atari y joue une banque ($148) ou un bruitage ($144)
constexpr uint32_t kBankSound = 0x10C3E, kEffectSound = 0x10EA4;

// variables (DS)
constexpr int kLastMenu = 0x3E, kMenu = 0x40, kLastMenuLine = 0x42;
constexpr int kOpening = 0x60;                      // effet d'ouverture de l'écran, -1 : tiré au sort
constexpr int kShownPalette = 0xA0;                 // palette (pointeur)
constexpr int kMenuLine = 0x44, kLastButton = 0x56, kButton = 0x58, kLastAction = 0x5A, kAction = 0x5C;
constexpr int kLastTitle = 0x46, kTitle = 0x48, kLastArgument = 0x4A, kArgument = 0x4C;     // menu de l'interrogatoire
constexpr int kLastBookTitle = 0x52, kBookTitle = 0x54;                 // menu d'un livre
constexpr int kLastTailChoice = 0x4E, kTailChoice = 0x50;
constexpr int kShownDay = 0x62, kDay = 0x64, kNoonShown = 0x66, kHour = 0x68, kMinutes = 0x6A;
constexpr int kClockDebt = 0x6C;                    // temps à ajouter à l'horloge, 60 = 5 minutes
constexpr int kMouseX = 0x6E, kMouseY = 0x70, kLastX = 0x72, kLastY = 0x74, kFurniture = 0x78, kScenery = 0x7A;
constexpr int kEndText = 0x76, kEndKind = 0x86, kPresent = 0x7C, kContainer = 0x82, kFirstOpenable = 0x84;
constexpr int kSuspicious = 0x7E;                   // dernier personnage qui a surpris une filature
constexpr int kLastTalk = 0x80;                     // dernier personnage interrogé
constexpr int kPressure = 0x88;                     // contrainte exercée pendant l'interrogatoire
constexpr int kCursor = 0x8A;
constexpr int kRightClickUsed = 0x130, kWon = 0x132, kEnd = 0x133, kGameOver = 0x134, kKnockedOut = 0x135;
constexpr int kNoisesHeard = 0x136;
constexpr int kExtrasSeen = 0x144;
constexpr int kOwnerHere = 0x137;                   // le joueur est chez quelqu'un, qui est là
constexpr int kHidden = 0x138;
constexpr int kPianoReady = 0x139;                  // pied du piano tourné : il imprimera une feuille
constexpr int kFound = 0x13A;                       // contenu de ce qui est fouillé
// pointeurs (DS, 32 bits)
constexpr int kVoiceOption = 0x90, kSubtitleOption = 0x98;
constexpr int kPageTiles = 0x8C, kTextTables = 0xA8, kTables = 0xAC, kWork = 0xB0, kScreen = 0xB4, kPalette = 0xB8, kLoaded = 0xBC;
constexpr int kOpenImages = 0xC0, kClosedImages = 0xC4, kPlacedImages = 0xC8, kTakenImages = 0xCC, kGlints = 0xD0;
constexpr int kInterface = 0xE4;                    // images de l'interface
constexpr int kInput = 0xDC;                        // souris : bouton, position, bornes
constexpr int kTicks = 0xE0, kBuffer = 0xEC, kLens = 0xF8, kHiddenImage = 0x100, kGroundImage = 0x104, kBagNames = 0x108, kHandName = 0x10C;
constexpr int kGlintImage = 0x110, kGlintX = 0x114, kGlintY = 0x118;
constexpr int kOpenBase = 0x11C, kClosedBase = 0x120, kPlacedBase = 0x124, kTakenBase = 0x128, kGlintBase = 0x12C;

}  // namespace maupiti::legacy
