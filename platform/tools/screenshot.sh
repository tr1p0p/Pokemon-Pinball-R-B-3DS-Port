#!/usr/bin/env python3
"""Capture d'écran sous GNOME/Wayland — xdg-desktop-portal (la voie autorisée).

usage: screenshot.sh [sortie.png] [--ui]
  défaut  : capture de tout l'écran, après le dialogue GNOME
            « Autoriser la capture d'écran ? » à VALIDER (une fois).
  --ui    : ouvre l'UI de sélection GNOME pour viser la fenêtre Azahar.

Pourquoi pas les alternatives :
  - gnome-screenshot (Fedora, v41) : Shell.NotFoundError (API supprimée).
  - org.gnome.Shell.Screenshot direct : AccessDenied « not allowed ».
  - xdg-desktop-portal : LE mécanisme Wayland natif de GNOME, avec
    consentement utilisateur — c'est celui-ci.
"""
import os
import shutil
import sys

import gi

gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib  # noqa: E402

OUT = "/tmp/opencode/shot_%d.png" % os.getpid()
INTERACTIVE = False
for a in sys.argv[1:]:
    if a == "--ui":
        INTERACTIVE = True
    else:
        OUT = a
os.makedirs(os.path.dirname(OUT), exist_ok=True)

bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
responses = {}


def _on_response(conn, sender, path, iface, member, params, _ud):
    responses[path] = params


# signature PyGObject : (sender, interface, member, object_path, arg0,
#                        flags, callback, user_data)
bus.signal_subscribe(
    "org.freedesktop.portal.Desktop",           # sender
    # LE PIÈGE : le signal Response porte l'interface
    # org.freedesktop.portal.Request (member=Response) — jamais
    # "org.freedesktop.portal.Request.Response" : ce filtre ne matchait
    # JAMAIS, la réponse pourtant livrée en unicast vers notre connexion
    # était ignorée → attente jusqu'au timeout (diagnostic dbus-monitor
    # du 2026-10-27 : signal vu sur le bus, callback muet).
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


GLib.timeout_add_seconds(120, _timeout)   # laisse le temps de valider le dialogue
GLib.timeout_add(100, _poll)
print("En attente de la validation GNOME (dialogue à accepter)...", flush=True)
loop.run()

resp = responses.get(req_path)
if resp is None:
    print("timeout: pas de réponse (dialogue refusé ou ignoré)", file=sys.stderr)
    sys.exit(3)
code, results = resp.unpack()
if code != 0:
    print("refusé/annulé (code %d)" % code, file=sys.stderr)
    sys.exit(2)

uri = results.get("uri", "")
src = ("/" + uri[len("file://"):]) if uri.startswith("file://") else uri
if not src or not os.path.exists(src):
    print("uri introuvable: %r" % uri, file=sys.stderr)
    sys.exit(4)
shutil.copyfile(src, OUT)
print(OUT)
