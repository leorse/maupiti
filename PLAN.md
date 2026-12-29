# Plan de réécriture

Chaque étape produit un résultat vérifiable avant de passer à la suivante.

| Étape | Objet | État |
|---|---|---|
| 0 | Mise en place du dépôt, originaux en lecture seule, documentation | **fait** |
| 1 | Extraction des disquettes Atari ST (format Lankhor) | **fait** |
| 2 | Décodage des données PC | **fait** |
| 3 | Décodage des données Atari et comparaison PC / Atari | **fait** : images, textes, polices, sons numérisés, musique (pilote son et formats, docs/architecture.md §12) |
| 4 | Compréhension de la logique du jeu | **en cours** : architecture, API moteur, démarrage, interrogatoires complets (matrices, « Argumenter », objets : 445/450 répliques attribuées) ; reste la décompilation du reste de la logique Pascal (déplacements, objets, événements, fins) |
| 5 | Squelette du moteur C++20 / SDL | **fait** (visionneuse : lieux, éclairages, cadre, textes) |
| 6 | Reprogrammation du jeu, morceau par morceau | **en cours, jouable** : logique entièrement en C++, données des seules disquettes Atari (étape 8) ; reste à faire : voir « État de l'adaptation » |
| 7 | Son : **musique et bruitages Atari** (demande explicite), nouvelles voix | **en cours** : pilote son Atari réécrit en C++ ; ambiances des lieux, séquences horaires, jingles, bruitage de fouille déclenchés comme le moteur Atari ; voix des personnages (OGG) ; bruitages d'ambiance relancés par les animations ; reste quelques services son |
| 8 | Finitions (options, sous-titres, filtres) | à faire |
| 9 | Distribution (exe + assistant d'extraction) | **fait** : extraction par le moteur au premier lancement ; paquet sans données du jeu (`make dist-zip`, engine/README.md) |

## Feuille de route (décidée le 25 décembre 2026)

1. **Générique d'introduction** : **fait (25 décembre 2026)**. Script du programme de démarrage Atari exécuté
   tel quel (textes, titre, logo, dissolutions, attentes calées sur la partition) ; docs/architecture.md §16.
   Début vérifié sur Steem (8, 14, 21, 27 s) ; reste la suite des crédits (attentes en boucles de calcul,
   estimées à 18 cycles par tour).
2. **Deux éditions**, à choisir au lancement sur un **écran de choix** : **fait (29 décembre 2026)**, `engine/src/mode_choice.cpp`.
   Aussi possible : changer de voix dans la fenêtre de test (F9) ou par `--voix originales|ameliorees`.
   * **Originale** : identique à la version Atari, y compris les **voix d'origine** (synthèse par phonèmes,
     script phonétique et échantillons rejoués comme l'Atari) : voix **faites** (`face.cpp`).
   * **Refonte** : nouvelles voix (OGG), gameplay simplifié (actions proches fusionnées : sentir/sonder,
     regarder/fouiller…), éventuellement de nouvelles images.
3. **Combler les derniers écarts** entre l'originale et la refonte ; vérifier que le scénario est le même (une
   partie complète jusqu'aux fins dans les deux éditions).

## État de l'adaptation (23 décembre 2026)

Le moteur (`engine/build/maupiti.exe`) lance une nouvelle partie et se joue. (Au 23 décembre, la logique était
celle du jeu PC, exécutée telle quelle ; elle est réécrite en C++ depuis, voir l'étape 8.) Le moteur réécrit les services de `maup.exe` (affichage, son, souris) avec
les graphismes et les sons de la version Atari ST. Détail des services : `docs/architecture.md` §14.

### Fait
* **Affichage**
  * Écran de travail et écran affiché séparés, comme `maup.exe` : seuls les rectangles recopiés apparaissent.
  * Décors Atari, objets du décor (tiroir ouvert…), interface, objets, documents. Une image PC est remplacée par
    l'image de même rang dans l'archive Atari équivalente (`map.bin`).
  * Menus, panneaux (« Ca gaze » avec le pourcentage d'indices), barre de texte centrée, horloge.
  * Palettes selon l'heure calculées comme l'Atari (jour = palette de l'image, crépuscule, nuit, fondus par pas de
    5 minutes, horaires des intérieurs) ; palette propre de chaque document (lettre, journal).
  * Textes comme l'Atari : une seule police (7 lignes), coupure, centrage, justification (journal, questions vérifiés).
  * Couleurs passées par la logique converties de l'ordre VGA de `maup.exe` vers l'ordre Atari.
  * Animations des décors (ventilateur de la cabine…) : programme Atari exécuté à 50 Hz, image superposée seulement
    là où le décor est visible (pas sous un menu, un panneau ou une lettre).
  * Curseurs du jeu animés comme l'Atari (main, flèche, loupe, souris d'attente ; séquences et vitesses de la
    bibliothèque Atari), tirés de la planche Atari, et loupe ×2 de « regarder »
    (service 20) : vérifiée sur la casquette de la cabine contre Steem.
* **Scènes**
  * Fouille, lecture de documents, déplacements.
  * Interrogatoire : décor grisé, portrait, menus de questions.
  * Filature : carte de l'île, portraits, marqueurs qui avancent, temps qui passe.
* **Son** : pilote son Atari réécrit en C++, commandé comme le moteur Atari.
  * Arrivée dans un lieu : jeu de sons du lieu, ambiance, échantillon d'entrée.
  * Bruitage de chaque animation (ventilateur…) relancé à chaque cycle, comme sur Atari, tant qu'elle se voit.
  * Séquence de la banque du lieu selon l'heure (vagues et grincements de la cabine…).
  * Bruitages aux heures marquantes, bruitages d'ambiance au hasard.
  * Jingle (lettre…), coupé au retour au décor.
  * Bruitage de fouille 67 ou 68, coupé à la fin de la fouille.
  * Bruitages de la carte de filature.
* **Voix** : 450 répliques identifiées ; 445 attribuées à leur personnage ; une voix par personnage (OGG, Qwen « stable »),
  générées dans `voix/`.
* **Sauvegarde et reprise** d'une partie.

### À faire
* **Animations des décors** sur événement (portes, lampes, herses) et premier plan : fait (étape 8).
* **Animation des personnages** en interrogatoire (bouche, yeux), synchronisée avec les voix : fait (étape 8).
* **Transitions** d'écran (fondus, cadres, trames) et évanouissement : fait (étape 8).
* **Pauses de la logique** (services 49 et 51) : fait (étape 8).
* **Principe (décision du 23 décembre 2026)** : comportement identique à la version Atari ; la version PC n'est plus
  une référence. Chaque service doit reproduire ce que fait l'Atari.
* **Texte à l'écran**
  * Autres écrans de texte à comparer avec l'Atari (menus, panneaux, lettre).
  * Chevauchement dans le menu des questions.
* **Son**
  * Bruitages des autres événements à faire correspondre avec ceux du programme Atari (archive 6).
  * Les bruitages ajoutés restent à vérifier à l'oreille.
* **Vérifications**
  * Graphismes Atari de tous les objets et documents.
  * 5 répliques sans personnage.
  * Une partie complète, jusqu'aux fins.
* **Étape 8** : options, sous-titres, filtres d'affichage.
* **Étape 9** (faite) : distribuable sans données (`make dist-zip`), extraction au premier lancement (`engine/src/extract.cpp`).

## Étape 1 — résultat
* `tools/extract_atari.py` : 603 entrées extraites (set1), 317/317 pistes saines.
* Deux éditions comparées : 592/603 entrées identiques.

## Étape 2 — résultat
* `tools/extract_pc.py` : 511 images, 1589 textes, 2 polices, script
  phonétique, 29 morceaux AdLib + 28 banques d'instruments.

## Étape 3 — résultat
* `tools/convert_atari.py` : 611 images Atari en PNG, 134 sons numérisés en
  WAV, correspondance des 33 lieux Atari avec les lieux PC, page
  `compare.html`.
* Police du jeu décodée ; tous les glyphes des textes identifiés.
* Musique Atari : ressources `CO` (partitions YM2149) et décodeur localisés.
* Textes et script phonétique identiques sur les deux versions.

## Étape 4 — résultat du premier passage (`docs/architecture.md`)
* Le jeu PC = **logique en Turbo Pascal** (`MAUPITI1.EXE`, résident) +
  **moteur en Turbo C** (`maup.exe`), reliés par `int 0xFE` : **51 services**
  (rôle établi pour une vingtaine : accès mémoire big-endian, textes, voix,
  hasard, musique, attente d'action…).
* `MAUPITI1.EXE` décompressé (LZEXE) : ~180 fonctions de logique.
* Interrogatoires et voix localisés (`docs/architecture.md` §6) : écran
  d'interrogatoire `0x8A43`, fonction « dire » `0x1773`, moteur de règles
  `0x63A3`, table des 9 hauteurs de voix (= 9 personnages dans l'ordre du menu).
* **Oracle** (`tools/emu/`) : la logique d'origine s'exécute dans l'émulateur (chargement
  des blocs de données, état de départ `SAUP.MAU`, horloge simulée) jusqu'à la boucle
  d'attente d'une action du joueur. Format du bloc « logique » décodé
  (`tools/maupiti/pc/logic.py`). Clics injectés, menus d'interrogatoire parcourus :
  **389 répliques sur 450 attribuées** (955 couples personnage/réplique) : l'oracle, puis la lecture directe des
  matrices de la logique (`tools/maupiti/pc/dialogues.py`, bloc 135 = réactions aux objets). Reste 61 répliques
  produites par les blocs de règles (types 1 à 5 du moteur 0x63A3) à décoder.
* Reste : **émulateur oracle** (unicorn) complet qui
  exécute la logique d'origine pour dresser (locuteur, sujet, réplique) puis
  servir de test à la réécriture ; données « logique », état initial, sauvegardes.

## Étape 5 — résultat
* `engine/` (C++20, SDL2, Makefile MSYS2) : décodeur d'images natif,
  paquet de données (`tools/build_pack.py`), écran 320×200 mis à l'échelle,
  cadre de l'interface, police et textes d'origine, jour/soir/nuit.
* Test : `tools/tests/test_engine_decoder.py` — les 350 images décodées par le
  moteur sont identiques, pixel pour pixel, à la référence Python.
* SDL2 au lieu de SDL3 (déjà installé) ; passage à SDL3 possible plus tard.

## Étape 7 — POC voix
* `tools/tts/generate.py` : génération des voix à l'avance (Piper, voix
  neuronales hors ligne ; ou voix Windows), régénération incrémentale.
* Moteur : lecture de la réplique du texte affiché (`src/audio.*`).
* Comparatif de 5 moteurs (24 voix) sur les textes 1379–1383, choix dans la
  barre d'outils du moteur, contrôle Whisper (`tools/tts/check.py`) ;
  retenu : Qwen3-TTS « stable » (voix décrite une fois puis clonée).
* Répliques parlées identifiées : textes 1138–1587 = les 450 répliques du
  script phonétique d'origine, dans l'ordre (`tools/tts/lines.py`). Le reste
  (interface, narrateur, documents, quiz) n'est pas lu.
* Personnages et brouillon de prononciation : `docs/personnages.md` ;
  catalogue des sons générés : `out/tts/catalogue.md` (`tools/tts/catalog.py`).
* Reste (après l'étape 4) : locuteur de chaque réplique, une voix par
  personnage, lexique de prononciation, génération complète et contrôle.

## Étape 8 — tout Atari, tout en C++ (décidé le 27/12/2026)
But : les seules disquettes Atari, sans fichier PC ni émulation (logique 8086, pilote de son 68000).
* **Fait** : état de départ (archive 23), temps et éclairage (l'unité est la demi-heure : la nuit tombait trop tôt),
  lecture de toutes les tables de la logique (archive 9), mode de test (F9, voir `engine/README.md`) ;
  déplacements (`engine/src/travel.cpp` : menu « Aller », choix sur écran, portes à clef, marée, objets volés,
  tiroirs laissés ouverts), comparés à l'original sur 614 trajets, sans différence ;
  actions, objets, inventaire, fouille et bénitiers (`actions.cpp`, `search.cpp`, `events.cpp`), comparés de même ;
  éléments animés et sprites mobiles du décor (entrée 3, types 0, 2, 6, 10 et 14) ;
  emplois du temps, événements de chaque demi-heure, panneau de droite (`schedule.cpp`) et filatures (`tail.cpp`),
  comparés de même ;
  interrogatoires (`talk.cpp`), comparés de même, règle par règle ;
  énigmes, dangers, piano, questionnaire et fins (`endings.cpp`), comparés de même ;
  barre de menus (ouverture au survol) et sauvegarde au format Atari (`menus.cpp`), comparés de même ;
  dessin des lieux (`scene.cpp`), documents et messages codés (`documents.cpp`), comparés de même ;
  démarrage (`startup.cpp`), textes, tables et images lus sur les seules disquettes Atari ;
  pilote de son (`sound_driver.cpp`, `atari_sound.cpp`), comparé au programme 68000 tic par tic, sans différence ;
  visage des personnages qui parlent (`face.cpp`), comparé au programme 68000, sans différence, et calé sur les voix ;
  transitions d'écran (`screen_effect.cpp`), comparées au programme 68000 étape par étape, sans différence ;
  pauses du jeu et cadence de l'horloge relevées dans le programme Atari ;
  voix d'origine (synthèse par phonèmes), comparées échantillon par échantillon, sans différence ;
  animations des décors, à l'heure et sur action du joueur, comparées au programme 68000 trame par trame, sans différence.
  retrait des émulateurs (8086, Musashi, unicorn), de la lecture de la version PC et de ses outils ; les contrôles
  comparent désormais le jeu à des empreintes relevées juste avant (`engine/controles/`, docs/architecture.md § 18).
* **Fait** : écran de choix des voix au lancement, message si les disquettes manquent (`data/maupiti`), disquettes `.STX` lues aussi dans un `.zip`.
