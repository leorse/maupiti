#!/bin/bash
# Rejoue tous les contrôles et compare le jeu à ses empreintes (empreintes.txt) ; environ une minute.
#   bash engine/controles/lancer.sh           comparer ; code 1 au moindre écart
#   bash engine/controles/lancer.sh --noter   noter les empreintes actuelles, après un changement voulu du jeu
# PROCESSUS : nombre de contrôles à la fois (6) ; EXE : le jeu à contrôler.
cd "$(dirname "$0")/../.." || exit 2
export EXE=${EXE:-engine/build/maupiti.exe} NOTER=$1 SORTIES=$(mktemp -d)
partie() {
    timeout 300 "$EXE" "--controle-$1" "$2" $NOTER > "$SORTIES/$1_${2%/*}" 2>&1 || echo "$1 $2" >> "$SORTIES/echecs"
}
export -f partie
liste() { for ((k = 0; k < $2; ++k)); do echo "$1 $k/$2"; done; }
{ liste interrogatoires 40; liste actions-ciblees 30; liste actions 30; liste lieux 40; liste temps 20; liste sons 30; liste filatures 20
  liste fins 20; liste menus 20; liste trajets 20; liste visages 8; liste voix 8; liste transitions 2; liste decors 8
} | xargs -P "${PROCESSUS:-6}" -I{} bash -c 'partie {}'
code=0
if [ -f "$SORTIES/echecs" ]; then
    code=1
    while read -r nom morceau; do
        echo "ÉCART : --controle-$nom $morceau"
        grep -aE "différent$|inconnue$|absente|échoue|rreur" "$SORTIES/${nom}_${morceau%/*}" | head -5
    done < "$SORTIES/echecs"
fi
if [ -n "$NOTER" ] && [ $code = 0 ]; then
    grep -ahE '^[a-z-]+ [^ ]+ [0-9a-f]{16}$' "$SORTIES"/*_* | LC_ALL=C sort > engine/controles/empreintes.txt
    echo "$(wc -l < engine/controles/empreintes.txt) empreintes notées"
elif [ $code = 0 ]; then
    echo "aucun écart ($(wc -l < engine/controles/empreintes.txt) empreintes)"
fi
rm -r "$SORTIES"
exit $code
