#!/usr/bin/env python3
# OpenBathy - outils : données d'essai de la mosaïque de sonar latéral (T14d), à partir du set aux cibles de HydroSim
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
"""Données SIMULÉES de l'essai T14d (mosaïque de sonar latéral avec la navigation de HydroBridge), fabriquées en
faisant tourner HydroSim (0.9.3 ou plus) sur une copie réduite de son set `sets/essai_cibles_sl.json`. HydroSim
n'est pas modifié : son set est lu, copié et réduit en mémoire, puis la copie est rangée (`set_t14d.json`) et
lancée par tools/make_nmea_capture.py.

Réduction (une exécution donne journal, dorsale NMEA 2000 et vérité ; petite) :
  - nom ASCII (un nom accentué arrête HydroSim au premier envoi) ;
  - sorties : passerelle YD RAW de la dorsale NMEA 2000 (HydroBridge la lit, essai T14c) et journal `.sl2` du HDS ;
    ni la sortie NMEA 0183 (seul le DST810 y émet), ni la passerelle Actisense, ni le `.sl3` ;
  - DST810 retiré (l'écran n'envoie pas sa profondeur : recalage par la route) ;
  - HS75 : cap 127250, assiette 127257, position rapide 129025 à 5 Hz, route et vitesse 129026 à 2 Hz, position
    GNSS 129029 à 1 Hz (heure GNSS) ;
  - HDS : voie latérale seule, `SAMPLES` échantillons (deux bords) ; HydroSim écrit toujours 2800 échantillons de
    latéral dans le profil HDS : la table `Sl2Log.PACKET` est changée en mémoire, dans ce processus seulement ;
  - durée utile : journal de `LOG_START` à `LOG_END` s, dorsale de `NMEA_START` à la fin (défauts `output_off`
    de la copie) : roche_B vue vers l'est (98 s) puis vers l'ouest (168 s), bloc_C vers l'ouest (201 s) puis vers
    l'est (336 s), épave_A vers l'ouest à bâbord (224 s), survolée (308 s), vers l'ouest à tribord (494 s).

  make_t14d_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim          écrit les données
  make_t14d_data.py --hydrosim ... --check                              vérifie les données rangées

Fichiers (tests/hydrobridge/data) :
  set_t14d.json            copie réduite du set (hors table PACKET, changée en mémoire)
  hydrosim_n2k_t14d.tsv    capture de la dorsale (format de make_nmea_capture.py)
  hydrosim_nav_t14d.tsv    vérité de navigation réduite (`# premier_ping` : heure vraie du premier ping)
  hydrosim_cibles_t14d.tsv truth_targets.csv (colonnes telles quelles, séparées par des tabulations)
  hydrosim_lateral_t14d.tsv truth_sidescan.csv du journal .sl2 (colonnes telles quelles)
  simule_hds_t14d.sl2      journal de l'écran (voie latérale)

Lancer avec le Python de HydroSim (son environnement .venv).
"""

from __future__ import annotations

import argparse
import copy
import csv
import io
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DATA = os.path.join(ROOT, "tests", "hydrobridge", "data")
SESSION = "T14D"
SAMPLES = 400
NMEA_START = 80.0
LOG_START = 85.0
LOG_END = 510.0
DURATION = 515.0
LOG_NAME = "hds_t14d.sl2"


