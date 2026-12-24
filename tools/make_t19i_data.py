#!/usr/bin/env python3
# OpenBathy - outils : journal d'essai des classes de fond (T19i), écrit par HydroSim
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
"""Journal SIMULÉ de l'essai T19i (classes de fond, libs/sonar SeabedClasses), écrit par HydroSim, qui n'est pas modifié
(son set essai_fond_sl.json est lu, copié et réduit en mémoire ; nombre d'échantillons par ping réduit en mémoire).

Fond plat à 12 m ; quatre fonds francs traversés l'un après l'autre par une route droite vers l'est : vase, sable,
gravier, roche, ZONE_M m chacun. Écran Lowrance HDS : sonar latéral 455 kHz (portée 40 m) et sondeur 200 kHz, position
de l'écran dans le journal.

Fichiers (tests/libs/data/sonar/t19i) :
  simule_fonds_t19i.sl2   journal de l'écran
  verite_t19i.tsv         repère local du moteur (latitude, longitude de l'origine, degrés par mètre) et limites des fonds
  set_t19i.json           set exécuté

  make_t19i_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim          écrit les données
  make_t19i_data.py --hydrosim ... --check                              vérifie les données rangées

Lancer avec le Python de HydroSim (son environnement .venv).
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import tempfile
from datetime import datetime, timezone

sys.dont_write_bytecode = True   # rien n'est écrit dans le dossier de HydroSim
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(os.path.dirname(HERE), "tests", "libs", "data", "sonar", "t19i")
CLASSES = ["mud", "sand", "gravel", "rock"]
ZONE_M = 80.0
SPEED_KN = 6.0
SIDE_SAMPLES = 1000    # échantillons par ping du latéral (deux bords)
LOG_NAME = "simule_fonds_t19i.sl2"


def reduced_set(hydrosim: str) -> dict:
    with open(os.path.join(hydrosim, "sets", "essai_fond_sl.json"), encoding="utf-8") as fh:
        d = json.load(fh)
    d["name"] = "Essai T19i"
    d["description"] = ("OpenBathy T19i (classes de fond) : copie réduite du set essai_fond_sl.json de HydroSim, quatre "
                        "fonds francs à 12 m (tools/make_t19i_data.py). Données SIMULÉES.")
    d["catalog"] = "data/marine_equipments.db"
    env = d["environment"]
    env["bathymetry"] = {"type": "analytic", "base_depth_m": 12, "slope_north": 0.0, "slope_east": 0.0}
    env["seabed"] = {"type": "zones", "default_class": "mud", "zones": [
        {"class": c, "polygon_ne": [[-300, i * ZONE_M], [300, i * ZONE_M], [300, (i + 1) * ZONE_M],
                                    [-300, (i + 1) * ZONE_M]]} for i, c in enumerate(CLASSES)]}
    env["tide"] = {"z0_m": 0.0, "constituents": []}
    d["trajectory"].update(line_length_m=4 * ZONE_M, lines=1, line_spacing_m=25.0, speed_kn=SPEED_KN)
    d["outputs"] = [o for o in d["outputs"] if o["id"] == "hds_sl2"]
    d["outputs"][0]["transport"]["path"] = LOG_NAME
    d["devices"] = [x for x in d["devices"] if x["id"] != "dst810"]
    for x in d["devices"]:
        if x["id"] == "hs75":
            x["connections"] = []
        if x["id"] == "hds":
            x["connections"] = [c for c in x["connections"] if c.get("output") == "hds_sl2"]
            x["connections"][0]["channels"] = [
                {"channel": "primary", "frequency_khz": 200, "beam_angle_deg": 20},
                {"channel": "sidescan", "frequency_khz": 455, "range_m": 40}]
    return d


def run_set(hydrosim: str) -> dict:
    sys.path.insert(0, hydrosim)
    from hydrosim.encoders import sonarlogs  # noqa: PLC0415
    from hydrosim.engine import Engine  # noqa: PLC0415
    from hydrosim.setfile import load  # noqa: PLC0415
    sonarlogs.Sl2Log.PACKET = {**sonarlogs.Sl2Log.PACKET, 5: SIDE_SAMPLES}   # ce processus seulement (comme T14d)
    d = reduced_set(hydrosim)
    text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    run_text = json.dumps({**d, "catalog": os.path.join(hydrosim, "data", "marine_equipments.db")}, ensure_ascii=False)
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "set_t19i.json")
        with open(path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(run_text)
        eng = Engine(load(path), out_dir=os.path.join(tmp, "out"),
                     start_utc=datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc))
        eng.run(duration_s=4 * ZONE_M / (SPEED_KN * 1852 / 3600), fast=True)
        with open(os.path.join(eng.run_dir, LOG_NAME), "rb") as fh:
            log = fh.read()
        frame = eng.world.frame
        la, lo = frame.to_geodetic(0, 0)
        la2, lo2 = frame.to_geodetic(100, 100)
    truth = ["# OpenBathy - vérité de l'essai T19i (HydroSim, données SIMULÉES), tools/make_t19i_data.py",
             "# repere\tlat0\tlon0\tdeg_par_m_nord\tdeg_par_m_est",
             "repere\t{:.9f}\t{:.9f}\t{:.12f}\t{:.12f}".format(la, lo, (la2 - la) / 100, (lo2 - lo) / 100),
             "# fond\tclasse\test_debut_m\test_fin_m"]
    truth += ["fond\t{}\t{:.0f}\t{:.0f}".format(c, i * ZONE_M, (i + 1) * ZONE_M) for i, c in enumerate(CLASSES)]
    return {LOG_NAME: log, "verite_t19i.tsv": ("\n".join(truth) + "\n").encode("utf-8"),
            "set_t19i.json": text.encode("utf-8")}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--check", action="store_true", help="vérifie que les données rangées sont reproduites")
    a = ap.parse_args()
    same = True
    os.makedirs(DATA, exist_ok=True)
    for name, data in sorted(run_set(os.path.abspath(a.hydrosim)).items()):
        path = os.path.join(DATA, name)
        if a.check:
            ok = os.path.isfile(path) and open(path, "rb").read() == data
            print(("identique : " if ok else "DIFFÉRENT : ") + name)
            same = same and ok
        else:
            with open(path, "wb") as fh:
                fh.write(data)
            print("{} : {} octets".format(path, len(data)))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
