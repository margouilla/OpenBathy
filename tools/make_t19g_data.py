#!/usr/bin/env python3
# OpenBathy - outils : journaux d'essai XTF et EdgeTech JSF (T19g), écrits par HydroSim (HS-2)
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
"""Journaux SIMULÉS XTF et EdgeTech JSF de l'essai T19g, écrits par HydroSim (0.9.6 ou plus : écrivains HS-2,
hydrosim/encoders/sidescanlogs.py), qui n'est pas modifié (son set est lu, copié et réduit en mémoire).

Set aux cibles réduit de T14d (tools/make_t14d_data.py : même dorsale NMEA 2000, HS75, trajectoire, cibles, graine,
table PACKET du .sl2 changée en mémoire comme T14d), auquel s'ajoutent un journal XTF et un journal JSF qui
recopient, ping pour ping et octet pour octet, l'imagerie latérale du .sl2 de l'écran HDS (HydroSim : journaux
« suiveurs », sans tirage aléatoire de plus). L'exécution est donc celle de T14d : le .sl2 est vérifié identique
octet pour octet à simule_hds_t14d.sl2, la vérité de navigation identique ligne pour ligne à hydrosim_nav_t14d.tsv,
les échos des cibles identiques à hydrosim_lateral_t14d.tsv. XTF et JSF de LOG_START à LOG_END s (roche_B à tribord
vers l'est puis vers l'ouest, bloc_C et épave_A à bâbord) ; la capture hydrosim_n2k_t14d.tsv sert telle quelle.

Fichiers (tests/hydrobridge/data) :
  simule_hds_t19g_xtf_SIMULATED.xtf   XTF (deux voies, bâbord et tribord, échantillons sur 2 octets)
  simule_hds_t19g_jsf_SIMULATED.jsf   JSF (messages 80, sous-système 20, voies 0 et 1)
  hydrosim_journaux_t19g.tsv      « # premier_ping » de chaque journal (heure vraie du premier ping écrit) et
                                  échos des cibles (truth_sidescan.csv du .sl2, sortie hds_sl2) de la fenêtre
  set_t19g.json                   copie réduite du set
HydroSim exige « SIMULATED » dans le nom des journaux XTF et JSF ; « simule_ » est le préfixe du dépôt.

  make_t19g_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim          écrit les données
  make_t19g_data.py --hydrosim ... --check                              vérifie les données rangées

Lancer avec le Python de HydroSim (son environnement .venv).
"""

from __future__ import annotations

import argparse
import csv
import io
import json
import os
import sys
import tempfile
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DATA_HB = os.path.join(ROOT, "tests", "hydrobridge", "data")
SESSION = "T14D"      # même session que T14d : même vérité
LOG_START = 85.0
LOG_END = 235.0
XTF_NAME = "hds_t19g_xtf_SIMULATED.xtf"
JSF_NAME = "hds_t19g_jsf_SIMULATED.jsf"


def reduced_set(hydrosim: str) -> dict:
    sys.path.insert(0, HERE)
    import make_t14d_data as t14d  # noqa: PLC0415
    d = t14d.reduced_set(hydrosim)
    d["name"] = "Essai T19g"
    d["description"] = (
        "OpenBathy T19g (journaux XTF et EdgeTech JSF) : copie réduite du set essai_cibles_sl.json de HydroSim, "
        "comme T14d (tools/make_t14d_data.py), le .sl2 de l'écran HDS (voie latérale, {} échantillons) recopié ping "
        "pour ping dans un XTF et un JSF de {:.0f} à {:.0f} s (écrivains HS-2 de HydroSim 0.9.6, "
        "tools/make_t19g_data.py). Données SIMULÉES.".format(t14d.SAMPLES, LOG_START, LOG_END))
    d["outputs"] += [
        {"id": "hds_xtf", "format": "xtf", "name": "Latéral HDS en XTF (SIMULÉ)",
         "transport": {"type": "file", "path": XTF_NAME}},
        {"id": "hds_jsf", "format": "jsf", "name": "Latéral HDS en JSF EdgeTech (SIMULÉ)",
         "transport": {"type": "file", "path": JSF_NAME}},
    ]
    for dev in d["devices"]:
        if dev["id"] == "hds":
            dev["connections"] += [
                {"protocol": "file_recording", "output": "hds_xtf", "source_output": "hds_sl2"},
                {"protocol": "file_recording", "output": "hds_jsf", "source_output": "hds_sl2"},
            ]
    for out in ("hds_xtf", "hds_jsf"):
        d["fault_schedule"] += [
            {"kind": "output_off", "output": out, "t": 0.0, "duration_s": LOG_START},
            {"kind": "output_off", "output": out, "t": LOG_END, "duration_s": t14d.DURATION},
        ]
    return d


def body(text: str) -> list:
    return [ln for ln in text.splitlines() if not ln.startswith("#")]


