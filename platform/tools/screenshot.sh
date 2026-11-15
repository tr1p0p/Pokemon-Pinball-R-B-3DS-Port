#!/usr/bin/env python3
"""Screen capture — auto-detects sway (grim/slurp) vs GNOME (xdg-desktop-portal).

usage: screenshot.sh [output.png] [--ui]
  default : whole screen.
            sway  : grim, no dialog.
            GNOME : after "Allow screen capture?" is ACCEPTED (once).
  --ui    : interactive selection to target the Azahar window.
            sway  : slurp region drag.
            GNOME : the GNOME selection UI.

Sway branch: grim uses wlr-screencopy (the compositor's own protocol) —
xdg-desktop-portal is GNOME-only and would hang there.

Why not the alternatives (GNOME):
  - gnome-screenshot (Fedora, v41): Shell.NotFoundError (API removed).
  - org.gnome.Shell.Screenshot directly: AccessDenied "not allowed".
  - xdg-desktop-portal: THE native GNOME Wayland mechanism, with
    user consent — this is the one.
"""
import glob
import os
import shutil
import subprocess
import sys

OUT = "/tmp/opencode/shot_%d.png" % os.getpid()
INTERACTIVE = False
for a in sys.argv[1:]:
    if a == "--ui":
        INTERACTIVE = True
    else:
        OUT = a
os.makedirs(os.path.dirname(OUT), exist_ok=True)


def _is_sway():
    """True when a sway compositor owns this session (stripped harness env
    included: SWAYSOCK may be missing, the IPC socket still sits in
    $XDG_RUNTIME_DIR). grim only runs under wlr-compositors, never GNOME."""
    if not shutil.which("grim"):
        return False
    if os.environ.get("SWAYSOCK"):
        return True
    xdg = os.environ.get("XDG_RUNTIME_DIR") or "/run/user/%d" % os.getuid()
    return bool(glob.glob(os.path.join(xdg, "sway-ipc.*.sock")))


def _grim_env():
    """grim must not inherit a stale WAYLAND_DISPLAY (a harness shell
    started under GNOME keeps wayland-0 while sway runs wayland-1 →
    « failed to create display »). Resolve the real socket."""
    env = dict(os.environ)
    xdg = env.get("XDG_RUNTIME_DIR") or "/run/user/%d" % os.getuid()
    env["XDG_RUNTIME_DIR"] = xdg
    wd = env.get("WAYLAND_DISPLAY") or ""
    if not wd or not os.path.exists(os.path.join(xdg, wd)):
        for s in sorted(glob.glob(os.path.join(xdg, "wayland-*"))):
            if s.endswith(".lock") or not os.path.exists(s):
                continue
            env["WAYLAND_DISPLAY"] = os.path.basename(s)
            break
    return env


def _grim_capture():
    env = _grim_env()
    if INTERACTIVE:
        sel = subprocess.run(["slurp"], capture_output=True, text=True,
                             env=env)
        if sel.returncode != 0 or not sel.stdout.strip():
            print("slurp: selection cancelled", file=sys.stderr)
            sys.exit(2)
        cmd = ["grim", "-g", sel.stdout.strip(), OUT]
    else:
        cmd = ["grim", OUT]
    subprocess.run(cmd, timeout=30, check=True, env=env)
    if not os.path.exists(OUT):
        print("grim: no output file %s" % OUT, file=sys.stderr)
        sys.exit(4)
    print(OUT)
    sys.exit(0)


if _is_sway():
    try:
        _grim_capture()
    except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as e:
        print("grim failed: %s" % e, file=sys.stderr)
        sys.exit(4)

# --- GNOME/Wayland: xdg-desktop-portal (the allowed way) ---
# PyGObject only needed on this path: a sway-only box may lack it.
import gi  # noqa: E402

gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib  # noqa: E402

bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
responses = {}


def _on_response(conn, sender, path, iface, member, params, _ud):
    responses[path] = params


# PyGObject signature: (sender, interface, member, object_path, arg0,
#                       flags, callback, user_data)
bus.signal_subscribe(
    "org.freedesktop.portal.Desktop",           # sender
    # THE TRAP: the Response signal carries the interface
    # org.freedesktop.portal.Request (member=Response) — never
    # "org.freedesktop.portal.Request.Response": that filter never matched,
    # and the reply, though delivered in unicast to our connection,
    # was ignored → waiting until timeout (dbus-monitor diagnosis
    # of 2026-10-27: signal seen on the bus, callback silent).
    "org.freedesktop.portal.Request",           # interface
    None,                                       # member
    None,                                       # object_path
    None,                                       # arg0
    Gio.DBusSignalFlags.NONE,                   # flags
    _on_response,                               # callback
    None,                                       # user_data
)

options = {"handle_token": GLib.Variant("s", "shot%d" % os.getpid())}
if INTERACTIVE:
    options["interactive"] = GLib.Variant("b", True)

ret = bus.call_sync(
    "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
    "org.freedesktop.portal.Screenshot", "Screenshot",
    GLib.Variant("(sa{sv})", ("", options)), None,
    Gio.DBusCallFlags.NONE, -1, None,
)
req_path = ret.unpack()[0]
print("REQ %s" % req_path, flush=True)

loop = GLib.MainLoop()
_state = {"done": False}


def _timeout():
    if not _state["done"]:
        _state["done"] = True
        loop.quit()
    return False


def _poll():
    if _state["done"]:
        return False
    if req_path in responses:
        _state["done"] = True
        loop.quit()
        return False
    return True


GLib.timeout_add_seconds(120, _timeout)   # gives time to accept the dialog
GLib.timeout_add(100, _poll)
print("Waiting for GNOME approval (dialog to accept)...", flush=True)
loop.run()

resp = responses.get(req_path)
if resp is None:
    print("timeout: no reply (dialog rejected or ignored)", file=sys.stderr)
    sys.exit(3)
code, results = resp.unpack()
if code != 0:
    print("rejected/cancelled (code %d)" % code, file=sys.stderr)
    sys.exit(2)

uri = results.get("uri", "")
src = ("/" + uri[len("file://"):]) if uri.startswith("file://") else uri
if not src or not os.path.exists(src):
    print("uri not found: %r" % uri, file=sys.stderr)
    sys.exit(4)
shutil.copyfile(src, OUT)
print(OUT)