def reduced_set(hydrosim: str) -> dict:
    with open(os.path.join(hydrosim, "sets", "essai_cibles_sl.json"), encoding="utf-8") as fh:
        d = copy.deepcopy(json.load(fh))
    d["name"] = "Essai T14d"
    d["description"] = (
        "OpenBathy T14d (mosaïque de sonar latéral avec la navigation de HydroBridge) : copie réduite du set "
        "essai_cibles_sl.json de HydroSim 0.9.3 (tools/make_t14d_data.py) ; dorsale NMEA 2000 lue en YD RAW (HS75 "
        "seul) ; journal .sl2 du HDS PRO réduit à la voie latérale ({} échantillons, table PACKET changée en mémoire "
        "par l'outil), de {:.0f} à {:.0f} s. Données SIMULÉES.".format(SAMPLES, LOG_START, LOG_END))
    d["outputs"] = [o for o in d["outputs"] if o["id"] in ("ydwg_udp", "hds_sl2")]
    for o in d["outputs"]:
        if o["id"] == "hds_sl2":
            o["transport"]["path"] = LOG_NAME
    d["devices"] = [x for x in d["devices"] if x["id"] != "dst810"]
    for dev in d["devices"]:
        if dev["id"] == "hs75":
            dev["connections"][0]["messages"] = [{"code": c, "rate_hz": r} for c, r in (
                ("127250", 5.0), ("127257", 5.0), ("129025", 5.0), ("129026", 2.0), ("129029", 1.0))]
        if dev["id"] == "hds":
            dev["connections"] = [c for c in dev["connections"] if c.get("output") == "hds_sl2"]
            c = dev["connections"][0]
            c["channels"] = [ch for ch in c["channels"] if ch["channel"] == "sidescan"]
            c["channels"][0]["samples"] = SAMPLES
    d["fault_schedule"] = [
        {"kind": "output_off", "output": "ydwg_udp", "t": 0.0, "duration_s": NMEA_START},
        {"kind": "output_off", "output": "hds_sl2", "t": 0.0, "duration_s": LOG_START},
        {"kind": "output_off", "output": "hds_sl2", "t": LOG_END, "duration_s": DURATION},
    ]
    return d


def tsv(text: str, title: str, keep=None) -> str:
    rows = list(csv.reader(io.StringIO(text)))
    out = ["# OpenBathy - {} de HydroSim (données SIMULÉES), tools/make_t14d_data.py, set set_t14d.json".format(title),
           "# " + "\t".join(rows[0])]
    for r in rows[1:]:
        if keep is None or keep(dict(zip(rows[0], r))):
            out.append("\t".join(r))
    return "\n".join(out) + "\n"


def build(hydrosim: str):
    sys.path.insert(0, HERE)
    sys.path.insert(0, hydrosim)
    import make_nmea_capture as mnc  # noqa: E402
    from hydrosim.encoders import sonarlogs  # noqa: E402
    sonarlogs.Sl2Log.PACKET = {**sonarlogs.Sl2Log.PACKET, 5: SAMPLES}  # ce processus seulement
    d = reduced_set(hydrosim)
    set_text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    set_path = os.path.join(DATA, "set_t14d.json")
    tmp = set_path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(set_text)
    try:
        capture, _ = mnc.capture(hydrosim, tmp, SESSION, DURATION)
    finally:
        os.remove(tmp)
    capture = capture.replace("set_t14d.json.tmp", "set_t14d.json")
    nav = mnc.LAST_NAV[0].replace("set_t14d.json.tmp", "set_t14d.json")
    # capture : passerelle YD RAW seulement (le moniteur de HydroSim signale aussi les pings du journal) ;
    # vérité de navigation : à partir d'une seconde avant la dorsale
    capture = "".join(ln for ln in capture.splitlines(True)
                      if ln.startswith("#") or ln.split("	", 2)[1] == "ydwg_udp")
    nav = "".join(ln for ln in nav.splitlines(True)
                  if ln.startswith("#") or float(ln.split("	", 1)[0]) >= NMEA_START - 1.0)
    targets = mnc.LAST_TARGETS
    if "truth_targets.csv" not in targets or LOG_NAME not in mnc.LAST_LOGS:
        raise SystemExit("HydroSim sans cibles ou sans journal : version 0.9.3 ou plus nécessaire")
    files = {
        "set_t14d.json": set_text.encode("utf-8"),
        "hydrosim_n2k_t14d.tsv": capture.encode("utf-8"),
        "hydrosim_nav_t14d.tsv": nav.encode("utf-8"),
        "hydrosim_cibles_t14d.tsv": tsv(targets["truth_targets.csv"], "cibles (truth_targets.csv)").encode("utf-8"),
        "hydrosim_lateral_t14d.tsv": tsv(targets["truth_sidescan.csv"], "échos des cibles (truth_sidescan.csv)",
                                         lambda r: r.get("output") == "hds_sl2").encode("utf-8"),
        "simule_" + LOG_NAME: mnc.LAST_LOGS[LOG_NAME],
    }
    return files


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--check", action="store_true", help="vérifie que les données rangées sont reproduites")
    a = ap.parse_args()
    files = build(os.path.abspath(a.hydrosim))
    same = True
    for name, data in files.items():
        path = os.path.join(DATA, name)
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
