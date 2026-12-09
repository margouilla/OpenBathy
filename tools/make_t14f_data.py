#!/usr/bin/env python3
# OpenBathy - outils : données d'essai des attributs de fond (T14f), à partir du set de nature du fond de HydroSim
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
"""Données SIMULÉES de l'essai T14f (sondes d'un journal d'écran avec les attributs de fond bi, e1, e2), fabriquées
en faisant tourner HydroSim (0.9.4 ou plus) sur une copie réduite de son set `sets/essai_fond_sl.json`. HydroSim
n'est pas modifié : son set est lu, copié et réduit en mémoire, puis la copie est rangée (`set_t14f.json`) et
lancée par tools/make_nmea_capture.py.

Réduction (une exécution donne journal, dorsale NMEA 2000 et vérité ; petite) :
  - nom ASCII ;
  - sorties : passerelle YD RAW de la dorsale NMEA 2000 et journal `.sl2` du HDS (le `.sl3` porte les mêmes
    échantillons ; sa lecture est essayée par libs/sonar) ;
  - DST810 retiré ; le HDS envoie sa profondeur sur la dorsale (128267, adresse 2) : recalage par la profondeur,
    bras de levier et immersion du transducteur pris au registre (sondeur n2k/2) ;
  - HS75 : cap 127250, assiette 127257, pilonnement 127252, position rapide 129025 à 5 Hz, route et vitesse 129026
    à 2 Hz, position GNSS 129029 à 1 Hz (heure GNSS) ;
  - HDS : voies primaire (`PRIMARY` échantillons) et DownScan (`DOWNSCAN`) ; HydroSim écrit toujours 3072 et 1400
    échantillons dans le profil HDS : la table `Sl2Log.PACKET` est changée en mémoire, dans ce processus seulement ;
  - vérité de la nature du fond (truth_seabed.csv) réduite au `.sl2` et aux colonnes utiles.

  make_t14f_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim          écrit les données
  make_t14f_data.py --hydrosim ... --check                              vérifie les données rangées

Fichiers (tests/hydrobridge/data) :
  set_t14f.json            copie réduite du set (hors table PACKET, changée en mémoire)
  hydrosim_n2k_t14f.tsv    capture de la dorsale (format de make_nmea_capture.py)
  hydrosim_fond_t14f.tsv   truth_seabed.csv du journal .sl2, colonnes SEABED_COLUMNS
  simule_hds_t14f.sl2      journal de l'écran (voies primaire et DownScan)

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
SESSION = "T14F"
PRIMARY = 1024
DOWNSCAN = 512
DURATION = 205.0
LOG_NAME = "hds_t14f.sl2"
SEABED_COLUMNS = ("t_us", "ping", "channel_id", "frequency_khz", "footprint_lat", "footprint_lon", "bottom_range_m",
                  "seabed_below_surface_m", "depth_written_m", "model_class", "hardness", "echo2_in_range")


def reduced_set(hydrosim: str) -> dict:
    with open(os.path.join(hydrosim, "sets", "essai_fond_sl.json"), encoding="utf-8") as fh:
        d = copy.deepcopy(json.load(fh))
    d["name"] = "Essai T14f"
    d["description"] = (
        "OpenBathy T14f (sondes d'un journal d'écran avec les attributs de fond) : copie réduite du set "
        "essai_fond_sl.json de HydroSim 0.9.4 (tools/make_t14f_data.py) ; dorsale NMEA 2000 lue en YD RAW (HS75, "
        "profondeur du HDS) ; journal .sl2 du HDS PRO réduit aux voies primaire ({} échantillons) et DownScan ({}), "
        "table PACKET changée en mémoire par l'outil. Données SIMULÉES.".format(PRIMARY, DOWNSCAN))
    d["outputs"] = [o for o in d["outputs"] if o["id"] in ("ydwg_udp", "hds_sl2")]
    for o in d["outputs"]:
        if o["id"] == "hds_sl2":
            o["transport"]["path"] = LOG_NAME
    d["devices"] = [x for x in d["devices"] if x["id"] != "dst810"]
    for dev in d["devices"]:
        if dev["id"] == "hs75":
            dev["connections"][0]["messages"] = [{"code": c, "rate_hz": r} for c, r in (
                ("127250", 5.0), ("127257", 5.0), ("127252", 5.0), ("129025", 5.0), ("129026", 2.0),
                ("129029", 1.0))]
        if dev["id"] == "hds":
            conns = []
            for c in dev["connections"]:
                if c.get("output") == "hds_sl2":
                    c["channels"] = [ch for ch in c["channels"] if ch["channel"] in ("primary", "downscan")]
                    conns.append(c)
                elif c.get("protocol") == "nmea2000":
                    c.pop("enabled", None)
                    c["instance"] = 0
                    c["lag_s"] = 0.05
                    c["messages"] = [{"code": "128267", "rate_hz": 5.0}]
                    conns.append(c)
            dev["connections"] = conns
    return d


def seabed_tsv(text: str) -> str:
    rd = csv.DictReader(io.StringIO(text))
    out = ["# OpenBathy - nature du fond sous chaque ping (truth_seabed.csv) de HydroSim (données SIMULÉES), "
           "tools/make_t14f_data.py, set set_t14f.json ; journal " + LOG_NAME,
           "# " + "\t".join(SEABED_COLUMNS)]
    for r in rd:
        if r.get("output") == "hds_sl2":
            out.append("\t".join(r[c] for c in SEABED_COLUMNS))
    return "\n".join(out) + "\n"


def build(hydrosim: str):
    sys.path.insert(0, HERE)
    sys.path.insert(0, hydrosim)
    import make_nmea_capture as mnc  # noqa: E402
    from hydrosim.encoders import sonarlogs  # noqa: E402
    sonarlogs.Sl2Log.PACKET = {**sonarlogs.Sl2Log.PACKET, 0: PRIMARY, 2: DOWNSCAN}  # ce processus seulement
    d = reduced_set(hydrosim)
    set_text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    set_path = os.path.join(DATA, "set_t14f.json")
    tmp = set_path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(set_text)
    try:
        capture, _ = mnc.capture(hydrosim, tmp, SESSION, DURATION)
    finally:
        os.remove(tmp)
    capture = capture.replace("set_t14f.json.tmp", "set_t14f.json")
    # capture : passerelle YD RAW seulement (le moniteur de HydroSim signale aussi les pings du journal)
    capture = "".join(ln for ln in capture.splitlines(True)
                      if ln.startswith("#") or ln.split("\t", 2)[1] == "ydwg_udp")
    truth = mnc.LAST_TARGETS
    if "truth_seabed.csv" not in truth or LOG_NAME not in mnc.LAST_LOGS:
        raise SystemExit("HydroSim sans truth_seabed.csv ou sans journal : version 0.9.4 ou plus nécessaire")
    return {
        "set_t14f.json": set_text.encode("utf-8"),
        "hydrosim_n2k_t14f.tsv": capture.encode("utf-8"),
        "hydrosim_fond_t14f.tsv": seabed_tsv(truth["truth_seabed.csv"]).encode("utf-8"),
        "simule_" + LOG_NAME: mnc.LAST_LOGS[LOG_NAME],
    }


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
