# Architecture du jeu d'origine

> Notes de rétro-ingénierie, dans l'ordre où elles ont été prises. Les §§ 1 à 11 et 14 décrivent la version PC, qui a servi de
> point de départ ; le jeu ne lit plus que les disquettes Atari et n'exécute aucun programme d'origine. Les outils cités
> (`tools/emu`, `tools/re`, `tools/maupiti/pc`, `build_pack.py`), les émulateurs et les contrôles « Musashi » ont été retirés le
> 29/12/2026 (§ 18) ; ils restent dans l'historique git, au commit `424e1dd`.

## 1. Deux programmes

`MAUPITI.BAT` lance successivement :

```
maupiti1      (MAUPITI1.EXE)
maup %1       (maup.exe)
```

| Programme | Langage | Rôle |
|---|---|---|
| `MAUPITI1.EXE` | Turbo Pascal, compressé LZEXE 0.91 (70 Ko décompressé) | **logique du jeu**. Reste résident (`int 21h / AH=31h`) puis laisse la main à `maup.exe` |
| `maup.exe` | Turbo C 1988, non compressé (54 Ko) | **moteur** : vidéo (CGA/EGA/VGA/Hercules/Tandy/Amstrad), son (haut-parleur, AdLib, Sound Blaster), décompression, textes, voix, souris, clavier, fichiers |

C'est la même organisation que *Mortevielle* (logique en Pascal, rendu en
assembleur/C). La logique est **portée de la version Atari** : elle lit et
écrit directement des données big-endian du format ST via les services
mémoire du moteur (voir services 3-5, 31-33).

## 2. Liaison entre les deux : `int 0xFE`

`maup.exe` installe le gestionnaire de l'interruption `0xFE` (vecteur
0000:03F8 → `maup.exe` 0x0625) et range son segment de données en 0000:03C4.
`MAUPITI1.EXE` a laissé l'adresse de son point d'entrée en 0000:03C6 ;
`maup.exe` y saute après son initialisation.

Convention d'appel : la logique pousse ses paramètres, fait `mov cx, sp`,
`mov ax, <n° de service>`, `int 0FEh`. Le gestionnaire (0x0625) appelle
l'entrée `n` d'une table de sauts (0x0653, 8 octets par entrée). Le résultat
revient dans `DX:AX`. Chaque service a une enveloppe Pascal dans le segment
`0x10B8` de `MAUPITI1` (51 enveloppes pour 51 services).

## 3. Les 51 services du moteur

