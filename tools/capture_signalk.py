#!/usr/bin/env python3
# OpenBathy - outils : capture d'un vrai serveur Signal K alimenté par HydroSim (essai T12, A-VALIDER Q42)
# Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# SPDX-License-Identifier: GPL-2.0-or-later
"""Fait tourner HydroSim en temps réel sur tests/hydrobridge/data/set_t12.json (sorties UDP vers un serveur
signalk-server local) et enregistre en même temps :
- chaque écriture de HydroSim (sorties « yd », « sonde0183 », « gnss0183 ») comme make_nmea_capture.py ;
- chaque message reçu du serveur Signal K par WebSocket (sortie « sk »), à son heure de réception ramenée au temps
  simulé (horloge monotone du PC ; origine estimée sur les écritures de HydroSim, qui suit la même horloge).
HydroSim n'est pas modifié (moteur appelé avec une fonction `monitor`). Données SIMULÉES.

  capture_signalk.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim [--serveur 127.0.0.1:3000] [--duree 240]
                     [--out F] [--verite V] [--defauts D]

Lancer avec le Python de HydroSim (son environnement .venv), le serveur Signal K démarré. Abonnement : les chemins
lus par HydroBridge (A-VALIDER Q42 b), toutes sources, à chaque changement ; sans jeton (lecture anonyme, Q42 f).
Format : celui de make_nmea_capture.py ; lignes « sk » : somme et gnss_utc_ns à « - », phrase = texte JSON reçu.
"""

from __future__ import annotations

import argparse
import base64
import json
import os
import socket
import struct
import sys
import tempfile
import threading
import time
from datetime import datetime, timezone

import make_nmea_capture as mk

ROOT = mk.ROOT
DATA = mk.DATA
SET = os.path.join(DATA, "set_t12.json")
SESSION = "T12"
DURATION_S = 240.0
PATHS = ["navigation.position", "navigation.gnss.methodQuality", "navigation.gnss.satellites",
         "navigation.gnss.horizontalDilution", "navigation.courseOverGroundTrue", "navigation.speedOverGround",
         "navigation.headingTrue", "navigation.headingMagnetic", "navigation.magneticVariation",
         "navigation.attitude", "navigation.heave", "navigation.speedThroughWater", "navigation.datetime",
         "environment.depth.belowTransducer"]


