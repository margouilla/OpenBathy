#!/usr/bin/env python3
# OpenBathy - outils : lecture croisée d'un journal XTF (SonarLog C++ contre pyxtf)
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
"""Compare, ping par ping, ce que lit OpenBathy d'un vrai journal XTF (« test_sonar_xtf --decrire … --csv ») à ce que
lit pyxtf (licence MIT, installé à part : « pip install pyxtf » ; importé, rien n'en est copié dans le dépôt).

Essai en local de T19g (A-VALIDER Q61 f) ; rien n'est écrit à côté du journal.

Usage : python xtf_check.py --exe <test_sonar_xtf> --xtf <journal.xtf> [--csv <fichier temporaire>]

Contrôlé pour chaque paquet sonar qui porte la paire latérale de la voie 5 (dans l'ordre du fichier) : heure (ms),
position (capteur, sinon navire ; degrés), hauteur au-dessus du fond, portée oblique. Les écarts maximaux sont
affichés ; code de sortie 1 si l'un dépasse les tolérances (1 ms ; 1e-7 degré, soit 1 cm ; 1 mm ; 1 mm).
"""

import argparse
import csv
import math
import os
import subprocess
import sys
import tempfile


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True, help="test_sonar_xtf compilé (build/bin)")
    ap.add_argument("--xtf", required=True, help="journal XTF à contrôler")
    ap.add_argument("--csv", help="fichier CSV intermédiaire (par défaut : dossier temporaire)")
    a = ap.parse_args()
    try:
        import pyxtf  # noqa: E402 (MIT, installé à part)
    except ImportError:
        print("pyxtf absent : pip install pyxtf")
        return 2

    tmp = a.csv or os.path.join(tempfile.mkdtemp(prefix="xtf_check_"), "pings.csv")
    out = subprocess.run([a.exe, "--decrire", a.xtf, "--csv", tmp], capture_output=True, text=True, encoding="utf-8")
    print(out.stdout)
    if out.returncode != 0:
        return 1
    with open(tmp, encoding="utf-8") as f:
        ours = list(csv.DictReader(f, delimiter=";"))

    fh, packets = pyxtf.xtf_read(a.xtf)
    pings = packets.get(pyxtf.XTFHeaderType.sonar, [])
    # voie 5 : paire latérale (type 1 / type 2) de plus basse fréquence, comme SonarLog
    infos = fh.ChanInfo[: fh.NumberOfSonarChannels]
    ports = [i for i, c in enumerate(infos) if c.TypeOfChannel == 1]
    stbds = [i for i, c in enumerate(infos) if c.TypeOfChannel == 2]
    pairs = list(zip(ports, stbds))
    if not pairs:
        print("aucune paire latérale dans l'entête")
        return 1
    best = min(pairs, key=lambda p: (infos[p[0]].Frequency + infos[p[1]].Frequency) / 2 or math.inf)
    ref = []
    for p in pings:
        chans = [c.ChannelNumber for c in p.ping_chan_headers]
        if best[0] not in chans and best[1] not in chans:
            continue
        t = (p.Year, p.Month, p.Day, p.Hour, p.Minute, p.Second, p.HSeconds)
        x, y = p.SensorXcoordinate, p.SensorYcoordinate
        if x == 0 and y == 0:
            x, y = p.ShipXcoordinate, p.ShipYcoordinate
        rng = max(c.SlantRange for c in p.ping_chan_headers if c.ChannelNumber in best)
        ref.append((t, y, x, p.SensorPrimaryAltitude, rng))
    print("pings latéraux : OpenBathy %d, pyxtf %d" % (len(ours), len(ref)))
    if len(ours) != len(ref):
        print("ÉCHEC : nombres de pings différents")
        return 1

    import datetime as dt

    worst = {"heure_ms": 0.0, "position_deg": 0.0, "hauteur_m": 0.0, "portee_m": 0.0}
    for o, (t, lat, lon, alt, rng) in zip(ours, ref):
        utc = dt.datetime(t[0], t[1], t[2], t[3], t[4], t[5], t[6] * 10000, tzinfo=dt.timezone.utc)
        us = int(round(utc.timestamp() * 1e6))
        worst["heure_ms"] = max(worst["heure_ms"], abs(int(o["utc_us"]) - us) / 1000)
        if o["lat"] != "nan" and fh.NavUnits == 3:
            worst["position_deg"] = max(worst["position_deg"], abs(float(o["lat"]) - lat), abs(float(o["lon"]) - lon))
        if alt > 0 and o["hauteur_m"] != "nan":
            worst["hauteur_m"] = max(worst["hauteur_m"], abs(float(o["hauteur_m"]) - alt))
        worst["portee_m"] = max(worst["portee_m"], abs(float(o["portee_m"]) - rng))
    print("écarts maximaux : " + ", ".join("%s %.6g" % kv for kv in worst.items()))
    tol = {"heure_ms": 1.0, "position_deg": 1e-7, "hauteur_m": 1e-3, "portee_m": 1e-3}
    bad = [k for k in tol if worst[k] > tol[k]]
    if bad:
        print("ÉCHEC : " + ", ".join(bad))
        return 1
    print("OpenBathy = pyxtf : OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