« pile » = octets de paramètres (valeur du `retf` de l'enveloppe Pascal) ;
« appels » = nombre d'appels depuis la logique. Les rôles marqués « ? » sont
des hypothèses tirées du code touché (fichiers, palette, son…).

| N° | Adresse | Pile | Appels | Rôle |
|---:|---|---:|---:|---|
| 1 | 05479 | 8 | 1 | ? (zone texte) |
| 2 | 05A38 | 0x34 | 2 | affichage d'un texte avec chargement (décodeur 5 bits) |
| 3 | 01259 | 4 | 144 | **lire un octet** en mémoire moteur (pointeur far) |
| 4 | 01273 | 4 | 112 | **lire un mot big-endian** |
| 5 | 0128C | 4 | 2 | **lire un long big-endian** |
| 6 | 054EC | 8 | 1 | ? |
| 7 | 01331 | 0 | 1 | adresse de base d'une zone de données partagée |
| 8 | 01BE6 | 0x10 | 3 | ? accès fichier |
| 9 | 057C3 | 0x38 | 12 | **affichage d'un texte** (décodeur 5 bits, mise en page, retour à la ligne) |
| 10 | 01A20 | 0x18 | 3 | ? accès fichier |
| 11 | 01E12 | 8 | 1 | ? accès fichier |
| 12 | 03887 | 8 | 23 | ? graphisme |
| 13 | 01C5A | 0x14 | 7 | ? accès fichier |
| 14 | 03EAA | 0x18 | 41 | ? chargement / affichage d'image (fichier, palette) |
| 15 | 05354 | 8 | 1 | ? |
| 16 | 03C92 | 8 | 3 | étourdissement (Atari `$FAA4`) : image dédoublée qui tourne et s'éteint, ou revient |
| 17 | 038C6 | 0x18 | 7 | **attente d'action** (souris, clavier) |
| 18 | 07AB8 | 0x24 | 1 | ? palette / fondu |
| 19 | 027F7 | 4 | 1 | œil au beurre noir du personnage frappé (§ 17) |
| 20 | 05D1F | 0x38 | 1 | ? texte + voix |
| 21 | 055D1 | 8 | 29 | **nombre aléatoire** entre deux bornes |
| 22 | 055EF | 0 | 84 | ? (le plus fréquent après la mémoire : boucle d'événements ?) |
| 23 | 0428C | 0x18 | 1 | ? |
| 24-27 | 02640… | | 1 chacun | ? images / palettes |
| 28 | 0135D | 0 | 1 | initialisation de la mémoire (allocations DOS) |
| 29 | 056ED | 0x18 | 5 | ? |
| 30 | 066ED | 0x28 | 1 | **voix** : préparation et lecture d'une réplique du script phonétique |
| 31 | 012AD | 8 | 0 | **écrire un octet** |
| 32 | 012C6 | 8 | 44 | **écrire un mot big-endian** |
| 33 | 012E0 | 8 | 5 | **écrire un long big-endian** |
| 34 | 05740 | 0x20 | 1 | ? |
| 35 | 01F39 | 8 | 1 | ? fichier (sauvegarde ?) |
| 36 | 01AC0 | 0x1C | 68 | ? |
| 37 | 0385F | 0 | 83 | ? |
| 38 | 01307 | 8 | 2 | taille d'une entrée dans une table d'offsets |
| 39 | 01CCD | 0x18 | 14 | ? fichier |
| 40-43 | 041D9… | | | ? chargements ; 43 (Atari `$101CE`) : relecture d'une partie enregistrée par les auteurs, sans effet |
| 44-50 | 07515… | 0-4 | 1-13 | **musique et bruitages** (chargement MUS.HUF / SND.HUF, lecture, arrêt) ; 44 (Atari `$B94C`) : air n du piano, banque 14 + n |
| 51 | 08039 | 4 | 11 | attendre n trames |

Ces 51 services forment la frontière à reproduire dans le nouveau moteur :
la logique portée appellera les mêmes fonctions, en C++.

## 4. Structure de `MAUPITI1.EXE`

Après décompression (`tools/re/unlzexe.py`) :

| Segment | Contenu |
|---|---|
| programme principal (0x0000–0xF210) | ~180 fonctions : la logique du jeu |
| 0x0F21 / 0x0F23 | bibliothèque d'exécution Turbo Pascal (514 appels) |
| 0x10B8 | enveloppes des 51 services `int 0xFE` (791 appels) |
| 0x10F1 | autre unité (70 appels) |

## 5. Suite de l'étape 4

1. Importer `maup.exe` et l'image décompressée de `MAUPITI1.EXE` dans Ghidra
   (x86 16 bits réel), appliquer les signatures Turbo C / Turbo Pascal.
2. Nommer les 51 services d'après leur code, puis remonter dans la logique.
3. Relier la logique aux données : bloc « logique » (G3/11, entrée 1 ;
   Atari archive 9), `SAUP.MAU` (état initial), fin des banques de sprites
   (zones), `DEMOFR.MAU` (démo, utile comme test automatique).
4. Rédiger le pseudo-code par sous-système : lieux et déplacements, actions,
   interrogatoires, horloge et événements, fins, sauvegardes.

Outils : `tools/re/disasm.py`, `tools/re/unlzexe.py`.

## 6. Interrogatoires et voix (étape 4, 2026-11-21)

Désassemblage de `MAUPITI1.EXE` décompressé : `python tools/re/unlzexe.py originals/pc/MAUPITI1.EXE out/re/maupiti1.exe`
puis `python tools/re/disasm.py x86img out/re/maupiti1.exe out/re/m1.asm` (adresses ci-dessous = image décompressée).

| Adresse | Rôle |
|---|---|
| `0x8A43` | **écran d'interrogatoire** (14 mots de paramètres, 1082 lignes) : zones cliquables du menu (sujets, « Répéter », « Questionner », « Argumenter »), boucle souris, horloge de 300 ticks sans réponse. 4 appelants : `0xB0BE`, `0xB840`, `0xB8EC`, `0xB91E` |
| `0x1773` | **dire une réplique** : `(locuteur 0..8, 4 longs…, réplique)`. Remplit une table de hauteurs (9 entrées) puis appelle le service 30 (voix) ; la hauteur est choisie par le locuteur |
| `0x63A3` | **moteur de règles** : recherche dans les tables de données (blocs `0xCA…0xE4` et `0x1EA…0x1F3`, 5 types) la réponse d'un personnage à un sujet |
| `0x5A97` | historique des répliques (pour « Répéter » : tables en `0x170` locuteur, `0x182` réplique) |

* **Table des hauteurs** (service 30, mot long par locuteur) :
  `+3, +3, +2, −1, 0, −2, −2, −1, −3`. Le locuteur est l'indice du personnage
  interrogé, dans l'ordre du menu (textes 78–86) :
  Maguy +3, Sue +3, Anita +2, Bruce −1, Roy 0, Chris −2, Bob −2, Anton −1, Juste −3.
  Les trois femmes ont bien les hauteurs les plus hautes et Juste (le vieux)
  la plus basse : l'hypothèse « indice = ordre du menu » est très plausible.
* **Numéro de réplique** : il est directement l'index du script phonétique
  (0 = texte 1138). Cas par défaut du code : 297, 362, 367, 375 et
  381/382 (tirage au hasard `381 + rand(0,1)`) = textes 1435, 1500, 1505,
  1513, 1519 et 1520, tous des phrases d'esquive (« Je n'ai rien à vous dire. »).
  Cela confirme l'alignement réplique k ↔ texte 1138 + k.
* Ce qui reste : le **moteur de règles** (`0x63A3`) donne à chaque couple
  (personnage, sujet) sa réponse ; son lecteur de tables n'est pas encore
  décodé. Pas besoin de tout décompiler : voir « Suite » ci-dessous.

### Suite proposée
Plutôt que décompiler à la main les ~180 fonctions, exécuter la vraie logique
dans un petit émulateur x86-16 (bibliothèque `unicorn`) dont les services
`int 0xFE` sont écrits en Python : l'émulateur sert d'**oracle** pour dresser
la liste (locuteur, sujet, réplique) en l'appelant pour chaque couple, et plus
tard pour **tester** la logique réécrite en C++ (étape 6) en comparant les
deux comportements.

## 7. Services graphiques, services de données, bloc « logique » (2026-11-21)

Lecture de `maup.exe` : la plupart des services sont **graphiques** (donc inutiles à
l'oracle, à simuler par un simple « ne rien faire ») :
13 rectangle plein, 39 trait, 36 copie de rectangle écran ↔ mémoire, 14 affichage d'image,
25 mise en place de l'écran à partir de blocs de données (appelle le chargeur de conteneurs
`0x3F9F`), 11 et 35 disquette de sauvegarde (2467 octets), etc.
Les services de **données** sont les seuls à compter pour la logique :
* 3/4/5 et 31/32/33 : lecture/écriture octet, mot, long **big-endian** ; les pointeurs
  sont de simples **adresses linéaires 20 bits** du PC (`hi:lo`, `hi` ≤ 0xF), pas un espace
  Atari émulé ;
* 7 : adresse linéaire de `DS:0x166` de MAUPITI1 (zone partagée) ;
* 28 : réserve la mémoire (allocations DOS) et renvoie la zone des données ;
* 15 / 38 : adresse d'un bloc dans une table de tailles (voir plus bas) ;
* 21 : nombre aléatoire ; 30 : voix ; 44-50 : musique.

**Bloc « logique »** (`tools/maupiti/pc/logic.py`) : 516 blocs adressés par une table de
tailles additionnée une fois (fix-up). Le **moteur de règles des interrogatoires**
(`0x63A3`) lit pour 5 types de règles les blocs `0xC8-0xE7` (types : ids `0xCA 0xCE 0xD6 0xDC
0xE4`, chacun suivi de ses blocs de clés, d'arités et de réponses) et les tables d'état
`0x1EA…0x1F3` ; il renvoie un numéro de réplique (0x154 = « aucune »). Format exact des
règles : à décoder en suivant le code de `0x63A3` (boucles aux adresses `0x645B-0x6746`).

L'émulateur (`tools/emu/`) exécute ce code tel quel : il suffit que la zone de données soit
chargée (services 25/chargeur `0x3F9F` : lecture des blocs dans les conteneurs `G*.CON`).

## 8. Réponses des personnages : matrices de la logique (2026-11-21)

La réponse d'un personnage dans l'écran d'interrogatoire (`0x87D4`) est le mot big-endian
d'indice `choix × 9 + colonne` du bloc `type + 1` du bloc « logique » (`0x10B8:0x5A` = lecture de mot) ;
0 avec le type 1 → esquive `0x121 + hasard(0..2)` (réplique 289-291). Les blocs 1 à 5 et 135
sont des matrices à 9 colonnes (un personnage par colonne ; ligne = locuteur dans le bloc 4).
`tools/maupiti/pc/dialogues.py` les lit ; l'oracle (`tools/emu`) a servi à fixer l'orientation et à
valider : tout ce qu'il avait trouvé y figure. Restent 61 répliques issues des blocs de règles.

## 9. Démarrage du jeu (2026-11-21, oracle + désassemblage)

* `maup.exe` (PC) ne montre pas d'écran titre : il pose les questions de configuration (carte vidéo,
  clavier `C` ou souris `S`), installe `int 0xFE` puis appelle la logique.
* Programme principal de la logique : initialisation (`0x2722` : ressources, souris), cadre (`0x86D9`),
  puis boucle `0xEBC8` jusqu'à la sortie (`[0x131]`). Au premier tour, `0xEBC8` :
  1. service 40 = **nouvelle partie** : `maup.exe` lit `SAUP.MAU` (0x9A3 octets) en `DS:0x166` et
     `DEMOFR.MAU` (script de démonstration) dans sa mémoire ;
  2. dessine le lieu (`0x41CB`, service 24 : ressource = lieu - 1) et le panneau ;
  3. fondu d'ouverture tiré au hasard (`0x25D5`) ;
  4. services 47/46 : musique du lieu (service 47 : cabine = musique 15 ou 16 en alternance ;
     lieux 0x1E et 0x1F : cycles 20-23 et 24-26) ;
  5. service 11 = proposer une **partie sauvegardée** (`SAUVEMAU.00x`) ; absente → on continue.
* État (`DS:0x166`, mots little-endian) : `[0x166]` lieu, `[0x168]` heure = **demi-heures depuis le
  31.01 à 0 h** (20 = 10:00, fin à 94 = le 1er à 23:00), `[0x16A]` pas de 5 minutes (0-5), `[0x16C]` forme 0-99. Départ : lieu 26 (la cabine,
  ressource 25 = `G6` rang 2 = Atari arc 49), **31.01, 10 h 00**, confiance 50, forme 79. Le moteur lit
  l'état de départ dans l'archive Atari 23 (`engine/src/state.cpp`, champs dans `state.hpp`), plus dans `SAUP.MAU`.
* Le service 9 reçoit des numéros de texte **à partir de 1** (`maup.exe` retranche 1).
* Panneau (relevé sur les appels du service 9 : couleur, largeur, x, y ; ombre noire décalée d'un pixel) :
  lampe = personnages présents ou texte 35 « Vous êtes SEUL » (x 276, y 50, largeur 30, centré) ;
  forme = texte 36 + forme/20 (x 265, y 110, largeur 50) ; AM/PM 140/141 (x 270, y 164) ;
  date 228/229 (x 286, y 164) ; horloge centrée en (290, 141), aiguilles 12 et 9 px ;
  zone du bas au départ : texte 478 « Ça sent le roussi... » (centré, largeur 258).
* Les décors Atari réservent en noir les éléments animés (ventilateur de la cabine, pendule du
  lieu 3…), décrits par la 3e entrée de l'archive du lieu (script `9E/8E/96/86 … 7F`). Les images de
  ces animations ne sont pas encore localisées ; en attendant, `build_pack.py` remplit ces zones avec
  le dessin fixe du décor PC sur le mur Atari (`rooms/NN_patch.bin`).

## 10. Correction : numérotation des répliques (2026-11-22)

Comme pour les textes (service 9), les numéros de réplique passés au service 30 et rangés dans les
matrices **commencent à 1** : valeur u = réplique k = u - 1 du script phonétique = texte 1137 + u.
Matrices de l'interrogatoire (lignes, colonnes ; personnages dans l'ordre du menu, texte 78 + indice) :
bloc 1 = « Votre emploi du temps » [créneau du bloc 0x107][personnage] ; bloc 2 = « Qu'avez-vous
remarqué » [créneau][personnage] ; bloc 4 = avis [personnage qui répond][personne] ; bloc 5 = lignes 0-1
avis sur Marie, Lucie puis 20 sujets du bloc 0x106 [ligne][personnage] ; blocs 3 et 135 : à étiqueter.
Accueil = 368 + personnage. Menus : bloc 0x105 (questions + 11 personnes), 0x106 (sujets), 0x107
(39 créneaux), 0x10F (Répéter, Questionner, Argumenter, Stop).

## 11. Interrogatoire complet : clés, « Argumenter », objets (2026-11-22)

Clé d'une question (code de 0xADD4, personnage c dans l'ordre du menu) :
emploi du temps / remarques (types 1, 2) = c×40 + créneau ; « Que faites-vous là ? » (type 3) =
c×74 + (heure − 20) — réponse dans le **bloc 3**, selon l'heure de jeu ; avis sur un des 9 (type 4) =
c×9 + personne ; sujets, avis sur Marie/Lucie (type 5) = c×22 + ligne du bloc 5.
**Argumenter** (moteur de règles 0x63A3) : type t, en-tête 0xCA/0xCE/0xD6/0xDC/0xE4 = [N, arité des N+1
règles], bloc suivant = clés ; puis par étape s : octets (type de la déclaration opposée) et mots
[clé opposée × n][réplique opposée × n][nouvelle réponse × n]. Une règle se déclenche quand on oppose
au personnage, sur cette question, la déclaration décrite (ex. Chris / « Les coups de feu » face à Roy
« C'est Chris qui était visé » → « Le tireur visait Roy… ») ; sous la contrainte (drapeaux 0x3E5-0x3E7 :
menacer, soudoyer, tabasser) la condition est levée ; compteur d'étape par règle en DS:0x1B8.
**Montrer un objet** (bouton 5 de l'écran de réponse, choix dans l'inventaire par 0x1CD5) : bloc 135
[objet][personnage] (objet 0 = l'argent : « Pourquoi de l'argent ? »).
Décodeur : `tools/maupiti/pc/dialogues.py` (`static_attribution`, `rules`) ; matrice lisible :
`tools/emu/matrice.py`. Couverture : 445 répliques sur 450.

## 12. Son de la version Atari ST : le pilote de l'archive 2 (2026-11-22)