class WsClient:
    """Client WebSocket minimal (RFC 6455) : texte seulement, sans extension."""

    def __init__(self, host: str, port: int, path: str):
        self.sock = socket.create_connection((host, port), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        req = ("GET {} HTTP/1.1\r\nHost: {}:{}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Key: {}\r\nSec-WebSocket-Version: 13\r\n\r\n").format(path, host, port, key)
        self.sock.sendall(req.encode())
        head = b""
        while b"\r\n\r\n" not in head:
            c = self.sock.recv(1)
            if not c:
                raise OSError("connexion fermée pendant la poignée de main")
            head += c
        status = head.split(b"\r\n", 1)[0].decode(errors="replace")
        if " 101 " not in status + " ":
            raise OSError("le serveur refuse le WebSocket : " + status)
        self.sock.settimeout(1.0)
        self.buf = b""

    def _read(self, n: int) -> bytes:
        while len(self.buf) < n:
            c = self.sock.recv(65536)
            if not c:
                raise OSError("connexion fermée par le serveur")
            self.buf += c
        b, self.buf = self.buf[:n], self.buf[n:]
        return b

    def send_text(self, text: str):
        data = text.encode()
        mask = os.urandom(4)
        n = len(data)
        head = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n))
        self.sock.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def recv_text(self):
        """Texte reçu, ou None (contrôle) ; socket.timeout si rien."""
        msg = b""
        while True:
            b0, b1 = self._read(2)
            n = b1 & 0x7F
            if n == 126:
                n = struct.unpack(">H", self._read(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self._read(8))[0]
            mask = self._read(4) if b1 & 0x80 else None
            data = self._read(n)
            if mask:
                data = bytes(b ^ mask[i % 4] for i, b in enumerate(data))
            op = b0 & 0x0F
            if op == 8:
                raise OSError("fermeture demandée par le serveur")
            if op == 9:  # ping -> pong
                self.sock.sendall(bytes([0x8A, 0x80 | len(data)]) + b"\0\0\0\0" + data)
                return None
            if op in (0, 1):
                msg += data
                if b0 & 0x80:
                    return msg.decode("utf-8", errors="replace")


def capture(hydrosim: str, server: str, duration: float, set_path: str = SET):
    sys.path.insert(0, hydrosim)
    from hydrosim.engine import Engine  # noqa: E402
    from hydrosim.setfile import load  # noqa: E402

    host, port = server.rsplit(":", 1)
    received = []  # (monotone, texte)
    stop = threading.Event()
    connected = threading.Event()
    errors = []

    def reader():
        ws = None
        deadline = time.monotonic() + 15
        while ws is None:  # serveur pas encore prêt : nouvel essai (au plus 15 s)
            try:
                ws = WsClient(host, int(port), "/signalk/v1/stream?subscribe=none")
            except OSError as e:
                if time.monotonic() > deadline or stop.is_set():
                    errors.append(str(e))
                    connected.set()
                    return
                time.sleep(0.2)
        ws.send_text(json.dumps({"context": "vessels.self", "subscribe": [
            {"path": p, "policy": "instant"} for p in PATHS]}))
        connected.set()
        while not stop.is_set():
            try:
                t = ws.recv_text()
            except socket.timeout:
                continue
            except OSError as e:
                errors.append(str(e))
                return
            if t is not None:
                received.append((time.monotonic(), t))

    th = threading.Thread(target=reader, daemon=True)
    th.start()
    connected.wait(timeout=3)  # vrai serveur : abonné avant le départ de HydroSim

    data = load(set_path)
    rows = []
    lag = []  # monotone − temps simulé de chaque écriture : origine du temps simulé

    def monitor(t, out_id, b):
        lag.append(time.monotonic() - t)
        rows.append((t, out_id, bytes(b)))

    try:
        set_rel = os.path.relpath(set_path, ROOT).replace(os.sep, "/")
    except ValueError:  # autre disque (essai de l'outil)
        set_rel = set_path
    version = mk.spec_version(hydrosim)
    with tempfile.TemporaryDirectory() as tmp:
        start = datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc)
        eng = Engine(data, out_dir=tmp, start_utc=start, monitor=monitor)
        eng.session = SESSION
        print("HydroSim tourne en temps réel ({:.0f} s)…".format(duration), flush=True)
        eng.run(duration_s=duration, fast=False)
        time.sleep(2.0)  # derniers messages du serveur
        truth = mk.reduce_truth(eng.run_dir, set_rel, SESSION, version)
        faults = mk.reduce_faults(eng.run_dir, set_rel, SESSION, version)
    stop.set()
    th.join(timeout=3)
    if not received:
        raise SystemExit("aucun message reçu du serveur Signal K" + (" : " + errors[0] if errors else ""))
    wall0 = min(lag)
    lines = ["# OpenBathy - capture d'un serveur Signal K alimenté par HydroSim (données SIMULÉES), "
             "tools/capture_signalk.py",
             "# set {}, {:.0f} s, session HydroSim {}".format(set_rel, duration, SESSION),
             "# HydroSim {} ; serveur {} (signalk-server) ; lignes sk : heure de réception".format(version, server),
             "# t_sim_s\tsortie\tsomme\tgnss_utc_ns\tphrase"]
    out = []
    for t, out_id, b in rows:
        if out_id == "yd":
            out.append((t, "{:.3f}\t{}\t-\t-\t{}".format(t, out_id, mk.escape(b))))
        else:
            g = mk.gnss_utc_ns(b)
            out.append((t, "{:.3f}\t{}\t{}\t{}\t{}".format(t, out_id, 1 if mk.checksum_ok(b) else 0,
                                                           "-" if g is None else g, mk.escape(b))))
    for mono, text in received:
        t = mono - wall0
        out.append((t, "{:.6f}\tsk\t-\t-\t{}".format(t, mk.escape(text.encode("utf-8")))))
    out.sort(key=lambda x: x[0])
    lines += [x[1] for x in out]
    print("{} écritures de HydroSim, {} messages Signal K reçus{}".format(
        len(rows), len(received), " ; erreur : " + errors[0] if errors else ""))
    return "\n".join(lines) + "\n", truth, faults


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True)
    ap.add_argument("--serveur", default="127.0.0.1:3000")
    ap.add_argument("--duree", type=float, default=DURATION_S)
    ap.add_argument("--set", default=SET, help="autre set (essai de l'outil)")
    ap.add_argument("--out", default=os.path.join(DATA, "hydrosim_signalk_t12.tsv"))
    ap.add_argument("--verite", default=os.path.join(DATA, "hydrosim_verite_t12.tsv"))
    ap.add_argument("--defauts", default=os.path.join(DATA, "hydrosim_defauts_t12.tsv"))
    a = ap.parse_args()
    text, truth, faults = capture(os.path.abspath(a.hydrosim), a.serveur, a.duree, os.path.abspath(a.set))
    for path, t in ((a.out, text), (a.verite, truth), (a.defauts, faults)):
        with open(path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(t)
        print("{} écrit".format(path))
    return 0


if __name__ == "__main__":
    sys.exit(main())
