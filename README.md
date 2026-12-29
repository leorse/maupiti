<p align="center">
  <img src="resources/titre.jpg" alt="Maupiti Island">
</p>

<p align="center">
  <b>Portage natif Windows, non officiel, du jeu d'aventure de Lankhor (Atari ST, 1990)</b>
</p>

31 janvier 1954. Un cyclone a poussé votre bateau, le *Brisban*, à s'abriter à Maupiti, et une femme a disparu dans la nuit. Vous
êtes le détective Jérôme Lange. L'île vit sans vous attendre : neuf suspects vont et viennent selon leur emploi du temps, mentent, se confient ou
se vexent. À vous de fouiller, d'interroger et d'être au bon endroit au bon moment.

Ce projet fait tourner la **version Atari ST** de *Maupiti Island* directement sous Windows, sans émulateur.

> [!IMPORTANT]
> Projet de passionnés, **sans lien avec Lankhor ni ses ayants droit**. Le jeu original **n'est pas fourni** : il faut ses fichiers
> Atari ST pour jouer.

## Captures

| | |
|:---:|:---:|
| ![L'ancien comptoir colonial](resources/captures/comptoir.png) | ![L'embarcadère](resources/captures/embarcadere.png) |
| L'ancien comptoir colonial | L'embarcadère |
| ![La plage](resources/captures/plage.png) | ![Le salon](resources/captures/salon.png) |
| La plage | Le salon |
| ![Le puits](resources/captures/puits.png) | ![La salle des machines](resources/captures/machines.png) |
| Le puits | La salle des machines du *Brisban* |

### Les interrogatoires

| | |
|:---:|:---:|
| ![Maguy](resources/captures/maguy.png) | ![Bruce](resources/captures/bruce.png) |
| Maguy | Bruce |
| ![Juste](resources/captures/juste.png) | ![Anton](resources/captures/anton.png) |
| Juste | Anton |

## Voix d'origine ou voix améliorées

Tous les personnages parlent. Au lancement, vous choisissez comment :

- **voix d'origine** : la synthèse vocale de l'Atari ST, telle qu'on l'entendait en 1990 ;
- **voix améliorées** : de nouvelles voix françaises, une par personnage.

<p align="center">
  <img src="resources/captures/choix-des-voix.png" alt="Écran de choix des voix" width="640">
</p>

Les textes, la musique et les bruitages restent ceux de l'Atari. Quelques répliques n'ont pas encore leur voix améliorée.

## Installer et jouer

1. **Récupérer les fichiers du jeu Atari ST.** Le jeu et son manuel peuvent être téléchargés sur
   [lankhor.net](https://lankhor.net/), le site consacré aux jeux Lankhor :
   [page de téléchargement de *Maupiti Island*](https://www.lankhor.net/jeux.php?jeu=16&menu=tele), rubriques « Version Atari ST »
   et « Téléchargement du manuel ».
2. **Récupérer le portage** : décompresser `Maupiti.zip`, disponible dans les
   [versions publiées](https://github.com/leorse/maupiti/releases), ou [le compiler](#compiler).
3. **Mettre le zip du jeu Atari, sans le décompresser, dans le dossier `data/maupiti`.**
4. **Lancer `maupiti.exe`.** Au premier lancement, il extrait ce qu'il lui faut ; les disquettes ne servent plus ensuite.

Seules les images de disquettes **`.STX`** sont lues, telles quelles ou dans un `.zip`. Les noms de fichiers sont libres, et les
autres formats présents dans le zip sont ignorés. Si les disquettes manquent, le jeu l'indique et démarre dès qu'elles sont là.

## Côté technique

### Entièrement réécrit en C++

Le jeu est une réécriture complète en **C++20**, avec **SDL2** pour la fenêtre, le son et la souris. **Aucune émulation** : ni du
processeur, ni du système de l'Atari. Tout a été reprogrammé d'après l'étude du jeu d'origine :

- lecture des disquettes protégées et décompression de leurs archives ;
- logique : déplacements, emplois du temps, filatures, interrogatoires, énigmes, dangers et fins ;
- images, animations des décors, visages parlants et transitions d'écran ;
- pilote de son (musique et bruitages) et synthèse vocale par phonèmes.

### Comment les voix ont été refaites

Les voix améliorées ont été générées **en local**, sur la carte graphique d'un PC, sans service en ligne, avec
[**Qwen3-TTS** 1.7B](https://github.com/QwenLM/Qwen3-TTS) (licence Apache 2.0) :

1. chaque personnage est décrit par un texte (âge, timbre, caractère), dont le modèle *VoiceDesign* tire un extrait de référence ;
2. le modèle *Base* dit ensuite toutes les répliques du personnage en imitant cet extrait, pour que sa voix reste la même ;
3. un lexique corrige la prononciation des noms propres.

### Compiler

Avec [MSYS2](https://www.msys2.org/), dans son terminal **MINGW64** :

```sh
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-make mingw-w64-x86_64-SDL2
cd engine
mingw32-make            # engine/build/maupiti.exe
mingw32-make dist-zip   # dist/Maupiti.zip : le paquet à distribuer, sans donnée du jeu original
```

| Dossier | Contenu |
|---|---|
| [`engine/`](engine/README.md) | le jeu : code, options, mode de test, contrôles |
| [`docs/`](docs/) | [formats de fichiers](docs/formats.md) et [fonctionnement du jeu d'origine](docs/architecture.md) |
| [`voix/`](voix/) | voix améliorées |
| [`tools/`](tools/) | outils Python d'analyse et de génération des voix, inutiles pour jouer |

L'avancement est suivi dans [PLAN.md](PLAN.md).

## Prévu

- lecture des disquettes **Amiga** et **PC**, en plus de l'Atari ST ;
- **refonte graphique complète**.

## Licence et crédits

Le code est sous licence [**GPL v3**](LICENSE). Le décodeur d'images est dérivé de [ScummVM](https://www.scummvm.org/) (moteur
*Mortevielle*, GPL v3 ou ultérieure). Le décodeur Ogg Vorbis est [stb_vorbis](https://github.com/nothings/stb) (domaine public).

La licence ne couvre pas le jeu original : *Maupiti Island*, ses textes, ses images (captures de cette page comprises), sa musique
et ses personnages restent la propriété de leurs ayants droit.

**Le jeu original (Lankhor)** : Sylvian Bruchon (scénario), Dominique Sablons (illustrations), André Bescond (musique et
bruitages), Béatrice Langlois (synthèse vocale), Christian Droin, Bruno Gourier et Jean-Luc Langlois (réalisation).

Merci à [lankhor.net](https://lankhor.net/), qui fait vivre la mémoire de ces jeux.
