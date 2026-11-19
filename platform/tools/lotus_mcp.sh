#!/usr/bin/env bash
# LOTUS MCP server wired to this repository (CITnLO backend: logs, events,
# backtrace, GPU capture and the loopback GDB server — all refused by AZAHAR).
#
# Usage:  platform/tools/lotus_mcp.sh            (stdio JSON-RPC, for OpenCode)
#         platform/tools/lotus_mcp.sh --help     (this text)
#
# host.json is regenerated on every start: the worker path must stay valid and
# the approved assets track the current build/ tree. Data (cards, logs,
# captures) lives in platform/tools/lotus-data/ and survives restarts.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
lotus=$here/lotus
data=$here/lotus-data
cfg=$data/host.json

if [ "${1:-}" = "--help" ] || [ "${1:-}" = "-h" ]; then
    sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//'
    exit 0
fi

if [ ! -x "$lotus/usr/bin/lotus-mcp" ]; then
    echo "LOTUS: $lotus/usr/bin/lotus-mcp is missing." >&2
    echo "Re-extract the AppImage:" >&2
    echo "  cd $here && ./LOTUS-*.AppImage --appimage-extract && mv squashfs-root lotus" >&2
    exit 1
fi

mkdir -p "$data/sessions"
cat > "$cfg" <<EOF
{
  "worker": "$lotus/runtimes/citnlo/ctr-worker",
  "storage_root": "$data/sessions",
  "assets": {
    "pinball": "$root/build/3ds/pinball.3dsx",
    "elf": "$root/build/pinball_port.elf"
  },
  "allow_control": true
}
EOF

exec "$lotus/usr/bin/lotus-mcp" "$cfg"
