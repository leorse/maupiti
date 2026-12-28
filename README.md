# Maupiti Island — réécriture native

Réécriture complète, native Windows, du jeu d'aventure *Maupiti Island*
(Lankhor, 1990-1991), avec les graphismes et la musique de la version Atari ST
et de vraies voix de synthèse à la place de la synthèse vocale d'origine.

Le dépôt ne contient **aucune donnée du jeu** : au premier lancement, le moteur
extrait les ressources de vos propres fichiers d'origine (disquettes Atari ST au
format `.STX` **et** version PC DOS).

## Organisation

| Dossier | Contenu |
|---|---|
| `tools/` | outils d'analyse et de génération des voix (Python 3), inutiles pour jouer |
| `docs/` | formats de fichiers, notes de rétro-ingénierie, empreintes des originaux |
| `engine/` | le moteur (C++20 / SDL2) — voir `engine/README.md` |
| `originals/` | vos fichiers d'origine, en lecture seule (non versionné) |
| `data/` | données du jeu, extraites par le moteur (non versionné) |
| `out/` | résultats des outils Python (non versionné) |

## Extraire les données

Placer les deux disquettes `.STX` et les fichiers de la version PC (`maup.exe`,
`MAUPITI1.EXE`, `G1.CON` … `G6.CON`, `DEMOFR.MAU`) dans `originals/`, sous-dossiers
et noms de disquettes libres, puis lancer le jeu : il remplit `data/` et n'y touche
plus tant qu'elle est complète. Options : voir `engine/README.md`.

Les outils d'analyse (`tools/re`, `tools/emu`, `tools/tts`) lisent, eux, les fichiers
intermédiaires (PNG, JSON…) des scripts Python :

```sh
# Version PC (dossier contenant maup.exe, G1.CON … G6.CON, MUS.HUF, SND.HUF)
python tools/extract_pc.py originals/pc out/pc

# Version Atari ST (les deux disquettes .STX)
python tools/extract_atari.py originals/atari/set1/disk_a.stx originals/atari/set1/disk_b.stx out/atari/set1
```

Puis `tools/convert_atari.py` (images, sons, correspondance des lieux).
`tools/build_pack.py` produit les mêmes données que le moteur (référence de test).

Documentation : `docs/formats.md` (formats de fichiers),
`docs/architecture.md` (architecture du jeu d'origine et API du moteur),
`PLAN.md` (avancement).

## Licence

Le décodeur d'images (`tools/maupiti/gfx.py`) est un port du code de ScummVM
(moteur Mortevielle), sous GPL v3 ou ultérieure ; l'ensemble du projet suit
donc la GPL v3+. *Maupiti Island* reste la propriété de ses ayants droit.
