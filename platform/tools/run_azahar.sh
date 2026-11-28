#!/usr/bin/env bash
# Launches Azahar with the GDB stub and waits for the connection.
# Usage : run_azahar.sh <path/to/app.3dsx> [port]
#
# WARNING: the correct binary is $HOME/Apps/azahar.appimage (13 oct,
# 103 MB) — it fixes several GDB stub bugs. DO NOT use
# $HOME/Apps/azahar.AppImage (20 juil, 101 MB): its GDB is broken.
set -u
REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
APP="${1:-$REPO_ROOT/build/3ds/pinball.3dsx}"
PORT="${2:-34567}"
LOG="/tmp/opencode/azahar_$$.log"
AZAHAR="$HOME/Apps/azahar.appimage"

if [ ! -x "$AZAHAR" ]; then
    echo "AZAHAR_MISSING $AZAHAR" >&2
    exit 1
fi

cd "$(dirname "$APP")" || exit 1
# GUI environment: the harness shell has a stripped env (no
# DISPLAY / XDG_RUNTIME_DIR / WAYLAND_DISPLAY — Qt failures on 27/10:
# « could not connect to display » + « wl_display No such file »).
# We set the Wayland session defaults (GNOME or sway): native wayland
# plugin, xcb possible via AZAHAR_QT_PLATFORM=xcb. WAYLAND_DISPLAY is
# discovered from the real socket when unset — sway often lands on
# wayland-1, a blind wayland-0 default breaks there.
XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
if [ -z "${WAYLAND_DISPLAY:-}" ]; then
    for _wl in "$XDG_RUNTIME_DIR"/wayland-*; do
        [ -S "$_wl" ] || continue
        WAYLAND_DISPLAY="$(basename "$_wl")"
        break
    done
fi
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
