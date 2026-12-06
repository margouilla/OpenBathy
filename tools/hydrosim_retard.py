#!/usr/bin/env python3
# OpenBathy - outils : retard des écritures de HydroSim sur le temps simulé (origine des arrêts de l'essai T12)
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
"""Fait tourner HydroSim seul, en temps réel, sur tests/hydrobridge/data/set_t12.json (sans serveur Signal K : les
datagrammes UDP partent vers des ports où rien n'écoute) et mesure, pour chaque écriture, le retard de l'heure réelle
(horloge monotone) sur le temps simulé. L'essai T12 a mesuré des arrêts de 0,3 à 0,65 s toutes les 60 s entre
l'écriture de HydroSim et la réception du serveur ; la capture date les écritures au temps simulé et ne peut pas
dire d'où vient le retard. Ici : si HydroSim ne prend pas de retard, les arrêts viennent du serveur.
HydroSim n'est pas modifié (moteur appelé avec sa fonction `monitor`). Données SIMULÉES.

  hydrosim_retard.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim [--duree 240]

Lancer avec le Python de HydroSim (son environnement .venv).
"""
from __future__ import annotations

import argparse
import os
import sys
import tempfile
import time
from datetime import datetime, timezone

import make_nmea_capture as mk

SEUIL_S = 0.1  # retard compté comme un arrêt (celui de t12_expected.stalls)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--hydrosim", required=True)
    ap.add_argument("--duree", type=float, default=240.0)
    a = ap.parse_args()
    sys.path.insert(0, a.hydrosim)
    from hydrosim.engine import Engine  # noqa: E402
    from hydrosim.setfile import load  # noqa: E402

    rows = []

    def monitor(t, _out_id, _b):
        rows.append((time.monotonic(), t))

    data = load(os.path.join(mk.DATA, "set_t12.json"))
    with tempfile.TemporaryDirectory() as tmp:
        eng = Engine(data, out_dir=tmp, start_utc=datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc),
                     monitor=monitor)
        eng.session = "T12"
        print("HydroSim tourne en temps réel ({:.0f} s)…".format(a.duree), flush=True)
        eng.run(duration_s=a.duree, fast=False)
    if not rows:
        print("aucune écriture")
        return 1
    base = min(m - t for m, t in rows)
    lags = [(t, m - t - base) for m, t in rows]
    srt = sorted(x for _, x in lags)
    print("écritures : {} sur {:.0f} s".format(len(lags), a.duree))
    print("retard médian {:.1f} ms, p99 {:.1f} ms, max {:.1f} ms".format(
        srt[len(srt) // 2] * 1e3, srt[int(len(srt) * 0.99)] * 1e3, srt[-1] * 1e3))
    per = []
    for t, x in lags:
        if x <= SEUIL_S:
            continue
        if per and t - per[-1][1] <= 0.5:
            per[-1] = (per[-1][0], t, max(per[-1][2], x))
        else:
            per.append((t, t, x))
    print("périodes de retard > {} s : {}".format(
        SEUIL_S, ", ".join("{:.2f}–{:.2f} s (max {:.2f} s)".format(*p) for p in per) or "aucune"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