def run_set(hydrosim: str) -> dict:
    sys.path.insert(0, HERE)
    sys.path.insert(0, hydrosim)
    import make_nmea_capture as mnc  # noqa: PLC0415
    import make_t14d_data as t14d  # noqa: PLC0415
    from hydrosim.encoders import sonarlogs  # noqa: PLC0415
    from hydrosim.engine import Engine  # noqa: PLC0415
    from hydrosim.setfile import load  # noqa: PLC0415
    sonarlogs.Sl2Log.PACKET = {**sonarlogs.Sl2Log.PACKET, 5: t14d.SAMPLES}   # ce processus seulement (comme T14d)
    d = reduced_set(hydrosim)
    set_text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    files = {}
    with tempfile.TemporaryDirectory() as tmp:
        set_path = os.path.join(tmp, "set_t19g.json")
        with open(set_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(set_text)
        data = load(set_path)
        start = datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc)
        eng = Engine(data, out_dir=os.path.join(tmp, "out"), start_utc=start)
        eng.session = SESSION
        # heure vraie du premier ping écrit par chaque journal suiveur (relevée autour de son écriture)
        first = {}
        for rec in eng.recorders:
            for fol in rec.followers:
                def wrap(*a, _f=fol, _w=fol.write):
                    before = _f.pings
                    _w(*a)
                    name = os.path.basename(_f.transport.path)
                    if _f.pings > before and name not in first:
                        first[name] = a[2] - eng.world.unix(0.0)
                fol.write = wrap
        eng.run(duration_s=t14d.DURATION, fast=True)
        run = eng.run_dir
        nav = mnc.reduce_nav(run, "tests/hydrobridge/data/set_t19g.json", SESSION, mnc.spec_version(hydrosim), {})
        with open(os.path.join(run, "truth_sidescan.csv"), encoding="utf-8", newline="") as fh:
            rows = list(csv.reader(io.StringIO(fh.read())))
        sl2 = open(os.path.join(run, t14d.LOG_NAME), "rb").read()
        for name in (XTF_NAME, JSF_NAME):
            files["simule_" + name] = open(os.path.join(run, name), "rb").read()
    # même exécution que T14d : journal .sl2, navigation et échos des cibles identiques
    if sl2 != open(os.path.join(DATA_HB, "simule_" + t14d.LOG_NAME), "rb").read():
        raise SystemExit(".sl2 différent de simule_hds_t14d.sl2 : ce n'est plus l'exécution de T14d")
    mine = [ln for ln in body(nav) if float(ln.split("\t", 1)[0]) >= t14d.NMEA_START - 1.0]
    if mine != body(open(os.path.join(DATA_HB, "hydrosim_nav_t14d.tsv"), encoding="utf-8").read()):
        raise SystemExit("vérité de navigation différente de celle de T14d : capture hydrosim_n2k_t14d.tsv inutilisable")
    echoes = [r for r in rows[1:] if dict(zip(rows[0], r)).get("output") == "hds_sl2"]
    lateral = body(open(os.path.join(DATA_HB, "hydrosim_lateral_t14d.tsv"), encoding="utf-8").read())
    if ["\t".join(r) for r in echoes] != lateral:
        raise SystemExit("échos des cibles différents de hydrosim_lateral_t14d.tsv")
    if set(first) != {XTF_NAME, JSF_NAME}:
        raise SystemExit("HydroSim n'a pas écrit les journaux XTF et JSF (0.9.6 ou plus nécessaire)")
    t_sim = rows[0].index("t_sim")
    out = ["# OpenBathy - journaux XTF et JSF de T19g et échos des cibles (truth_sidescan.csv, sortie hds_sl2, de "
           "{:.0f} à {:.0f} s) de HydroSim (données SIMULÉES), tools/make_t19g_data.py, set set_t19g.json".format(
               LOG_START, LOG_END)]
    for name in (XTF_NAME, JSF_NAME):
        out.append("# premier_ping\t{}\t{:.6f}".format(name, first[name]))
    out.append("# " + "\t".join(rows[0]))
    out += ["\t".join(r) for r in echoes if LOG_START <= float(r[t_sim]) < LOG_END]
    files["hydrosim_journaux_t19g.tsv"] = ("\n".join(out) + "\n").encode("utf-8")
    files["set_t19g.json"] = set_text.encode("utf-8")
    return files


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--check", action="store_true", help="vérifie que les données rangées sont reproduites")
    a = ap.parse_args()
    files = run_set(os.path.abspath(a.hydrosim))
    same = True
    for name, data in sorted(files.items()):
        path = os.path.join(DATA_HB, name)
        if a.check:
            try:
                with open(path, "rb") as fh:
                    ok = fh.read() == data
            except OSError:
                ok = False
            print(("identique : " if ok else "DIFFÉRENT : ") + name)
            same = same and ok
        else:
            with open(path, "wb") as fh:
                fh.write(data)
            print("{} : {} octets".format(path, len(data)))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
