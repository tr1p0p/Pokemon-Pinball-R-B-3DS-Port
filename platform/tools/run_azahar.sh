#!/usr/bin/env bash
# Lance Azahar avec le stub GDB et attend la connexion.
# Usage : run_azahar.sh <chemin/vers/app.3dsx> [port]
#
# ATTENTION : le binaire correct est $HOME/Apps/azahar.appimage (13 oct,
# 103 Mo) — il corrige plusieurs bugs du stub GDB. NE PAS utiliser
# $HOME/Apps/azahar.AppImage (20 juil, 101 Mo) : il a un GDB défaillant.
set -u
APP="${1:-/home/tripop/Dev/Pokemon-pinball-ds/build/3ds/pinball.3dsx}"
PORT="${2:-34567}"
LOG="/tmp/opencode/azahar_$$.log"
AZAHAR="$HOME/Apps/azahar.appimage"

if [ ! -x "$AZAHAR" ]; then
    echo "AZAHAR_MISSING $AZAHAR" >&2
    exit 1
fi

cd "$(dirname "$APP")" || exit 1
# Environnement GUI : le shell harnais a un env depouille (pas de
# DISPLAY / XDG_RUNTIME_DIR / WAYLAND_DISPLAY — echecs Qt du 27/10 :
# « could not connect to display » + « wl_display No such file »).
# On pose les defauts de la session GNOME/Wayland : plugin wayland
# natif (la session est Wayland), xcb possible via AZAHAR_QT_PLATFORM=xcb.
XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-wayland-0}"
export XDG_RUNTIME_DIR WAYLAND_DISPLAY
setsid env QT_QPA_PLATFORM="${AZAHAR_QT_PLATFORM:-wayland}" \
    XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR" WAYLAND_DISPLAY="$WAYLAND_DISPLAY" \
    "$AZAHAR" -g "$PORT" -w "$(basename "$APP")" \
    > "$LOG" 2>&1 < /dev/null &
disown

for _ in $(seq 1 30); do
    if ss -ltn 2>/dev/null | grep -q ":$PORT"; then
        echo "AZAHAR_READY port=$PORT log=$LOG"
        exit 0
    fi
    sleep 1
done
echo "AZAHAR_TIMEOUT log=$LOG"
tail -5 "$LOG"
exit 1
