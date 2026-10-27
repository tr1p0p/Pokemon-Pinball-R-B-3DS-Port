#!/usr/bin/env bash
# azahar_debug.sh — harnais oracle/debug Azahar pour le port Pinball 3DS.
#
#   stop                ferme TOUTES les sessions Azahar ouvertes
#   run                 stop + lance le DERNIER build (build/3ds/pinball.3dsx)
#   shot [nom]          capture d'écran unique -> $SHOT_DIR
#   loop <n> <sec>      n captures espacées de <sec> s (boucle timer)
#
# Chaque capture est écrite dans SHOT_DIR (défaut
# /tmp/opencode/azahar_shots/) et son chemin est imprimé en seule ligne
# sur stdout — conçu pour être appelé par l'agent (détacher `loop` avec
# setsid en arrière-plan, puis lire les PNG produits).
#
# Robustesse : chaque capture passe par timeout(1) (pas de blocage
# infini si le portail GNOME répond mal) et une capture ratée n'arrête
# jamais la boucle ; le lancement réutilise run_azahar.sh (une seule
# source de vérité pour le démarrage + stub GDB).
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SHOTS="${SHOT_DIR:-/tmp/opencode/azahar_shots}"
mkdir -p "$SHOTS"

stop() {
    # Motifs entre crochets : une ligne de commande contenant "[a]zahar"
    # ne matche jamais le regex [a]zahar elle-même — sinon le script se
    # tuerait lui-même (piège payé plusieurs fois en session).
    # On vise le binaire ET le montage AppRun (titre de fenêtre / mount).
    pkill -f '[a]zahar\.appimage' 2>/dev/null
    pkill -f '[m]ount_azahar' 2>/dev/null
    pkill -f '[A]ppRun\.wrapped.*pinball' 2>/dev/null
    sleep 1
    pkill -9 -f '[a]zahar\.appimage' 2>/dev/null
    pkill -9 -f '[m]ount_azahar' 2>/dev/null
    pkill -9 -f '[A]ppRun\.wrapped.*pinball' 2>/dev/null
    sleep 0.5
    echo "azahar: sessions fermées (restantes : $(pgrep -fc '[m]ount_azahar|[a]zahar\.appimage' 2>/dev/null || true))"
}

run() {
    local rom="$ROOT/build/3ds/pinball.3dsx"
    if [ ! -f "$rom" ]; then
        echo "run: introuvable $rom — ./platform/tools/build.sh 3dsx d'abord" >&2
        exit 1
    fi
    stop
    exec "$ROOT/platform/tools/run_azahar.sh" "$rom"
}

shot() {
    local out="$SHOTS/${1:-shot_$(date +%s)}.png"
    out="${out%.png}.png"
    if timeout 60 "$ROOT/platform/tools/screenshot.sh" "$out" >/dev/null 2>&1 && [ -s "$out" ]; then
        echo "$out"
    else
        echo "shot: échec capture -> $out" >&2
        return 1
    fi
}

loop() {
    local n="${1:?usage: loop <n> <sec>}" sec="${2:-5}"
    local i=1
    while [ "$i" -le "$n" ]; do
        shot "loop_$(printf '%03d' "$i")" || true
        sleep "$sec"
        i=$((i + 1))
    done
}

case "${1:-help}" in
    stop) stop ;;
    run) run ;;
    shot) shot "${2:-}" ;;
    loop) shift; loop "$@" ;;
    *)
        sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'
        ;;
esac
