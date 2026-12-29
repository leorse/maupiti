// Écran montré quand il manque les disquettes Atari. Rien du jeu n'est encore lisible, pas même sa police :
// il a la sienne (disk_screen.cpp).
#pragma once

#include <SDL.h>

#include <functional>
#include <string>

#include "screen.hpp"

namespace maupiti {

// Fenêtre du jeu et son rendu, gardés du premier écran à la fin (un second rendu sur la même fenêtre resterait figé)
struct GameWindow {
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
};
GameWindow open_game_window();                      // après SDL_Init ; lève std::runtime_error

// Texte UTF-8 centré, coupé entre les mots ; '\n' : paragraphe suivant
void draw_message(Screen& scr, const std::string& text);

// Montre `text` et appelle `ready` chaque seconde, jusqu'à ce qu'il rende vrai (les disquettes sont là) ;
// il peut changer le texte montré.
// Rend la fenêtre, que la partie reprend ; vide si le joueur l'a fermée.
GameWindow wait_for_disks(std::string text, const std::function<bool(std::string& text)>& ready);

}  // namespace maupiti
