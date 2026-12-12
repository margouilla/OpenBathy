#!/usr/bin/env python3
# OpenBathy - outils : journal latéral d'essai des contacts (T19e), écrit par HydroSim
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
"""Journal latéral SIMULÉ de T19e (contacts repérés dans l'échogramme ou sur la mosaïque), écrit par HydroSim (0.9.5
ou plus), qui n'est pas modifié : même set réduit que T14d (tools/make_t14d_data.py, sets/essai_cibles_sl.json :
fond, cibles, trajectoire, graine ; HDS PRO réduit à la voie latérale de SAMPLES échantillons, table PACKET changée
en mémoire dans ce processus seulement), sans la dorsale NMEA 2000, journal .sl2 de LOG_START à LOG_END s : roche_B
vue à tribord vers l'ouest (≈ 168 s), bloc_C à bâbord (≈ 201 s), épave_A à bâbord (≈ 224 s), chacune avec son ombre.

Écrit dans tests/libs/data/sonar/t19e (données SIMULÉES) :
  simule_hds_t19e.sl2          journal de l'écran (voie latérale, positions et cap de l'écran)
  truth_targets_t19e.csv       truth_targets.csv de HydroSim (position, dimensions, cap, fond et sommet de chaque cible)
  truth_sidescan_t19e.csv      truth_sidescan.csv du journal, réduit à la fenêtre (cible vue, bord, portées, ombre)
  journal_t19e.tsv             heure simulée vraie du premier ping du journal (« premier_ping »)
  set_t19e.json                copie réduite du set (hors table PACKET, changée en mémoire)
  LISEZMOI.md                  version de HydroSim, fenêtre, empreintes SHA-256

  make_t19e_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim          écrit les données
  make_t19e_data.py --hydrosim ... --check                              refait les données et les compare

Lancer avec le Python de HydroSim (son environnement .venv).
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
import os
import sys
import tempfile
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DATA = os.path.join(ROOT, "tests", "libs", "data", "sonar", "t19e")
SESSION = "T19E"
LOG_START = 160.0
LOG_END = 235.0
DURATION = LOG_END + 1.0
LOG_NAME = "hds_t19e.sl2"


def reduced_set(hydrosim: str) -> dict:
    sys.path.insert(0, HERE)
    import make_t14d_data as t14d  # noqa: PLC0415
    d = t14d.reduced_set(hydrosim)
    d["name"] = "Essai T19e"
    d["description"] = (
        "OpenBathy T19e (contacts) : copie réduite du set essai_cibles_sl.json de HydroSim, comme T14d "
        "(tools/make_t14d_data.py) sans la dorsale NMEA 2000 ; journal .sl2 du HDS PRO réduit à la voie latérale ({} "
        "échantillons, table PACKET changée en mémoire par l'outil), de {:.0f} à {:.0f} s (tools/make_t19e_data.py). "
        "Données SIMULÉES.".format(t14d.SAMPLES, LOG_START, LOG_END))
    d["outputs"] = [o for o in d["outputs"] if o["id"] == "hds_sl2"]
    d["outputs"][0]["transport"]["path"] = LOG_NAME
    d["fault_schedule"] = [
        {"kind": "output_off", "output": "hds_sl2", "t": 0.0, "duration_s": LOG_START},
        {"kind": "output_off", "output": "hds_sl2", "t": LOG_END, "duration_s": DURATION},
    ]
    for dev in d["devices"]:
        dev["connections"] = [c for c in dev.get("connections", []) if c.get("output") == "hds_sl2"]
    d["devices"] = [x for x in d["devices"] if x["connections"] or x["id"] == "hs75"]
    return d


def csv_window(text: str, keep) -> bytes:
    rows = list(csv.reader(io.StringIO(text)))
    out = io.StringIO()
    w = csv.writer(out, lineterminator="\n")
    w.writerow(rows[0])
    for r in rows[1:]:
        if keep(dict(zip(rows[0], r))):
            w.writerow(r)
    return out.getvalue().encode("utf-8")


def run_set(hydrosim: str) -> dict:
    sys.path.insert(0, HERE)
    sys.path.insert(0, hydrosim)
    import make_t14d_data as t14d  # noqa: PLC0415
    from hydrosim import __version__ as hs_version  # noqa: PLC0415
    from hydrosim.encoders import sonarlogs  # noqa: PLC0415
    from hydrosim.engine import Engine  # noqa: PLC0415
    from hydrosim.setfile import load  # noqa: PLC0415
    sonarlogs.Sl2Log.PACKET = {**sonarlogs.Sl2Log.PACKET, 5: t14d.SAMPLES}  # ce processus seulement
    d = reduced_set(hydrosim)
    set_text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    files = {}
    with tempfile.TemporaryDirectory() as tmp:
        set_path = os.path.join(tmp, "set_t19e.json")
        with open(set_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(set_text)
        data = load(set_path)
        start = datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc)
        eng = Engine(data, out_dir=os.path.join(tmp, "out"), start_utc=start)
        eng.session = SESSION
        eng.run(duration_s=DURATION, fast=True)
        run = eng.run_dir
        first = None
        for rec in eng.recorders:
            if rec.t0_unix is not None and os.path.basename(rec.transport.path) == LOG_NAME:
                first = rec.t0_unix - eng.world.unix(0.0)
        if first is None:
            raise SystemExit("journal non écrit")
        with open(os.path.join(run, LOG_NAME), "rb") as fh:
            files["simule_" + LOG_NAME] = fh.read()
        with open(os.path.join(run, "truth_targets.csv"), encoding="utf-8", newline="") as fh:
            files["truth_targets_t19e.csv"] = csv_window(fh.read(), lambda r: True)
        with open(os.path.join(run, "truth_sidescan.csv"), encoding="utf-8", newline="") as fh:
            files["truth_sidescan_t19e.csv"] = csv_window(
                fh.read(), lambda r: r["output"] == "hds_sl2" and LOG_START <= float(r["t_sim"]) <= LOG_END)
    files["journal_t19e.tsv"] = (
        "# OpenBathy - heure simulée vraie (s) du premier ping du journal (données SIMULÉES), tools/make_t19e_data.py\n"
        "premier_ping\tsimule_{}\t{:.6f}\n".format(LOG_NAME, first)).encode("utf-8")
    files["set_t19e.json"] = set_text.encode("utf-8")
    files["LISEZMOI.md"] = readme(files, hs_version, t14d.SAMPLES)
    return files


def readme(files: dict, version: str, samples: int) -> bytes:
    lines = [
        "# Données d'essai de T19e (contacts) — SIMULATION",
        "",
        "Données **SIMULÉES** par HydroSim {} (non modifié), refaites octet pour octet par".format(version),
        "`tools/make_t19e_data.py` (détail dans l'outil). Aucune donnée réelle.",
        "",
        "- Set : copie réduite de `sets/essai_cibles_sl.json` comme T14d (`set_t19e.json`), session HydroSim "
        "`{}`.".format(SESSION),
        "- Journal `.sl2` du HDS PRO, voie latérale seule ({} échantillons, portée 40 m), de {:.0f} à {:.0f} s du "
        "levé (0 s = 2026-11-26 10:00:00 UTC) ; heure vraie du premier ping : `journal_t19e.tsv`.".format(
            samples, LOG_START, LOG_END),
        "- Cibles vues avec leur ombre : roche_B (tribord), bloc_C (bâbord), épave_A (bâbord) — "
        "`truth_sidescan_t19e.csv` ; position, dimensions, cap et sommet : `truth_targets_t19e.csv`.",
        "- Essai de contrôle sans HydroSim : `sonar_data_t19e` (`tests/libs/test_sonar_data.cpp`).",
        "",
        "Refaire (PowerShell, avec HydroSim) :",
        "",
        "```powershell",
        "D:\\Bathymetry\\Projets\\HydroSim\\.venv\\Scripts\\python.exe -I -B tools\\make_t19e_data.py "
        "--hydrosim D:\\Bathymetry\\Projets\\HydroSim",
        "```",
        "",
        "| Fichier | Octets | SHA-256 |",
        "|---|---|---|",
    ]
    for name in sorted(files):
        lines.append("| `{}` | {} | `{}` |".format(name, len(files[name]), hashlib.sha256(files[name]).hexdigest()))
    return ("\n".join(lines) + "\n").encode("utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--check", action="store_true", help="vérifie que les données rangées sont reproduites")
    a = ap.parse_args()
    files = run_set(os.path.abspath(a.hydrosim))
    same = True
    total = 0
    for name, data in sorted(files.items()):
        path = os.path.join(DATA, name)
        total += len(data)
        if a.check:
            try:
                with open(path, "rb") as fh:
                    ok = fh.read() == data
            except OSError:
                ok = False
            print(("identique : " if ok else "DIFFÉRENT : ") + name)
            same = same and ok
        else:
            os.makedirs(DATA, exist_ok=True)
            with open(path, "wb") as fh:
                fh.write(data)
            print("{} : {} octets".format(path, len(data)))
    print("total : {} octets".format(total))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
