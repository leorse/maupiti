# Voix : problèmes à reprendre

Relevé des défauts de voix constatés en jouant. À traiter ensemble, quand le générateur sera réinstallé
(`third_party/tts/qwen` manque sur ce PC ; les textes s'obtiennent par `maupiti.exe --textes out/textes.json` ; voir
`tools/tts/README.md`).

## Fichiers à générer (20)

La table des locuteurs est corrigée (`voix/speakers.txt`, `voix/repliques.json`), les enregistrements manquent : le jeu
joue « voix manquante ».

| Réplique | Quand | Personnages à générer |
|---|---|---|
| 299 | on propose trop peu, ou on n'a pas d'argent | les neuf |
| 355 | on donne un objet sans intérêt pour la personne | tous sauf Bruce |
| 357 | on menace de frapper | Maguy, Sue, Anita |

Commande : `generer_voix.bat` (ne crée que les fichiers manquants).

## Répliques encore sans locuteur

58, 244 et 429 : aucun personnage connu ne les dit.

## Constats

| Date | Constat | État |
|---|---|---|
| 28/12/2026 | Maguy, à qui on donne un revolver, répond (355) avec la voix de Bruce | attribution corrigée, fichier à générer |