**Carte mémoire du jeu Atari** (table du programme de démarrage, archive 1 en `$73DE8`, et appels au
chargeur ; n° de requête + `$1E` → table `MAP` du chargeur → n° d'archive) :

| Adresse | Contenu |
|---|---|
| `$138` | **archive 2 : pilote son** (table de vecteurs `$138`-`$18E`, code, tables de mixage en `$3C70`) |
| `$501A4`, `$5C4F4`, `$68844` | archive 18 (2 lecteurs ; avec 1 lecteur : archive 4 en `$501A4`, `$5B16C`) |
| `$74C48` | archive 3 |
| `$B66C` | archive 0 : bibliothèque du moteur (table de pointeurs ; `$B6DC` = chargement d'une archive ; `$B774` → 3 × 256 niveaux de volume YM, recopiés par le pilote dans sa table de mixage `$3C70`) |
| `$148E8` | chargeur de disquettes (pistes 0) |
| `$178A4` | archive 6 (2 entrées) : programme principal |

Variables système de démarrage : `$C6` ≠ 0 = second lecteur présent, `$C8` ≠ 0 = plus de 512 Ko.

**API du pilote** (pointeurs ; `d0` = argument) :

| Vecteur | Fonction |
|---|---|
| `$15C` | charge la **banque musicale** n (archive 60, entrée n ; décompressée si `"CO"`) |
| `$164` | lance la séquence k de la banque chargée (canal `$37B0`) |
| `$148` | joue la banque n comme bruitage (canal suivant) |
| `$13C` | durée : `$36EC` = n × 80000 |
| `$168` | **tic de la partition**, appelé à chaque VBL (50 Hz) par le gestionnaire VBL de l'archive 0 |
| `$186`, `$18E`, `$18A` | initialisation : tables (archive 12), préchargement, banque du titre (archive 19) |
| `$17C` (variable) | 1 = pilote suspendu ; mis à 0 par le démarrage (`$73EE4`) |

**Données** : 76 entrées de l'archive 60 (les archives 54, 11 et 62 en sont des sous-ensembles, selon la
configuration) ; archive 61 = 146 sons numérisés (bruitages, chargés à la demande) ; archive 12 = tables
d'index (entrées : n° de requête dans l'octet fort, décalage sinon) ; archive 19 = musique du titre.
Musique de chaque lieu : table de l'archive 0 en `$BAF0`, indexée par le n° de requête du décor
(`$FA94` ; 0-6 → 5, 7 → 6, 8 → 3, 9 → 7, 10 → 12, 11 → 1, 12 → 4, 13 → 10, 14 → 9, 15 → 8, 16 → 11,
17-27 → 0, 28 → 10, 29 → 2 ; avec un seul lecteur, table de `$B7F6`).

**Restitution** : pas de sons « YM » : les voies de la puce sont coupées (registre 7 = `$FF`) et le pilote
joue **4 voix d'échantillons**, une par timer du MFP (A `$134`, B `$120`, C `$114`, D `$110` ; la
fréquence du timer donne la hauteur de la note). Chaque interruption lit l'octet suivant de sa voix
(adresse modifiée dans le code), additionne les 4 voix et écrit, par une table de 16 octets par niveau
(`$3C70`), les **3 registres de volume** (8, 9, 10) : la puce sert de convertisseur numérique-analogique.
Un octet nul termine un segment ; une file de 3 pointeurs par voix (`$8-$10`, `$14-$1C`…) enchaîne les
segments (boucles). 10 canaux de partition de 16 octets en `$37A0` ; le canal 0 (titre, jingles) est
prioritaire sur le canal 1 (musique du lieu).

**Instruments et bruitages** : table d'échantillons (`$335A`, 12 octets par entrée : décalage ou n° de
requête dans l'octet fort, type en +5, longueurs en +6/+8/+10). La routine `$102C` les charge à la demande
(archive 61 en jeu, archive 18 pour le titre) et les **décode** dans un tas (`$170`/`$174`, limite
`$334E`) : ADPCM 4 bits avec tables de deltas en `$1268` (type ≥ 0), ou 6 bits (types -1, -2). En jeu, la
zone de l'archive 18 (échantillons du titre) devient ce tas.
**Ordre d'initialisation** : `$18A` pendant l'intro (banque du titre sur le canal 0), puis `$186` et
`$18E` à l'entrée dans le jeu ; inverser l'ordre écrase les tables d'échantillons.
**Table de mixage** : `$3C70`, construite par `$C58` à partir de 3 × 256 volumes de l'archive 0
(pointeur `$B774` → `$C2C0`). Chaque entrée est un triplet de volumes choisi pour approcher, sur la puce
réelle, le niveau linéaire de son indice ; la somme des 4 voix (centre 4 × `$80`) sert d'indice. Pour la
restitution, on remplace donc chaque triplet écrit par l'indice de son entrée : niveau voulu par le jeu,
sans modèle de la puce.

**Oracle** : `tools/emu/atari_sound.py` exécute le pilote d'origine (unicorn, 68000) avec un MFP et une
VBL simulés et rend les volumes YM en WAV (`out/atari/son/`). Deux points indispensables pour un rendu sans trous : (1) le tic (`$168`) doit pouvoir être interrompu par les timers — pour démarrer des voix en phase, il attend en boucle (`$177C`) que l'échantillon d'une voix en cours avance ; (2) les gestionnaires `$31F0` et `$3214` écrivent la nouvelle fréquence dans l'instruction suivante (`ori.b #n,$FA1D` en `$320C`, `$3230`) avant de l'exécuter : un émulateur à traduction de code doit l'exécuter avec la valeur écrite. Rendu : environ le temps réel par morceau (`tout` : en parallèle).

**Réécriture en C++ (2026-12-29)** : `engine/src/sound_driver.*` reprend le pilote routine par routine (adresses en
commentaire) ; `engine/src/atari_sound.*` reçoit les demandes du jeu et rend le son. Les données gardent leurs adresses
Atari ; de l'archive 2 ne servent que les tables. Fonctionnement :

* **Tic** (50 Hz) : fin des voix, événements des pistes (note, arrêt, programme, hauteur), attribution des 4 voix (une
  note prend la voix libre ou la plus ancienne ; les ambiances sont prioritaires), enveloppe de hauteur, vibrato, glissé.
* **Meneuse** : la voix la plus rapide écrit seule la somme des quatre ; les autres déposent leur octet. Celles
  qui jouent à 9600 Hz (hauteur d'origine des sons) démarrent en phase avec une voix déjà lancée.
* **Budget** (`$36EC`) : si la charge estimée du 68000 dépasse la limite, la voix la plus rapide descend d'une octave en
  lisant un octet sur deux ; si cela ne suffit pas, tout s'arrête. Conservé, car cela s'entend.
* **Banque compressée** (`CO`, `$958`) : notes, durées et réglages rangés séparément, en quartets.
* **Non repris** : arpèges, accords, molette ; aucun des 140 instruments du jeu ne s'en sert.
* **Différences voulues** : le décodage des sons est immédiat (0,1 à 1 s sur le 68000) ; pas de saut de niveau au
  départ ; le nombre de pistes d'ambiance ne peut plus déborder (dans l'original, `$138` avec 7 pendant que la piste
  suivante joue fausse le compte `$379F`, et le pilote lit de la mémoire quelconque comme une piste) ; l'affichage des
  touches du piano par le pilote (`$178`, `$16C`) n'est pas fait.

**Contrôle** : `--controle-sons P/N` exécute le programme d'origine (Musashi) et compare : la mémoire après chaque
chargement ; l'état complet après chaque tic, à partir du même état ; la position de lecture de chaque voix d'un tic au
suivant ; le volume entendu en jeu libre. Série complète du 2026-12-29 (N = 50) : 313 programmes (titre, toutes les
séquences des banques 0 à 41, banques 14 à 75 par `$148` et `$144`, 20 lieux avec ambiances et bruitages mêlés) et 146
sons ; 264 085 tics, 0 écart ; lecture : 1,9 octet d'écart moyen ; ressemblance des volumes : 0,992 en moyenne, 0,939 au
pire. `MAUPITI_DEBUG=1` détaille les écarts.

## 13. Lieux Atari : ambiance sonore (entrée 2) et animations (entrée 3) (2026-11-22)

Une archive de lieu a 4 entrées : 0 décor (palettes A, B puis image), 1 banque de sprites, **2 ambiance
sonore**, **3 animations et zones**. Chargement : archive 0, `$12470`-`$125EA`.

**Entrée 2 = ambiance sonore** (et non une animation graphique) : si elle fait plus de 4 octets, le jeu en passe
l'adresse au pilote son (`$FA8C` → vecteur `$158`) au changement de lieu, après la banque musicale (`$15C`) et
`$13C` ; format d'une banque musicale (en-tête, 4e octet = nombre de pistes). Chaque piste est démarrée par
`$138` (n° de piste, canaux `$37D0`+) : le système d'animation (`$12D62` → `$BC8A`) déclenche le bruitage de
chaque animation à chaque cycle. `$158` ne démarre aucune piste (il les marque libres), et `$138` est sans effet
tant que la piste joue : seule l'animation la fait entendre. Juke-box : F3, « Ambiance - lieu N » (pistes
redéclenchées en boucle).

