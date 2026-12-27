// Journal de plantage : un accès mémoire invalide (ou une exception non rattrapée) écrit
// maupiti_crash.log à côté de l'exécutable, puisque la console n'est pas visible en jeu.
#pragma once
#include <string>

namespace maupiti {
void install_crash_log();
void crash_note(const std::string& what);   // ajoute une ligne au journal (erreur rattrapée)
}  // namespace maupiti
