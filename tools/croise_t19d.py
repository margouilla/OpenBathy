#!/usr/bin/env python3
# OpenBathy - outils : essai croisé de T19d, vrais flux de HydroSim vers HydroBridge (données SIMULÉES)
# Copyright (C) 2026 Marcaurelio Franzetti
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
"""Essai croisé de T19d (A-VALIDER Q60 g) : HydroSim (0.9.17 ou plus, non modifié : son moteur est importé) diffuse en
temps réel, sur le réseau local, les flux du set sets/essai_ping_cibles.json avec les réglages des données de T19d
(tools/make_t19d_data.py : SPEED_KN, OMNI_RATE_HZ, portée et aération du Ping 1D) :
  NMEA 0183 du HS75 en UDP (--nmea, 10115 par défaut : 10110 est souvent pris par OpenCPN),
  Ping 1D en UDP 9090, Omniscan 450 SS en serveur TCP 51200 (HydroBridge s'y connecte),
  sans autre réduction (Omniscan 1 000 points par bord, GGA et HDT à 10 Hz).
Le levé ne démarre qu'une fois HydroBridge connecté au port de l'Omniscan : les trames de démarrage (« HydroSim
SIMULATED DATA », version, type d'appareil) lui parviennent. Heure de départ : maintenant (seconde entière), pour que
l'heure GNSS du levé soit celle du PC.

Le dossier --sortie reçoit le dossier de résultats de HydroSim (vérité truth_*.csv, octets émis ping1d.bin et
omniscan450.bin, set.json, run.json) puis, à la fin, le fichier FIN qui donne ce dossier : `test_open_sonar --croise
<sortie>` l'attend pour juger le direct.

  croise_t19d.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim --sortie <dossier> [--duree 690] [--nmea 10115]

Lancer avec le Python de HydroSim (son environnement .venv), après `test_open_sonar --croise`.
"""

from __future__ import annotations

import argparse
import json
import os
import select
import sys
import tempfile
import time
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_t19d_data as t19d  # noqa: E402

SESSION = "T19D-CROISE"


def network_set(hydrosim: str, nmea_port: int) -> dict:
    with open(os.path.join(hydrosim, "sets", "essai_ping_cibles.json"), encoding="utf-8") as fh:
        d = json.load(fh)
    d["name"] = "Essai T19d reseau"  # ASCII : le nom part dans la phrase $PHBSIM de HydroSim
    d["description"] = (
        "OpenBathy T19d, essai croisé : set essai_ping_cibles.json de HydroSim (HS-1) avec les réglages des données "
        "de T19d ({:.0f} nœuds, Omniscan {:.0f} pings/s, aération du Ping 1D) ; NMEA en UDP {} "
        "(tools/croise_t19d.py). Données SIMULÉES.".format(t19d.SPEED_KN, t19d.OMNI_RATE_HZ, nmea_port))
    d["trajectory"]["speed_kn"] = t19d.SPEED_KN
    for o in d["outputs"]:
        if o["id"] == "nmea0183_udp":
            o["transport"]["port"] = nmea_port
    for dev in d["devices"]:
        if dev["id"] == "ping1d":
            dev.setdefault("faults", {})["aeration"] = dict(t19d.AERATION)
        for c in dev.get("connections", []):
            if dev["id"] == "ping1d":
                c["range_m"] = t19d.PING1D_RANGE_M
            if dev["id"] == "omniscan":
                c["ping_rate_hz"] = t19d.OMNI_RATE_HZ
    return d


def server_socket(engine, output_id: str):
    tr = engine.outputs[output_id].transport
    tr = getattr(tr, "main", tr)  # TeeTransport : envoi réseau + copie dans record_file
    return tr.srv


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--sortie", required=True, help="dossier des résultats (vérité, octets émis, FIN)")
    ap.add_argument("--duree", type=float, default=t19d.WIN_END + 10.0, help="durée du levé (s, temps réel)")
    ap.add_argument("--nmea", type=int, default=10115, help="port UDP du NMEA 0183")
    ap.add_argument("--attente", type=float, default=300.0, help="attente de HydroBridge (s)")
    a = ap.parse_args()
    hydrosim = os.path.abspath(a.hydrosim)
    sys.path.insert(0, hydrosim)
    from hydrosim import __version__ as hs_version  # noqa: PLC0415
    from hydrosim.engine import Engine  # noqa: PLC0415
    from hydrosim.setfile import load  # noqa: PLC0415

    out = os.path.abspath(a.sortie)
    os.makedirs(out, exist_ok=True)
    fin = os.path.join(out, "FIN")
    if os.path.exists(fin):
        os.remove(fin)
    d = network_set(hydrosim, a.nmea)
    with tempfile.TemporaryDirectory() as tmp:
        set_path = os.path.join(tmp, "set_t19d_croise.json")
        with open(set_path, "w", encoding="utf-8", newline="\n") as fh:
            json.dump(d, fh, ensure_ascii=False, indent=2)
        data = load(set_path)
    start = datetime.now(timezone.utc).replace(microsecond=0)
    eng = Engine(data, out_dir=out, start_utc=start)
    eng.session = SESSION
    hardness = t19d.record_hardness()
    srv = server_socket(eng, "omniscan_tcp")
    print("HydroSim {} — SIMULATION : attente de HydroBridge sur TCP 127.0.0.1:51200 (Omniscan 450)…".format(
        hs_version), flush=True)
    r, _, _ = select.select([srv], [], [], a.attente)
    if not r:
        print("HydroBridge ne s'est pas connecté : rien n'est diffusé", flush=True)
        return 1
    # connexion en attente : acceptée à la première écriture (trames de démarrage à t = 0)
    print("HydroBridge connecté ; levé de {:.0f} s en temps réel (NMEA UDP {}, Ping 1D UDP 9090, Omniscan TCP "
          "51200), résultats dans {}".format(a.duree, a.nmea, eng.run_dir), flush=True)
    last = [time.monotonic()]

    def status(e):
        if time.monotonic() - last[0] >= 30.0:
            last[0] = time.monotonic()
            print("  levé en cours…", flush=True)

    eng.run(duration_s=a.duree, fast=False, status_cb=status, status_period_s=1.0)
    with open(os.path.join(eng.run_dir, "truth_depth.csv"), encoding="utf-8", newline="") as fh:
        bottom = t19d.bottom_csv(fh.read(), hardness)
    with open(os.path.join(eng.run_dir, "truth_bottom.csv"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(bottom)
    with open(fin, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(eng.run_dir + "\n")
    print("fin du levé simulé ; vérité dans {}".format(eng.run_dir), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
