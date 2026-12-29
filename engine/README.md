# Moteur

C++20 et SDL2. État : visionneuse (étape 5 du plan) — lieux Atari avec leurs
trois éclairages, cadre de l'interface, textes avec la police d'origine.

## Construire (MSYS2, environnement UCRT64)

```sh
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-SDL2 make
cd engine && make
```

## Lancer

```sh
engine/build/maupiti.exe                                  # données dans data/, originaux dans originals/
engine/build/maupiti.exe --data DIR --originals DIR2      # autres dossiers
engine/build/maupiti.exe --extract                        # prépare les données si besoin et quitte
```

Au lancement, le moteur vérifie le dossier de données (`data` par défaut) : si tous les fichiers
listés dans `data/fichiers.txt` sont là, à la bonne taille, il démarre ; sinon il les extrait (moins
d'une seconde) des fichiers d'origine. Ceux-ci sont cherchés, sous-dossiers compris, dans le dossier
de données, dans `originals/`, puis dans `originals/` à côté de l'exe ; `--originals` remplace cette liste.
Il faut les deux disquettes Atari `.STX` (reconnues à leur contenu ; s'il y en a plusieurs jeux, le moins abîmé
est pris), et rien d'autre. Python n'est pas nécessaire. `--pack` reste accepté pour `--data`.

Touches : ←/→ lieu, 1/2/3 palette A/B/C (A par défaut : vérifiée sur une capture Atari), ↑/↓ texte, S sprites
(premier état / dernier état / tous / aucun), A proportions 4:3 ou pixels carrés,
T écran titre, V voix oui/non, R rejouer, PgPréc/PgSuiv ±10 textes,
Tab/Maj+Tab voix, E style d'intonation, Espace jouer, H barre d'outils
(cliquable : texte, voix, style, JOUER),
F11 ou Alt+Entrée plein écran, Échap quitter.

## Mode de test

F9 (ou `--test` au lancement) ouvre une seconde fenêtre à côté du jeu :

- en haut : heure, lieu, confiance, forme, argent, indices (modifiables), arrêt du temps, blocage de la confiance
  et de la forme, ouverture de toutes les questions ;
- **ALLER** : régler l'heure puis cliquer sur un lieu ; la liste montre qui s'y trouve à cette heure et les dangers.
  La partie redémarre à cet endroit ; ce que l'on porte et ce que l'on sait est gardé, même en revenant en arrière ;
- **LIEU** : les sorties (durée, fatigue, porte fermée à clef, danger), ce qui s'ouvre, se fouille (contenu), se prend, change avec l'heure, et pour chaque action les zones qui
  ont une réponse. Survoler une zone dans le jeu, ou cliquer sur une ligne, donne la réponse de chaque action ;
- **INTERROGER** : interroger n'importe qui sur place, avec confiance, hostilité, question, réplique et façon de lui
  faire dire autre chose ;
- **REPLIQUES** : toutes les répliques d'un personnage ; un clic la dit et l'affiche en entier.

F10 dessine les zones cliquables sur le jeu : vert = s'ouvre, bleu = se fouille, jaune = objet à prendre,
blanc = autre mobilier, gris = fond.

```sh
maupiti --test --lieu 6 --heure 14:30              # lieu 1-30, heure [31-|1-]HH:MM
maupiti --test --heure 1-09:00 --interroger 0      # personnage 0-8, dans l'ordre du menu
maupiti --test --lieu 6 --screenshot partie F.bmp  # capture le jeu et les quatre onglets (F_test1…4.bmp)
```

Voix (POC) : générer d'abord les WAV avec `tools/tts/generate.py` dans
`data/voice/` (voir `tools/tts/README.md`). `--say N` joue la voix du texte N.

Affichage : les décors Atari ont des « réserves » peintes en noir, couvertes
par les sprites ; chaque emplacement a plusieurs états (porte ouverte/fermée…) ; la
visionneuse montre le premier ou le dernier (le vrai choix dépendra de l'état
du jeu, étape 6 ; les éléments animés comme le ventilateur viendront aussi
de la logique). L'image est
affichée en 4:3, comme sur un moniteur de l'époque (pixels 1:1,2).

## Tests

```sh
engine/build/maupiti.exe --dump-indices out/test_idx
python tools/tests/test_engine_decoder.py data out/test_idx
```

## Organisation

| Fichier | Rôle |
|---|---|
| `src/lankhor_image.*` | décodeur d'images Lankhor (dérivé de ScummVM, GPL v3+) |
| `src/originals.*` | lecture des disquettes STX et de leurs archives (et de LZEXE, pour les contrôles) |
| `src/extract.*` | extraction au lancement : originaux -> dossier de données |
| `src/pack.*` | lecture du dossier de données |
| `src/screen.*` | écran logique 320×200, palettes ST, texte, capture BMP |
| `src/audio.*` | lecture des voix (WAV, conversion SDL) |
| `src/game.*`, `src/state.*`, `src/logic_tables.*` | partie en cours, état du jeu, tables de la logique |
| `src/startup.cpp` | démarrage |
| `src/scene.cpp`, `src/documents.cpp`, `src/menus.cpp` | dessin des lieux et des objets, documents, menus et sauvegarde |
| `src/travel.cpp`, `src/actions.cpp`, `src/search.cpp`, `src/events.cpp` | déplacements, actions, fouille, conséquences |
| `src/schedule.cpp`, `src/tail.cpp`, `src/talk.cpp`, `src/endings.cpp` | emploi du temps, filatures, interrogatoires, énigmes et fins |
| `src/travel_check.*` | contrôles : réécriture et original joués côte à côte |
| `src/main.cpp` | fenêtre SDL, boucle, visionneuse |

## Voix des personnages

Si `voix/personnages/` et `voix/speakers.txt` existent (ou, à défaut, `data/voice_chars/` et `data/speakers.txt`) (générés par `generer_voix.bat` et
`tools/emu/attribution.py`), la visionneuse lit pour chaque réplique (textes 1138-1587) la voix du
personnage : **Tab / Maj+Tab** ou les boutons − + de la barre changent de locuteur parmi ceux qui
peuvent la dire (« Maguy (1/3) »). Fichiers `.ogg` (OGG Vorbis, décodés par `third_party/stb_vorbis.c`, domaine public) ou `.wav` : si l'un manque, l'autre extension est essayée. Sans fichier : `voix/voix manquante.ogg`. Les autres textes
(interface, narrateur, documents) restent muets. **B** bascule vers les variantes de test (POC).
`maupiti --say 1139 [--speaker 0]` joue une réplique et quitte.

**Voix d'origine** : `--voix originales` (ou `ameliorees`, par défaut) choisit entre la synthèse vocale de l'Atari et les voix
enregistrées, aussi avec `--say`. En cours de partie : F9, bouton « voix originales / voix améliorées » ; le choix vaut dès la
réplique suivante, et pour l'onglet RÉPLIQUES.

## Démarrage

Sans option, le moteur s'ouvre sur l'écran titre Atari ; un clic ou une touche lance une **nouvelle
partie** comme l'original : état de départ de l'archive Atari 23, cabine du Brisban, panneau (lampe
« Vous êtes SEUL », forme, horloge à 10 h, AM 31.01), texte « Ça sent le roussi... », ouverture de l'écran comme sur Atari.
`--viewer` garde la visionneuse seule ; `--screenshot title|start F.bmp` capture ces écrans.
La musique (Atari) viendra avec l'étape 7.

## Musique et bruitages Atari, juke-box

Le moteur joue la musique et les bruitages de la version Atari ST avec le pilote son du jeu **réécrit en C++**
(`src/sound_driver.cpp` : partition, instruments, voix ; `src/atari_sound.cpp` : demandes du jeu et rendu ;
docs/architecture.md §12). Le programme d'origine n'est plus exécuté, sauf par les contrôles `--controle-sons P/N`, `--controle-visages P/N`, `--controle-voix P/N`, `--controle-decors P/N` et `--controle-transitions P/N`, où il
sert de référence (`src/atari_reference.cpp`, émulateur Musashi dans `third_party/musashi`, licence MIT).
Aucune conversion préalable : les archives Atari utiles (`data/atari/arcNN/`, `data/atari/map.bin`, extraites
au premier lancement) suffisent ; le rendu coûte moins de 1/1000 du temps réel.

* Écran titre : musique du titre ; nouvelle partie : musique du lieu (table du jeu, archive 0 en `$BAF0`).
* Navigateur de médias, une page par touche :
  * **F1** lieux (visionneuse : décors, palettes A/B/C, sprites, **animations** (touche N), textes, voix) ;
  * **F2** musiques (titre, banques 0-41, avec les lieux qui les jouent), **F3** bruitages (ambiances sonores des lieux, banques 42-75) :
    Haut/Bas choisir, Entrée jouer, Espace arrêter, clic pour jouer ;
  * **F4** sons numérisés (archive 61, 146 sons, décodés par le pilote ; +/- : fréquence de lecture) ;
  * **F5** sprites et images d'animation de chaque lieu (Haut/Bas lieu, Gauche/Droite image, Entrée : sur le décor) ;
  * **F6** personnages (portrait, grand portrait d'interrogatoire et ses morceaux d'animation) ;
  * **F7** objets de l'inventaire (archive 22) ; **F8** documents, scènes, carte de l'île, interface ;
  * pages d'images : P/O palette d'un autre lieu, 1-3 palette A/B/C, I palette intégrée oui/non. Les
    portraits et objets n'ont pas de palette propre (ils prennent celle du lieu affiché) ; par défaut, celle
    du lieu 2 (archive 24).
* Contrôle hors ligne : `maupiti --son titre|N|bN|sN fichier.wav [secondes]` (N : musique, bN : bruitage, sN : son numérisé, aN : ambiance du lieu de l'archive N).
* Capture : `--screenshot musiques|bruitages|page4 … page8 fichier.bmp` ; diagnostic : `--anims` (animations chargées par lieu).

## Partie

Après l'écran titre, un clic lance la partie (reprend la sauvegarde `sauvegardes/partie.mau` s'il y en a une ;
touche N : nouvelle partie ; `--partie FICHIER` : autre sauvegarde ; le mode de test écrit dans `sauvegardes/essai.mau`) : la logique est en C++, sans émulation. L'écran est tenu par les services réécrits (`src/game.cpp`), avec les décors,
la musique et les voix Atari / générées. Souris transmise à la logique (menus en haut, ouverts au survol : Dép,
Invent, Action, Self, Fic). F2-F8 restent disponibles (juke-box et médias).
Contrôles : `--screenshot partie f.bmp` (avec `MAUPITI_CLICKS="x,y;…"`, x négatif pour attendre, et `MAUPITI_ZONES="n;…"`
pour des changements de décor déjà faits), `--logique N trace.txt`, `--controle-trajets P/N`, `--controle-actions P/N` et
`--controle-actions-ciblees P/N`, `--controle-temps P/N`, `--controle-filatures P/N`,
`--controle-interrogatoires P/N`, `--controle-fins P/N`, `--controle-menus P/N`, `--controle-lieux P/N`, `--controle-sons P/N`, `--controle-visages P/N`, `--controle-transitions P/N`, `--controle-voix P/N`, `--controle-decors P/N` (partie P sur N : réécriture et logique d'origine jouées côte à côte, docs/architecture.md § 17 ; pour le développement : il faut
`MAUPITI1.EXE` de la version PC dans `originals/`, exécuté par le 8086 de `src/logic`),
`MAUPITI_HASARD=n` (tirages au sort d'une capture : change par exemple les transitions choisies),
`MAUPITI_DEBUG=1` (services non écrits et leurs paramètres).