**Entrée 3** : table de décalages (mots, fin 0 ; relatifs au début - 2), puis enregistrements typés (`$1262E`) :
type `$0E` → deux tables du moteur ; types 0/4/8/12 → `$128BA`. **Type 0 = animation** (`$128C8`) :

    +0 type 0, +2 taille de l'espace de travail, +4 emplacement de l'image décodée,
    +6 décalages de descripteurs (relatifs : position après le mot - 2 + valeur) jusqu'à FFFF,
       puis décalage de la bande d'images (format Lankhor, décodée par $E5AC dans l'espace de travail)
    descripteur : programme (entrées de 4 mots : table, durée, ?, ? ; FFFE boucle, FFFF fin), tables (valeurs
       = décalage en pixels y*320+x dans l'espace de travail, bit 0 = drapeau ; fin FFFF, double FFFF à la fin),
       position écran (décalage mémoire vidéo ST : 160 octets/ligne, 8 octets par bloc de 16 pixels),
       largeur en blocs - 1, hauteur - 1, puis emplacements (octets, 160 par ligne) jusqu'à un mot négatif

À l'initialisation, chaque emplacement reçoit une copie du décor à l'écran, puis la bande est décodée par-dessus à
sa position : un emplacement couvert par la bande est une image de l'animation, les autres sont des tampons de
fond. La visionneuse (F1, touche N ; F5) fait défiler les images couvertes par la bande, à 10 images/s ; l'ordre
et les durées exacts (programme) restent à exécuter comme le jeu (étape 6). Exemple : cabine (archive 49),
ventilateur mural en (224,47), 32×30, 4 images. Prototype Python : `tools/maupiti/atari/anims.py`.

**Exécution (2026-12-23)**, `$128C8` (initialisation) et `$12CDE` (une étape par animation à chaque trame, dans
l'interruption timer B, 50 Hz) :

* Le premier mot de chaque entrée du programme pointe sa table **dans la copie** faite par le jeu : les entrées y
  occupent 10 octets (pointeur long + 3 mots), suivies d'un long FFFFFFFF puis des tables ; table = décalage
  depuis le début des entrées copiées. Les 3 mots : délai entre deux images, pause après la table, répétitions.
* Étape : délai - 1 ; à 0, affiche l'image de la valeur courante, passe à la suivante et recharge le délai (sauf
  en fin de table). Sous 0 : pause - 1 ; à 0, répétitions - 1 ; si ≥ 0, la table recommence ; sinon entrée
  suivante. Un marqueur FFFE (fin de segment) ou FFFF renvoie à l'entrée de reprise (la 1 au départ). Répétitions : mot signé.
* Valeur de table : (v & 0xFFF0) / 2 = décalage en octets dans l'espace de travail ; **v & 15 = piste
  d'ambiance + 1** à déclencher (`$BC8A` → `$138`). Cabine : [0001 0020 0040 0060], délai 1 : cycle de 5 trames,
  piste 0 relancée toutes les 100 ms.
* Segments : `$10F56` (animation d0, segment d1, enchaînement d2) saute d1 marqueurs FFFE. d2 non nul : l'image en cours finit
  sa table, puis le segment commence à son entrée 1 et se répète depuis la 2 ; d2 nul : il commence aussitôt, à son entrée 0.
  Le segment 0 part toujours de son entrée 0. Le joueur (`$10EF0`) et l'entrée dans un lieu (`$10DB8`) enchaînent. L'heure
  (`$10E30`) n'écrit pas d2 : il vaut ce que l'appelant y a laissé, non nul quand les couleurs sont un mélange (`$D3AA`) ou
  quand l'horloge marque de 35 à 55 minutes (`$1A610`, lu dans le code, pas exécuté).
* Affichage initial (`$12816`) : première valeur de la table de l'état obtenu pour l'heure.
* Un sprite qui disparaît (`$12E4E`) arrête la trame : les éléments suivants de l'entrée 3 n'avancent qu'à la suivante.
* **Contrôle** : `--controle-decors P/N` exécute `$12614`, `$12C98`, `$D19C` et `$10EF0` (Musashi) : 32 lieux ouverts à 12 heures au
  hasard, 1500 trames chacun, l'heure qui passe et les éléments actionnés ; place dans le programme, images et premier plan,
  aucun écart. Non reproduit : l'original peut reprendre, pour l'élément 1 du lieu 2, un état laissé en mémoire par le lieu d'avant.

Moteur : `Pack` garde programmes, tables et espace de travail (`Anim`, pack.hpp) ; `Game::anim_step` reproduit
l'étape. L'écran de travail garde l'image de départ ; l'image courante est superposée au rendu par bloc de 16
pixels, là où l'écran montre encore l'image de départ (pas sous un menu). Le bruitage n'est déclenché que si
l'animation se voit (pas sous la carte ou une lettre, dont la musique a remplacé la banque du lieu). Les animations sont limitées au rectangle du décor (sur l'Atari, le masque `$12EF2` protège l'interface : la mer de l'embarcadère, 80 pixels de large en x 192, déborderait sur le cadre).

