#!/usr/bin/env bash
# azahar_debug.sh — Azahar oracle/debug harness for the Pinball 3DS port.
#
#   stop                closes ALL open Azahar sessions
#   run                 stop + launches the LATEST build (build/3ds/pinball.3dsx)
#   shot [name]         single screenshot -> $SHOT_DIR
#   loop <n> <sec>      n captures <sec> s apart (timer loop)
#
# Each capture is written to SHOT_DIR (default
# /tmp/opencode/azahar_shots/) and its path is printed as a single line
# on stdout — designed to be called by the agent (detach `loop` with
# setsid in the background, then read the produced PNGs).
#
# Robustness: every capture goes through timeout(1) (no infinite hang
# if the portal or grim misbehaves) and a failed capture never stops
# the loop; launch reuses run_azahar.sh (a single source of truth
# for startup + GDB stub).
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SHOTS="${SHOT_DIR:-/tmp/opencode/azahar_shots}"
mkdir -p "$SHOTS"

stop() {
    # Bracketed pattern: a command line containing "[a]zahar"
    # never matches the regex [a]zahar itself — otherwise the script
    # would kill itself (a trap paid for several times in session).
    # We target the binary AND the AppRun mount (window title / mount).
    pkill -f '[a]zahar\.appimage' 2>/dev/null
    pkill -f '[m]ount_azahar' 2>/dev/null
    pkill -f '[A]ppRun\.wrapped.*pinball' 2>/dev/null
    sleep 1
    pkill -9 -f '[a]zahar\.appimage' 2>/dev/null
    pkill -9 -f '[m]ount_azahar' 2>/dev/null
    pkill -9 -f '[A]ppRun\.wrapped.*pinball' 2>/dev/null
    sleep 0.5
    echo "azahar: sessions closed (remaining: $(pgrep -fc '[m]ount_azahar|[a]zahar\.appimage' 2>/dev/null || true))"
}

run() {
    local rom="$ROOT/build/3ds/pinball.3dsx"
    if [ ! -f "$rom" ]; then
        echo "run: not found $rom — run ./platform/tools/build.sh 3dsx first" >&2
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
        echo "shot: capture failed -> $out" >&2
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