**Sprites mobiles : types 2, 6 et 10** (`$12A30`, `$12A24`, `$12A10` ; étape `$12D9A`, dessin `$10AC6`), chargés par
`load_walkers` (pack.cpp), joués par `Game::walker_step`. Même en-tête que le type 0. Descripteur, en mots :

    boucle (0 : disparaît en fin de parcours), haut, droite, bas, x, y, largeur - 1, hauteur - 1
    parcours : [délai, table, 1re image (0 : garder le rang), dx, dy, nombre - 1, images par déplacement]* FFFF
       (délai FFFE : fin de segment, l'entrée fait aussi 7 mots)
    tables : [décalage, piste d'ambiance + 1]*, FFFF FFFF en fin de table, deux fois à la fin ; positions comptées
       depuis les entrées recopiées (18 octets chacune, puis un mot long)
    images : [emplacement dans la bande (160 octets par ligne), 0]* FFFF

Images de 16 points de large, mises bout à bout (10 octets par ligne : décalage / 10 = ligne) ; couleur 4 transparente.
Avant la bande : `FFFF`, ou un **masque de premier plan** (`$1449A`) : x, y depuis la ligne 12, largeur - 1, hauteur - 1,
un octet (non nul : commence caché), puis des longueurs alternées. Il cache aussi les animations de type 0.
Lieu 19 : le délai des entrées 1 et 5 vaut la demi-heure - 17 (`$10FCE`). Les sprites ne passent que là où l'écran montre
encore le décor (`scene_`), et sont coupés pendant `--controle-actions` et `--controle-trajets` (départs décalés).

## 14. Moteur hybride : la logique PC exécutée par le moteur (2026-11-22)

> Historique : cette logique est entièrement réécrite en C++ (§ 17) et son émulateur a été retiré (§ 18).

Décision (voir PLAN.md) : pour rendre le jeu jouable vite et fidèlement, le moteur exécute la logique
d'origine de la version PC (`MAUPITI1.EXE` décompressé, Turbo Pascal, 8086) et fournit en C++ les 51
services du moteur (`int 0xFE`) avec les graphismes, la musique et les voix Atari. La logique sera ensuite
réécrite fonction par fonction en C++, chacune comparée à l'originale, jusqu'à retirer l'émulateur.

* `engine/src/logic/x86.{hpp,cpp}` : processeur 8086 (mode réel, ajouts 80186), sans dépendance externe.
  La logique n'utilise que des instructions 8086 courantes (relevé statique : 59 mnémoniques, réels Pascal
  calculés en logiciel).
* `engine/src/logic/host.{hpp,cpp}` : chargement à l'adresse 0, DOS minimal (version, mise en résident
  `AH=31h` puis reprise à l'adresse de la boîte aux lettres `0000:03C6`, comme `maup.exe`), lecture des
  octets de paramètres de chaque service dans les enveloppes Pascal, services de données (3/4/5, 31/32/33, 7,
  15, 21, 25, 28, 38, 40, 11) ; les autres sont délégués au jeu (`on_service`).
* Données : `pack/pc/` (`build_pack.py`) : `maupiti1.img`, `maup.img` (tables des ressources), `G*.CON`,
  `DEMOFR.MAU`.
* **Validation** : `maupiti --pack out/pack --logique N trace.txt` (hasard figé) contre l'oracle Python
  (`out/re/trace_py.py`) : **219 852 appels de services identiques**, du démarrage jusqu'à l'attente d'une
  action (7,2 millions d'instructions, 0,17 s).

Premiers relevés des services graphiques (mots dans l'ordre `w[0]` = dernier empilé ; les pointeurs
`lo hi` désignent des tampons du moteur PC, par exemple l'écran de travail en `0x5618A`) :
9 texte (n°, ?, centré, couleur, hauteur, largeur, y, x, puis police, tampon, tables) ; 13 rectangle plein
(y2, x2, y1, x1, tampon) ; 39 trait (couleur, y1, x1, y2, x2, tampon) ; 36 copie de rectangle (y2, x2, y1,
x1, source, destination, sens) ; 24 décor (ressource, tampons) ; 6 puis 14 chargement et affichage d'image ;
12, 22, 23, 37, 42, 51 à établir dans `maup.exe` (table de sauts `0x653`).

## 15. Services du moteur réécrits (partie pilotée par la logique d'origine) (2026-11-22)

`engine/src/game.cpp` : la logique PC dessine tout l'écran par les services, réécrits sur un écran de
travail indexé 320×200 (comme celui de `maup.exe`, segment `[0x494]`, un octet par pixel) affiché avec la
palette courante. Table de sauts de `maup.exe` : `0x653`, service n = entrée n - 1 (`call far`) ;
désassemblage : `out/re/maup_services.asm`.

| Service | Rôle (paramètres : mots, `w[0]` = dernier empilé ; « long » = 2 mots) |
|---|---|
| 1, 6 | emplacement du n-ième élément d'une table de tailles (octets / mots BE) : descripteur de 4 / 8 octets (rendu à une adresse libre) |
| 2 | liste de textes (menus), `0493:1108` : n° = octets à `w14:w15`+1 (pas de 2), relatifs au groupe de `w6:w7` ; nombre `w16`, x `w20`, y `w18`, couleur `w24`, style `w12` ; les `w22` premiers alignés à droite (finissent en x), les suivants à partir de x ; lignes de 12 px faites de **tuiles 16×12** (bords tirés parmi 8, milieux en x 128, couleur 2 transparente) prises dans la planche copiée par le service 23 (64 premières lignes de l'écran) ; texte 2 px plus bas |
| 9 | texte : longs n°, ?, centré, couleur, hauteur, largeur, y, x, police, tampon, table, **entrée de groupe** (p11), … ; n° global = (p11 - table des longueurs) / 2 + n° - 1 (répliques : 1138) ; retour à la ligne de `0493:0FC6` : somme des avances, au-delà de la largeur le dernier espace devient un saut de ligne et la somme repart de 0 ; **moteur : mise en page Atari** (`$13B4E`) : coupure dès que la somme des avances atteint la largeur, au dernier espace, la ligne suivante étant remesurée depuis l'espace (la règle de `maup.exe`, qui repart de 0, laisse déborder les lignes) ; alignement w4 : > 0 centré (`(largeur - ligne) / 2`), < 0 justifié, 0 à gauche ; polices : celles de l'Atari (« Maup », archives 0 et 1) sont identiques à `font7`/`font8` de `maup.exe`, mais **l'Atari n'utilise que celle de 7 lignes** (`$13F70` = `$11202`, jamais changé) ; la hauteur passée (8, 9) n'est que l'espacement des lignes (`$13F50`). Vérifié : journal de la penderie et menu des questions identiques à l'Atari (Steem) |
| 12, 22, 37 | curseur : forme `w2` (`[0xA6]`) et **vitesse `w0`**, cacher (compteur `[0x656]` - 1), montrer (+ 1, plafonné à 0 ; visible à 0). Le programme Atari passe les mêmes valeurs à la bibliothèque (`$B698` → `$10158` : forme `$12F18`, vitesse `$12F0C`) : forme 2 (loupe) vitesse 50, 4 (souris d'attente) 5, 3 (flèche) 5, 1 (main) 5, 5 vitesse 4 (jamais dessinée par `maup.exe`). **Curseurs animés** : à chaque trame (`$1055E`), image = séquence de la forme au rang `$12F0A`, puis le compteur `$12F0E` décroît ; à 0 il repart de la vitesse et le rang avance (-1 = retour au début). Images 16×16 tirées de la planche (table `$12F1A`, en octets ST) : 0-3 main (240..288, 0), 4 loupe (304, 0), 5-8 flèche (240..288, 16), 9 souris (304, 16), 10-14 souris (240..304, 32), 15-19 (0..64, 48), 20-21 (240/256, 48), 22-27 marqueurs de la carte 16×12 (128..208, 36). Séquences (`$12F52` → `$12F64`) : 0 [20], 1 [0 1 2 3 2 1], 2 [4], 3 [5 6 7 8 7 6], 4 [9 10 11 10 9 10 11 12 13 14 13 12 11 10], 5 [15..19..16], 6 [21], 7 [22 23 24 23], 8 [25 26 27 26]. `maup.exe` (table `DS:0x7FE`) n'a qu'une image 16×12 par forme. Coin haut-gauche à la position de la souris ; le moteur dessine ce curseur dans l'écran du jeu (curseur du système caché au-dessus de l'écran) |
| 20 | **loupe ×2** (`0493:13EF`) : rectangle source x1 `w4`, y1 `w6`, x2 `w8`, y2 `w10` de l'écran de travail (largeur x2 - x1 + 2 ; 32×17 points, centré sur la souris + (7, 6), soit le rond du curseur loupe), recopié dans le tampon `w2:w3` puis redessiné en 2×2 à partir de (`w12`, `w14`) ; puis le cadre (archive 10 entrée 7) est posé par le service 14, la zone ayant été sauvegardée par le service 36 et étant restaurée au clic suivant. Le texte de l'objet regardé est choisi par la logique (service 9). Vérifié sur la casquette de la cabine (Steem) |
| 13 | rectangle plein couleur 0 (y2, x2, y1, x1) ; tampon nul = recopie à l'écran |
| 14 | image Lankhor à `w6:w7` (calculée par la logique avec le service 6), décalage **x = `w4`, y = `w2`** (décodeur 0493:0000 : positions des morceaux +4/+6 augmentées de [bp+0xC]/[bp+0xE]) ; si la dernière ressource chargée est 0x21 (documents) et que l'image a sa palette (octet 0 ≠ 1), celle-ci est recopiée dans la palette courante de la logique (appliquée ensuite par le service 18) ; `w10:w11` non nul : recopie du rectangle à l'écran (routine du service 34). Sprites du décor (bloc 1 de la ressource du lieu) : mêmes images, même ordre et mêmes positions que les sprites Atari (entrée 1 de l'archive du lieu) ; le moteur dessine le sprite Atari de même rang (rang retrouvé en parcourant le bloc PC avec `image_size`) |
| 23 | souris et horloge : adresse de l'enregistrement d'entrée (+0 clic, +2 x, +4 y BE, +0x16 horloge). L'interruption 1Ch de `maup.exe` (`02DB:06F0`) ajoute 0x200 au mot **en little-endian** toutes les 36 interruptions (≈ 2 s) ; la logique le lit en big-endian (+2), l'additionne et divise par 60 (`0x3943`) : **10 minutes de jeu par minute réelle** |
| 24 | décor : blocs 0 (palettes A, B, image en +0x40) et 1 (sprites) de la ressource chargés comme `maup.exe` ; le moteur dessine le **décor Atari** (lieux.txt) avec sa palette A et lance la musique Atari du lieu |
| 30 | voix : réplique `w[0]` (à partir de 1), hauteur signée `w[2]` (table 3, 3, 2, -1, 0, -2, -2, -1, -3 dans l'ordre du menu) → voix générée du locuteur possible qui a cette hauteur |
| 36 | sauvegarde / restauration d'un rectangle, 4 bits par pixel (x arrondis à 16), sens `w12` |
| 39 | trait (couleur, y1, x1, y2, x2) |
| 11, 35 | reprendre / sauvegarder l'état (taille `w0`, adresse `w2:w3`, 2459 octets) : fichier `sauvegardes/partie.mau` (au lieu des disquettes `SAUVEMAU.00x`) |
| 18 | transition d'écran (7 modes, `07AB:0008`) ; applique la palette courante de la logique (16 mots ST à `w12:w13`) ; effets Atari `$D424`, voir « Transitions d'écran » au § 17 |
| 26 | écran d'interrogatoire (ressource 0x22) : bloc 0 = fond, bloc 3 × personnage + 1 = buste (décalage 0x1C, -1), + 3 = morceau ; personnage `w8` ; le moteur dessine **l'archive Atari 15** (même structure) |
| 30 | (suite) la voix d'origine est **bloquante** : la logique attend la fin de la réplique (texte affiché), au moins 60 ms par caractère |
| 42 | palette selon l'heure (`02DB:1A13`), w4 = lieu + 1, w6 = demi-heures depuis le 31.01 à 0 h. **Moteur : règle Atari** (`$D14A` → `$D232`), par pas de 5 minutes (minutes : `[0x16A]`) : palette C (celle de l'image, `$D3C4`) le jour, A (`$D3E4`) au crépuscule, B (`$D404`) la nuit ; mélanges `(p1 × (8 − k) + p2 × k) / 8` par composante. Extérieurs : nuit avant 5 h, B→A 5 h-6 h 20, A→C 6 h 20-7 h 35, jour jusqu'à 19 h 05, C→A jusqu'à 19 h 45, A→B jusqu'à 22 h 10. Intérieurs (`$D210`[lieu] ≠ 0, à partir de 7 h 35) : jour jusqu'à 21 h, C→A jusqu'à 22 h 20, A→B jusqu'à 22 h 55. (`maup.exe` : 8-18 h A, 6-8 h et 18-20 h B, nuit C — faux pour l'Atari) |
| 27 | carte de l'île (filature, `0159:0FF3`) : ressource 0x23 chargée à `w2:w3`, bloc 0 = carte (sa palette va dans les trois palettes A, B, C), bloc `w4`+1 = portrait de la personne suivie au décalage (-82, -26) ; rend DX:AX = 0x00C4:0x000B. Équivalent Atari : archive 14 (entrée 0 = carte, mêmes rangs) |
| 17 | marqueurs de la carte (`02DB:0B16`) : formes 7 et 8 du curseur (planche, (128,36) et (176,36), 16×12), dessinées à l'écran ; marqueur `w10` (0/1), `w8` ≠ 0 : l'effacer ; cible (x `w2`, y `w0`), départ (x `w6`, y `w4`) ou, si `w4` = -1, l'ancienne cible ; quand les deux ont une cible, ils s'y déplacent d'un point par pas (`[0x63D]` = 1) et la logique attend |
| 41 | changement d'heure (`02DB:18AF`) : palette A, B ou C de l'écran courant selon (`w2` / 2) mod 24, avec fondu ; `maup.exe` garde les trois palettes en `0x79E`/`0x7BE`/`0x7DE` (remplies par le décor, ou par la carte) ; moteur : même règle Atari que le service 42 ; la palette obtenue est aussi rendue à la logique (Atari `$D19C`), qui la donne à la transition suivante |
| 29 | recopie d'un rectangle de l'écran de travail à l'écran (y2, x2, y1, x1 ; `[0xDC]:[0xDE]` = mémoire vidéo) |
| 34 | recoloriage d'un rectangle (x1 `w4`, y1 `w6`, x2 `w8`, y2 `w10`) par une table de 16 octets (`w12:w13`) ; maup.exe l'encadre d'une inversion des 4 bits (ordre VGA), nos indices Atari prennent la table telle quelle. Avant l'interrogatoire : le décor passe en gris et se voit à travers le fond (archive 15, non opaque) |
| 8 | point 2×2 (couleur `w0`, y `w2`, x `w4`) |
| 10, 16, 19 | non écrits / approchés : cadres (10), palette + tremblement d'écran (16), recopie 32×32 à l'écran (19 : œil au beurre noir, voir § 17) |
| 47 | son du contexte `[0x66B]` (ressource du lieu, 0x1F carte, 0x20 interrogatoire), comme le moteur Atari (`$BA48`) : code de la table `$BAF0`. Cas général : **pas de morceau** — la « banque » n'est qu'un jeu de sons : `$15C` banque, `$13C(0x41)`, séquence d'ambiance du lieu (entrée 2 de son archive) par `$158` si elle existe, `$154` (échantillon numérisé 0x90 d'entrée dans le lieu). Cabine (0x19) : ce cas la 1re fois (ambiance très faible : pas de musique), puis bruitages 0x21 / 0x1E en alternance + `$13C(0x44)`. `$FE` (carte) : bruitages 0x22-0x26 à tour de rôle ; `$FF` : 0x27, 0x1F, 0x28, 0x29 ; `$FD`/`$FC` : rien |
| 48 | jingle : bruitages 0x1D / 0x20 en alternance (Atari `$B88C` ; PC pistes 17/18), sauf après l'entrée en cabine ; 45 : arrêt |
| 46 | heure à l'entrée dans un lieu (demi-heures depuis le 31.01 à 0 h) = Atari `$BB12` : séquence de la banque du lieu selon l'heure (`$BB8E`[code] → liste `$BB9C` de couples seuil / séquence, `$164`, par-dessus l'ambiance) ; heures 0x23, 0x28, 0x2B, 0x4B, 0x5A (`$BBFC`) : une fois, bruitage n + 14 dans les lieux 0-6 et 12 ; sinon 1 fois sur 8 : bruitage d'ambiance suivant de `$BC5E` (42-47) par `$144` ; heure 0x45 : échantillon 0x83 (`$B906`, une fois) |
| 10 | panneau (0159:0490) : tuiles 16×36 de la planche (gauche 160,0 / milieu 144,0 répété / droite 176,0 ; w10 ≠ 0 : 208 / 192 / 224), x w4, y w6, largeur w8 ; texte 9 sans table (pointeur −1) : nombre p0 (pourcentage d'indices) |
| couleurs | les n° de couleur passés par la logique (textes 9, traits 39, points 8) sont dans l'ordre VGA de maup.exe (4 bits inversés) : convertis vers l'ordre Atari |
| jingle / fouille | joués par-dessus l'ambiance (appels du pilote sans remise à zéro) et arrêtés comme l'Atari par `$17E` (canaux 0 et 2) : au retour au décor (service 24) et au 2e effacement du cadran (fin de fouille) |
| 13 (fouille) | une fouille fructueuse efface le cadran (service 13 sur 0x108,0x6C-0x13C,0xC3) ; à ce moment la version Atari (programme principal `$22F32`) joue au hasard le bruitage 67 ou 68 par `$144` (canal 1 ; 9 s / 21 s). La logique PC n'appelle aucun service son à cet endroit : c'est `engine/src/search.cpp` qui le joue depuis la réécriture des actions |
| 50 | élément animé du décor (Atari `$10EF0` : porte secrète, grille, couvercle…), voir § 17 |
| 43, 44, 49, 51 | 51 : attendre n trames, 49 : attendre la fin du bruitage (Atari `$B8D4`), voir « Pauses » au § 17 ; 43 et 44 : son PC, non écrits. Les bouchons PC `0x10C3E` et `0x10EA4` correspondent aux appels Atari `$148` (son de la banque du lieu) et `$144` (bruitage). Programme principal Atari (archive 6, entrée 1 chargée en `$23BF4`) : talons `movea.l $B7xx,a0 ; jmp (a0)` vers la table de la bibliothèque (`$B730` → `$144`, `$B758` → `$148`, `$B734` → `$17E` arrêt, `$B74C` hasard) |

**Écran de travail et écran affiché** : maup.exe dessine dans un écran de travail (`[0x494]`) et n'en recopie à l'écran que des rectangles : service 18 (modes 2 et 3 : tout l'écran avec effet ; 4 et 5 : rectangle, x arrondis à 16 ; 0, 1, 6 : fondus de palette seuls), 29, et les services 8, 13, 14 (zone de l'horloge), 36, 39 appelés sans tampon ; les menus (service 2) sont dessinés aussi directement à l'écran. Le moteur garde les deux écrans : les états intermédiaires (horloge dessinée 15 points plus haut pendant la filature) ne se voient pas.

**Graphismes Atari** : `map.bin` (table du chargeur Atari) donne l'archive Atari de chaque ressource PC (39 → 10 interface, 31 → 22 objets, 32 → 20, 33 → 21 documents, 34 → 15 interrogatoire, 35 → 14 carte, lieux → leur archive). Le service 14 dessine l'image Atari de même sous-bloc et de même rang (géométrie vérifiée).

La logique s'exécute à environ 4 millions d'instructions par seconde (vitesse d'un PC de l'époque).
Résultat : écran de départ complet, menus en planches de bois, déplacements, actions (« fouiller » puis un clic
sur le décor), interrogatoire complet (accoster Bruce, Questionner > emploi du temps > « Le 30 » : « On a jeté
l'ancre vers 2 heures du matin. », voix de Bruce), Stop, sauvegarde et reprise : capture `maupiti --screenshot partie f.bmp`,
clics simulés `MAUPITI_CLICKS="x,y;…"`, traces `MAUPITI_DEBUG=1`.

## 16. Générique d'introduction Atari (2026-12-25)

Programme de démarrage (archive 1, chargé en `$73DE8`) : initialise la bibliothèque (`$B778`), efface l'écran,
fait pointer la police du moteur (`$B764` → `$13F70`) sur sa propre police 8 lignes (`$7413E`), prépare la
musique du titre (`$18A`, pilote encore suspendu : `$17C` = 1), charge l'image du trois-mâts (requête 9 =
archive 10, entrée 2) avec sa palette, la fait apparaître par dissolution (`$B6CC` = `$D424` mode 5, tout
l'écran, ≈ 1,65 s), **libère le pilote** (`clr.w $17C`, `$73EE4` : la musique démarre), puis exécute un script en `$7483E` (mots
longs : commande ×4, arguments ; fin = valeur négative ; table `$73F6E`) :

| Commande | Arguments | Effet |
|---|---|---|
| 0 | | écran de travail = image propre (`$740DE`) |
| 4 | n, x, y | image n de l'archive 10 dans l'écran de travail, décalée de (x, y) : 3 = titre, 4 = logo Lankhor |
| 8 | y1, y2 | rectangle x 48..271 (colonnes arrondies à 16), lignes y1..y2, recopié à l'écran par dissolution |
| 12 | n, y | texte n centré sur 319 points (alignement 1, interligne 13), trois fois : noir en (1, y) et (0, y), couleur 15 en (0, y-1) |
| 16 | n | attente : boucle `subq.l`/`bgt` de n tours (18 cycles à 8 MHz, soit 2,25 µs par tour) |
| 20 | | **attente de la musique** : `$182` pointe sur le canal 0 du pilote (`$37A0`) ; attente que le mot long en `$37AA` change (événement suivant de la partition). Les textes 1 à 3 et le titre tombent ainsi sur la musique (8 s, 14 s, 21 s, 27 s après le début de l'image, vérifié sur Steem) |

Après chaque commande, une touche ou un clic (`$CF`) interrompt le générique ; en fin de script, attente d'une
touche, d'un clic ou de la fin de la musique du titre (octet `$37A0` non nul), puis `$160` (d0 = 3) et
chargement du programme principal (archive 6).

**Textes** (17, banque propre au programme : données `$74722`, longueurs en mots `$74808`, codage 5 bits du jeu) :
« Dans la série MYSTERE... », « LANKHOR présente », « Une aventure de Jérôme Lange », « Scénario: Sylvian »,
« d'après une histoire originale de », « LANKHOR », « Illustrations », « Dominique Sablons », « Musiques et
bruitages », « André Bescond », « Synthèse vocale », « Béatrice Langlois », « Réalisation », « Christian
Droin », « Bruno Gourier », « Jean-Luc Langlois », « Copyright (c) 1990 ». Décodeur Atari `$13910` : alphabet
1 en `$13EC8` + v, 2 en `$13EE5` + v, 3 en `$13F03` + v (un octet plus loin que dans `maup.exe`).

**Dissolution** (`$DE9E`, modes 4 et 5 ; le mode 5 garde la palette) : 16 pas ; au pas s, la ligne j de chaque
bloc de 16 lignes prend le masque `$E08E[s + j]` (un point de plus par groupe de 16) et recopie ces points de
l'écran de travail. Aucune attente de trame (`$DD6E` ne fait que calculer et écrire la palette) : la durée est
celle de la boucle `$DFB0`, 206 cycles par ligne et par groupe de 16 points (plein écran ≈ 1,65 s, bande de
texte < 0,1 s).

Moteur : `src/intro.cpp` lit tout dans les données Atari (script, textes, alphabet, motifs, images) et
l'exécute en temps réel, calé sur l'avancée de la musique (`AtariSound::score_position`) ; `--screenshot intro
f.bmp` avec `MAUPITI_INTRO_MS="t1;t2;…"` capture des instants (pilote hors ligne ; `MAUPITI_DEBUG` trace
l'instant de chaque commande). Script terminé ≈ 50 s ; les attentes de la commande 16 (boucles de calcul,
musique en cours) restent à vérifier.

## 17. Réécriture de la logique, fonction par fonction
* **Pont** (`engine/src/logic/bridge.hpp`) : une fonction de `MAUPITI1.EXE` est remplacée par une coroutine C++ ; elle
  ne rappelle plus aucune fonction d'origine, et l'état du jeu reste en `DS:0x166` (`GameState`).
* **Déplacements** : `0x97CE` (Atari : archive 6, `$CDC2`, mêmes constantes) → `engine/src/travel.cpp`.
  Blocs 6 (texte), 7 (destination ; 101-254 : fin de partie, 255 : choix sur écran) et 8 (durée, 60 = 5 minutes ;
  forme perdue = durée / 96), six lignes par lieu ; `DS:0xA79` = nombre de lignes ouvertes par lieu.
  Choix sur écran : 0x113-0x116 (zone → lieu) ; portes à clef : 0x1B2-0x1B7 (lieu, zone, heures, objet).
  À l'arrivée : objets qui apparaissent ou manquent (0x125-0x128 ; partie finie si le joueur a pris l'objet), puis, si
  quelqu'un est passé depuis la dernière visite (`DS:0xAB5`, 30 mots), tout est refermé et chaque ouverture oubliée
  coûte 2 points de confiance.
  Écart avec le guide : plage Sud → embarcadère dure 14 minutes dans la table Atari, 20 selon le guide.
* **Actions et objets** : les seize verbes, le menu « Vous-même », l'inventaire (`engine/src/actions.cpp`), la fouille
  (`engine/src/search.cpp`), les conséquences et l'énigme des bénitiers (`engine/src/events.cpp`), soit 21 fonctions de
  `0x9D70` à `0xD801`. Les tables se lisent dans `LogicTables`, les changements d'état passent par `GameState::apply`.
  Une zone montrée peut en remplacer une autre (porte ouverte / fermée, blocs 0x1AF-0x1B1) : « ouvrir » et « fermer »
  remontent à la zone d'origine. L'original lit parfois après la fin d'un bloc (zones du lieu 8, textes de refus 0x81 et
  0x82) : `LogicTables::beyond` reproduit cette lecture.
* **Emploi du temps** : `0x38DE` (Atari : archive 6, `$D066`) → `engine/src/schedule.cpp`, avec le panneau de droite :
  forme (`0x69E`), présents (`0x8E0`), cadran (`0xCC5`) et suppléments du décor (`0x479`, blocs 0x11C-0x11F, ressource 2).
  L'horloge avance par pas de 5 minutes (60 unités) ; la demi-heure écoulée coûte un point de forme et déclenche, dans
  l'ordre : heures dangereuses du lieu (0xBD, 0xBE), fin du séjour (demi-heure 0x5E), compte à rebours `DS:0x88A` (il
  attend que le joueur soit seul), objets que les personnages déplacent (0x120-0x124 ; partie finie si le joueur les a
  pris), marée, visiteur qui trouve le joueur sur place (0x125-0x128), zones du décor (0x1DC-0x1DF), présents (bloc 0 :
  neuf lieux par demi-heure), bruits entendus d'un autre lieu (0xED-0xF0).
  `DS:0x890` est le pourcentage d'indices **affiché** : il n'est revu qu'aux heures justes (et non à minuit).
* **Filatures** : `0xC5CD` (Atari : archive 6, `$27D2E`) → `engine/src/tail.cpp`. Une étape = une demi-heure ; le joueur se
  place au lieu voisin donné par le bloc 9 et y reste en quittant la carte. Tant que personne n'a quitté le lieu de départ,
  aucun risque ; ensuite, à la 2e étape 1 chance sur 6 d'être surpris, à la 3e 1/5, à la 4e 2/5, à la 5e 3/5, puis
  4/5, 5/6…. Être surpris coûte 2 points de confiance et ouvre l'interrogatoire ; le même personnage ne se
  laisse plus suivre (`DS:0x7E`) tant qu'un autre n'a pas surpris le joueur.
  Dehors (lieux 9 à 15), on ne peut pas suivre de 21 h à 6 h : c'est ce que disent les deux versions du programme, le guide
  dit de 22 h à 8 h.
* **Interrogatoires** : `0xADD4` (accueil, enchaînement des questions), `0x8A43` (un échange), `0x87D4` (questions),
  `0x63A3` (règles), `0x1773` (une réplique) → `engine/src/talk.cpp`. L'accueil fixe l'**hostilité** (1 à 7, + 2 pour la
  même personne deux fois de suite) et coûte de 0 à 3 points de confiance ; au-delà de 3, elle ne répond plus tant qu'on ne
  lui a pas donné un objet qui lui plaît, de l'argent ou des coups. La **contrainte** (`DS:0x88`) monte avec ces trois moyens
  (cadeau 4 + 1, argent 2 + 1, coups 1 + 1), baisse d'un point à chaque réplique et compte 8 pour une déclaration opposée :
  une règle passe à l'étape suivante si la contrainte atteint le seuil de l'étape. Montrer un objet coûte 2 points de
  confiance, proposer de l'argent 1, menacer 10 en tête à tête et 40 devant témoins. (Le guide
  compte 2 points pour une corruption réussie : les deux programmes n'en retirent qu'un, réussie ou non.) Sans clic pendant 300 unités de temps
  du jeu, la personne s'en va. `Game::talk()` donne tout cela à la fenêtre de test.
* **Énigmes, dangers et fins** → `engine/src/endings.cpp` : déroulement d'une partie (`0xEBC8`), début (`0xD8B6`), choix
  d'une action (`0xD9D8`), panneau de droite (indices, personnage abordé), étourdissement et réveil, écrans de fin,
  piano (`0x767F`, cas 6), questionnaire (`0x5450`), lettre et épilogue.
  Assommé ou mis à la porte : une demi-heure et un quart de la forme. Avant un écran de mort, le jeu attend la fin de l'air (Atari `$B8D4`).
  **Piano** : une pièce fait jouer un des quinze airs ; pied tourné, une feuille s'ajoute dans sa cache. `DS:0x88A` : imprimée
  le 31 (de 12 h à 17 h 30), elle coûte la vie vers 15 h dès que le joueur est seul ; à partir du 1er à 7 h (-1), aucun danger.
  **Questionnaire** (blocs 0x1F9-0x202) : 33 questions, dont 14 de rattrapage posées après une erreur ; la moindre erreur fait
  perdre, la note (sur 100) ne choisit que le commentaire. Deux réponses attendues diffèrent du guide, sans effet (0 point,
  après une erreur) : l'arme du crime (« inconnue », guide : un rasoir), la vente de drogue (Marie, guide : Roy).
  Écart voulu : après la victoire, l'original attend sans fin qu'on éteigne la machine ; ici, un clic lance une autre partie.
* **Barre de menus et sauvegarde** : `0xE220` (Atari : archive 6, `$29D6C`), `0xE1DC` (`$29D20`), et les dessins de la
  bibliothèque `0xF230`, `0xF2EC`, `0xF409`, `0xF4CE`, `0xF594`, `0xF65A`, `0xF7E4` → `engine/src/menus.cpp`.
  Un menu s'ouvre au survol de son titre (`y` < 12) et se ferme au clic. Titres et largeurs : 0xF3, 0x102 ; textes : 6 (« Aller »),
  0xF9 (« Actions », deux colonnes de 8), 0xFA (« Vous-même »), 0xFB (« Fichier »). Le bouton droit refait le dernier choix de
  « Inventaire », « Actions » ou « Vous-même ». L'heure s'arrête sous « Vous-même » et « Fichier ».
  La position de la souris est transmise à la logique à chaque mouvement (`Game::update`) ; un clic pas encore lu garde la sienne.
  **Sauvegarde** : 3 058 octets (`$BF2`), même ordre que l'archive 23 : l'état seul, sans l'action en cours. Écrite dans un
  fichier provisoire, puis renommée. Les sauvegardes d'avant cette étape (2 459 octets, état de la logique PC) se relisent.
* **Dessin des lieux** : `0x41CB` → `engine/src/scene.cpp` : décor, sprites selon les ouvertures, objets posés, reflets montrés
  par la loupe, portraits, carte, panneaux, messages et transitions. Un objet agrandi prend les couleurs du lieu : table du
  bloc 0xBF (16 octets par lieu), ou 0xF2 pour une page ou un autre document, transmise au service 14.
* **Documents** : `0x2E52` → `engine/src/documents.cpp` : lettres, journaux, carnets, livres (titres : blocs 0x14F, 0x150).
  Encre Atari : 11 pour les pages, 5 pour les carnets (PC : 5 et 0) ; un carnet n'est pas rétréci d'un point comme sur PC.
  Dans un livre, le dernier titre survolé reste choisi quand la souris s'en va, comme dans l'original.
  **Messages codés** : le mot haut du numéro de texte (bloc 0x13A) désigne un second texte (positif) ou un motif (-1 à -15,
  table Atari `$13A34`) : ses lettres ressortent en noir dans le premier texte, les autres sont gris-bleu. Ce sont les
  64 caractères du guide (« Décoder un message ») : objets 139 et 25, 162, et 48 (jardin). Les objets 174-201 sont les
  feuilles imprimées par un mauvais air, avec un motif.
  Un texte lu peut valoir un indice (bloc 0x1D4) ; il partage ses marques « déjà compté » avec les répliques (0x1D0).
* **Œil au beurre noir** : archive 15, entrée 3 × personnage + 3 (Atari `$1226E`, places `$11F9E`), à l'abord (service 26) et au coup
  reçu (service 19).
* **Visage qui parle** (`engine/src/face.cpp`) : `$120C2` découpe le visage au repos (32 × 42 points en `$11F9E`), le recopie neuf
  fois et dessine par-dessus l'entrée 3 × personnage + 2, puis la marque des coups : 3 expressions × 3 ouvertures de la bouche.
  La réplique (`$BEA4`) transforme les phonèmes (archive 17) en sons élémentaires (`$BF7C`, `$C688` à `$CD2D`), joués depuis l'archive 16.
  Chaque son, sauf les liaisons, fixe l'ouverture (tables `$CD4E` et `$CD64`) ; un silence ferme la bouche. L'expression suit l'une
  des quatre suites de `$D0DE` (expression, nombre de sons), tirée au sort à chaque réplique. Rien ne bouge hors des répliques.
  Une note « récitée » n'anime pas le visage (l'original dessine alors hors de l'écran).
  **Écart choisi** : l'original dit la réplique par synthèse ; ici les images sont réparties sur la voix enregistrée, en
  proportion du son déjà entendu, et la bouche se ferme quand elle se tait (`VoiceShape`, `LipSync`). Sans enregistrement : rythme de l'original.
  **Contrôle** : `--controle-visages P/N` exécute `$120C2` et `$BEA4` (Musashi) : images point par point (9 personnages, avec et
  sans coups), sons élémentaires et suite des images des 450 répliques avec les 4 suites ; aucun écart, instants à 2 ms près.
* **Voix d'origine** (`PhoneticScript::read`, `SynthVoice`) : la boucle `$C066` lit les sons élémentaires dans l'archive 16 (places en
  tête, échantillons à partir de `$508`) : deux valeurs de 4 bits par octet, chacune choisissant un écart de `$C2A0` ajouté au
  niveau, qui repart de 128 à chaque son. Octet `$61` : volume (`$C07E` : 1, 1/2, 3/4, 5/4, 3/2) ; `$66` : hauteur. Le niveau (0 à
  255) devient trois volumes de la puce sonore (`$C2C0`, `$C3C0`, `$C4C0`). La hauteur est la vitesse de lecture : 328 + 10 × attente
  cycles par échantillon, attente = 18 - 2 × hauteur du personnage (environ 16 kHz pour une hauteur nulle).
  L'original coupe les interruptions (`$C026`) : musique et compteur du jeu s'arrêtent pendant la réplique, et le jeu reprend dès
  qu'elle est finie. Le moteur fait de même avec ces voix (`Game::original_voice`), pas avec les voix enregistrées.
  **Contrôle** : `--controle-voix P/N` exécute `$BEA4` (Musashi) pour les 450 répliques : 18,3 millions de niveaux, aucun écart,
  instants à 3 ms près.
* **Transitions d'écran** (`engine/src/screen_effect.cpp`) : `$D424` (enveloppe `$194A4`), sept modes : 0 fondu depuis le noir,
  1 fondu au noir (24 crans, une composante de couleur à la fois), 2 cadre qui s'ouvre sur l'écran noir, 3 cadre qui se ferme et
  noircit, 4 trame + couleurs, 5 trame seule, 6 couleurs seules. Trames : effet -1 = une des six de `$E08E` au hasard en 16 passages,
  -2 = les mêmes en 8 passages (deux lignes de masques réunies). En mode 4, les 24 crans de couleur sont répartis entre les passages.
  Durées (68000) : plein écran 1,7 s en trame fine, 0,9 s en trame large ; cadre 1 s à l'ouverture, 0,74 s à la fermeture ; fondu 0,37 s.
  À l'ouverture d'un interrogatoire, d'un document ou de la carte, et au retour, l'original tire au sort entre les cadres et les fondus.
  **Moteur** : la logique dessine d'avance l'écran suivant ; les effets attendent dans une file que `Game::update` joue avant de lui
  rendre la main. La logique attend, mais le compteur du jeu avance (comme sur Atari, où l'interruption d'écran le tient) ; le curseur est celui du moment de l'appel, et les sons demandés après
  un effet partent après lui. `Game::transitions = false` les rend immédiates (contrôle des trajets, qui joue en temps réel).
  **Contrôle** : `--controle-transitions P/N` exécute `$D424` (Musashi) sur 197 effets : points et durée de chaque étape, couleurs à
  chaque étape (modes 0 à 3) ou à chaque passage (4 et 5) ; aucun écart, instants à 2 ms près.
* **Pauses** : `$105D6` attend n trames de 20 ms (compteur `$105F4`, interruption d'écran). Onze appels dans le programme Atari, dont dix
  repris par `Game::pause` : 11 trames avant de toucher un objet (`$1FE68`) et avant le menu d'une personne (`$295B4`), 15 avant de
  choisir un endroit à l'écran (`$247B2`), 10 quand la herse retombe (`$22B44`), 5 à la fin d'une filature (`$286EC`, `$2875A`), 250 à
  l'ouverture de la grille et avant le questionnaire (`$220E8`, `$1EF3A`), 250 pour lire une réplique quand la voix est coupée
  (`$1AF14`), 110 dans la cabine après un bruit entendu (`$1DA9A`). La version PC attend 10 trames au lieu de 11.
  Un bruit entendu (16 h 30, 4 h 30, 7 h…) bloque aussi le jeu jusqu'à la fin du son (`$B8D4` → `Game::wait_tune`), environ 5 s.
  Le décor bouge pendant les pauses ; un clic fait pendant une pause est lu après.
  **Écart choisi** : `$189BA` ramène le curseur en haut de l'écran point par point (onzième appel, 1 trame, `$18AC0`) ; ici la souris est
  celle du joueur, on ne la déplace pas. La longue boucle vide de `$20876` n'est appelée par personne.
* **Compteur du jeu** : +2 toutes les 101 trames à 50 Hz (`$10646`, `$10854`), soit 2,02 s ; 60 valent cinq minutes de jeu.
* **Contrôle des lieux** : `--controle-lieux P/N` ouvre chaque document page par page, montre et lit les 202 objets, et entre
  dans chaque lieu dans douze états tirés au sort. Tous les contrôles comparent aussi les tables tenues hors des variables :
  noms du sac et de la main, reflets et leurs places, bornes de la souris. (Pour une place vide, l'original lit un nom avant la table
  et ne l'affiche jamais : elle est ignorée.)
* **Démarrage** : `0xEF3C`, `0x2722`, `0x86D9` → `engine/src/startup.cpp` : place des zones en mémoire (mêmes adresses que
  l'original), tables, interface, cadre, puis une partie après l'autre. Les tailles des 516 blocs de l'archive 9 y sont
  cumulées une fois pour toutes. Le jeu n'exécute plus une seule instruction 8086 (`Bridge::run`, `Bridge::step`).
* **Données Atari seules** : ressource n → archive `map.bin[n]`, même rang d'entrée que sur PC. Les tables PC et Atari ne
  diffèrent (352 octets) que par les tailles d'images et quelques couleurs. Textes : longueurs dans l'archive 7, messages dans
  l'archive 8, alphabet dans l'archive 0 (`$13EC9`) ; les 1 589 textes sont identiques à ceux de `G3.CON`. L'ancien moteur
  reprenait l'image PC quand l'image Atari était placée trop loin (meuble du lieu 7, un point au lieu 30) : corrigé.
* **Décor derrière un portrait ou la carte** : ses animations s'arrêtent (les vagues bougeaient encore par endroits).
* **Contrôle des menus** : `--controle-menus P/N` : 160 parties de survols, clics, bouton droit et temps qui passe tirés au
  sort ; chaque sauvegarde est comparée puis reprise. L'original lit x puis y : le contrôle déplace la souris en deux temps.
* **Contrôle des fins** : `--controle-fins P/N` joue dans les deux logiques la solution des bénitiers, le questionnaire (sans
  faute, au hasard, puis une partie par question), le piano, chaque lieu dangereux, l'épuisement, la confiance perdue, le
  dernier soir et le panneau de droite. Les deux logiques partagent le dessin : seules les captures (`MAUPITI_SUITES`)
  révèlent une image absente, comme les bénitiers restés noirs (4e ressource du groupe 6 oubliée dans `host.cpp`).
* **Éléments animés** (service 50) : entrée 3 de l'archive du lieu, enregistrement de type `0x0E` : un masque de programmes
  par élément, puis des mouvements à heure fixe [heure, (élément, état)*]. Un programme a quatre parties séparées par
  `FFFE` : fermé, ouvert, fermeture, ouverture. L'état n'est gardé d'une visite à l'autre que pour les ressources 0, 1, 5,
  11, 15, 19, 25, 27 et 29 (table Atari `$10E54` ; 0 et 1 partagent le leur), dont l'archive est celle de `rooms.txt` (15 : lieu 16, archive 39).
  Les masques comptent aussi les sprites mobiles (§ 13), dont l'élément 0 du jardin (robinet, lieu 12).
* **Contrôle des actions** : `--controle-actions P/N` joue des suites au hasard, `--controle-actions-ciblees P/N` chaque
  réponse particulière de chaque lieu, les bénitiers et les objets à secret, dans les deux logiques, et compare variables
  et image après chaque action. `MAUPITI_ECARTS=préfixe` garde les deux images d'une différence ; `MAUPITI_SUITES=préfixe`
  l'image finale de chaque suite. Un personnage présent prend la parole : le contrôle clique sur « Stop », sinon toutes
  les actions suivantes tomberaient dans l'interrogatoire et ne prouveraient rien.
* **Contrôle du temps et des filatures** : `--controle-temps P/N` laisse passer le temps dans chaque lieu, de la première à
  la dernière demi-heure ; `--controle-filatures P/N` suit chaque personnage à chaque demi-heure (« Suivre »,
  « Abandonner », bouton droit).
* **Contrôle des interrogatoires** : `--controle-interrogatoires P/N` joue, dans les deux logiques, 24 interrogatoires au hasard
  par personnage (un quart dans sa chambre ; tous les choix des menus) puis chaque règle, étape par étape : question,
  déclaration ou contrainte voulue, question reposée. Il compare variables, image, réplique, numéro et hauteur de la voix.
* **Contrôle des trajets** : `maupiti --controle-trajets P/N` rejoue chaque trajet avec l'original puis avec la réécriture et compare
  les variables et l'image (environ une minute avec sept processus, P de 0 à 6 et N = 7).

## 18. Contrôles sans émulateur (2026-12-29)

Les émulateurs ont été retirés après une dernière comparaison complète avec les programmes d'origine (446 parties). Restaient
27 trajets sur 614 dont l'image diffère de quelques points, sans variable différente : c'est la phase d'une animation (l'écart
disparaît en laissant passer 20 ou 45 tranches de plus) ; et un faux écart, le contrôle ayant mis en main un objet 255 qui
n'existe pas.

Avant le retrait, `--noter` a relevé 6 970 empreintes (FNV-1a de l'état, de l'image et du son : `engine/controles/empreintes.txt`,
sans donnée du jeu). Le moteur sans émulateur les redonne toutes. Elles détectent un changement ; elles ne prouvent plus la
fidélité à l'Atari. Pour comparer de nouveau à l'original, reprendre le commit `424e1dd`.
