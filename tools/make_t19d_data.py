#!/usr/bin/env python3
# OpenBathy - outils : flux d'essai des sonars ouverts en direct (T19d), écrits par HydroSim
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
"""Flux SIMULÉS de T19d (sonars ouverts en direct : sondes du Ping 1D, échogramme et mosaïque en direct de l'Omniscan
450 SS), écrits par HydroSim (0.9.17 ou plus), qui n'est pas modifié : son moteur est importé ; son set
sets/essai_ping_cibles.json (HS-1) est lu, copié et réduit en mémoire ; chaque écriture d'une sortie est horodatée par
une enveloppe posée sur `Engine._write` dans ce processus seulement (comme la table PACKET de make_t14d_data.py).

Réglages du set (A-VALIDER Q60 g ; tout le reste est gardé : fond, cibles, lignes du levé, navire, graine, Ping 1D à
10 pings/s, 200 points) :
  - sorties réseau remplacées par des fichiers (rien ne part sur le réseau) ;
  - vitesse SPEED_KN nœuds au lieu de 6 (vitesse d'un levé au sonar latéral) et Omniscan à OMNI_RATE_HZ pings/s au
    lieu de 5 (permis à 40 m de portée : aller-retour 53 ms) : quatre fois plus d'échos par passage sur une cible,
    pour que roche_B (2,5 m) et bloc_C (1 m) donnent une tache jugeable sur la mosaïque ;
  - Omniscan : OMNI_POINTS points par bord au lieu de 1 000 (taille des données ; portée 40 m) ;
  - Ping 1D : aération du set (`faults.aeration` de HydroSim, sondes perdues seulement) : pings « sans fond »
    (distance 0, confiance 0, portée maximale de l'appareil), par rafales quand le pilonnement est vif ;
  - HS75 : GGA et HDT à NAV_HZ Hz (au lieu de 10) ; vérité de navigation à TRUTH_NAV_HZ Hz ;
  - fenêtre gardée : WIN_START à WIN_END s du levé, plus les trames de démarrage de chaque sortie (annonce
    « HydroSim SIMULATED DATA », version, type d'appareil ; $PHBSIM) ; dans la fenêtre : roche_B (≈ 196 et 337 s),
    bloc_C (≈ 402 et 672 s), épave_A (≈ 447 s, puis survolée par les deux sonars ≈ 620 s).
Le 2ᵉ écho (e2, au double de la profondeur) est dans le profil : portée manuelle du Ping 1D (`range_m` =
PING1D_RANGE_M, HydroSim 0.9.17 ou plus : demandes HS-3 et HS-4, A-VALIDER Q68).

Écrit dans tests/libs/data/sonar/t19d (données SIMULÉES) :
  simule_ping1d_t19d.bin       octets émis par le Ping 1D (protocole Ping), dans l'ordre
  simule_omniscan450_t19d.bin  octets émis par l'Omniscan 450 SS
  simule_nmea_t19d.nmea        phrases NMEA 0183 du HS75 (position, cap ; $PHBSIM)
  index_t19d.tsv               une ligne par écriture : heure simulée (s), sortie, position et taille dans le fichier de la sortie
                               (pour rejouer les flux à leur rythme)
  truth_nav_t19d.csv, truth_depth_t19d.csv, truth_sidescan_t19d.csv : vérité de HydroSim réduite à la fenêtre
                               (colonnes telles quelles) ; truth_targets_t19d.csv : les cibles
  truth_bottom_t19d.csv        dureté vraie du fond (0 à 1) sous chaque ping du Ping 1D, relevée au calcul du profil
  set_t19d.json                copie réduite du set
  LISEZMOI.md                  version de HydroSim, fenêtre, empreintes SHA-256

  make_t19d_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim          écrit les données
  make_t19d_data.py --hydrosim ... --check                              refait les données et les compare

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
DATA = os.path.join(ROOT, "tests", "libs", "data", "sonar", "t19d")
SESSION = "T19D"
WIN_START = 190.0
WIN_END = 680.0
DURATION = WIN_END + 1.0
OMNI_POINTS = 400
OMNI_RATE_HZ = 10.0
SPEED_KN = 3.0
PING1D_RANGE_M = 35.0
# aération du Ping 1D (HydroSim, Faults.aeration) : rafales de 0,5 à 2 s de sondes perdues ; probabilité qu'une
# rafale commence à un ping = gain × (|vitesse de pilonnement| − seuil) ; pilonnement du set : ±0,25 m en 5,8 s
AERATION = {"enabled": True, "gain": 0.04, "heave_rate_mps": 0.15, "hs_gain": 0.0, "burst_s": [0.5, 2.0],
            "deep_fraction": 0.0}
NAV_HZ = 5.0
TRUTH_NAV_HZ = 5.0
FILES = {"ping1d_udp": "simule_ping1d_t19d.bin", "omniscan_tcp": "simule_omniscan450_t19d.bin",
         "nmea0183_udp": "simule_nmea_t19d.nmea"}


def reduced_set(hydrosim: str) -> dict:
    with open(os.path.join(hydrosim, "sets", "essai_ping_cibles.json"), encoding="utf-8") as fh:
        d = json.load(fh)
    d["name"] = "Essai T19d"
    d["description"] = (
        "OpenBathy T19d (sonars ouverts en direct) : copie réduite du set essai_ping_cibles.json de HydroSim (HS-1) ; "
        "{:.0f} nœuds ; Omniscan {:.0f} pings/s, {} points par bord ; portée du Ping 1D {:.0f} m, aération (pings sans fond) ; GGA et "
        "HDT à {:.0f} Hz ; sorties réseau remplacées par des fichiers, fenêtre de {:.0f} à {:.0f} s gardée "
        "(tools/make_t19d_data.py). Données SIMULÉES.".format(
            SPEED_KN, OMNI_RATE_HZ, OMNI_POINTS, PING1D_RANGE_M, NAV_HZ, WIN_START, WIN_END))
    d["simulation"]["truth_nav_rate_hz"] = TRUTH_NAV_HZ
    d["trajectory"]["speed_kn"] = SPEED_KN
    for o in d["outputs"]:
        o.pop("record_file", None)
        o["transport"] = {"type": "file", "path": FILES[o["id"]]}
    for dev in d["devices"]:
        if dev["id"] == "ping1d":
            dev.setdefault("faults", {})["aeration"] = dict(AERATION)
        for c in dev.get("connections", []):
            if dev["id"] == "ping1d":
                c["range_m"] = PING1D_RANGE_M
            if dev["id"] == "omniscan":
                c["num_results"] = OMNI_POINTS
                c["ping_rate_hz"] = OMNI_RATE_HZ
            if dev["id"] == "hs75":
                for m in c.get("messages", []):
                    if m["code"] in ("GPGGA", "GPHDT"):
                        m["rate_hz"] = NAV_HZ
    return d


def record_hardness() -> list:
    """Dureté du fond donnée par HydroSim à chaque profil du Ping 1D, dans l'ordre (enveloppe de ce processus)."""
    import hydrosim.pingdev as pingdev  # noqa: PLC0415
    got = []
    orig = pingdev.seabed_hardness

    def hardness(bs45):
        got.append(orig(bs45))
        return got[-1]

    pingdev.seabed_hardness = hardness
    return got


def bottom_csv(truth_depth: str, hardness: list) -> str:
    """t_us, t_sim, dureté : une ligne par ping du Ping 1D (même ordre que truth_depth)."""
    rows = [r for r in csv.DictReader(io.StringIO(truth_depth)) if r["device"] == "ping1d"]
    if len(rows) != len(hardness):
        raise RuntimeError("{} pings dans truth_depth, {} duretés".format(len(rows), len(hardness)))
    return "t_us,t_sim,hardness\n" + "".join(
        "{},{},{:.4f}\n".format(r["t_us"], r["t_sim"], h) for r, h in zip(rows, hardness))


def csv_window(text: str, keep) -> bytes:
    rows = list(csv.reader(io.StringIO(text)))
    out = io.StringIO()
    w = csv.writer(out, lineterminator="\n")
    w.writerow(rows[0])
    for r in rows[1:]:
        if keep(dict(zip(rows[0], r))):
            w.writerow(r)
    return out.getvalue().encode("utf-8")


def in_win(t: float) -> bool:
    return WIN_START <= t <= WIN_END


def run_set(hydrosim: str) -> dict:
    sys.path.insert(0, hydrosim)
    from hydrosim import __version__ as hs_version  # noqa: PLC0415
    from hydrosim.engine import Engine  # noqa: PLC0415
    from hydrosim.setfile import load  # noqa: PLC0415
    d = reduced_set(hydrosim)
    set_text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    writes = []  # (t, sortie, octets) : écritures réellement faites (sortie non coupée)
    with tempfile.TemporaryDirectory() as tmp:
        set_path = os.path.join(tmp, "set_t19d.json")
        with open(set_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(set_text)
        data = load(set_path)
        start = datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc)
        eng = Engine(data, out_dir=os.path.join(tmp, "out"), start_utc=start)
        eng.session = SESSION
        orig = eng._write

        def write(out, payload, t):  # enveloppe de ce processus : heure de chaque écriture
            before = out.transport.dropped
            orig(out, payload, t)
            if out.transport.dropped == before:
                writes.append((t, out.id, bytes(payload)))

        eng._write = write
        hardness = record_hardness()
        eng.run(duration_s=DURATION, fast=True)
        run = eng.run_dir
        truth = {}
        for name in ("truth_nav.csv", "truth_depth.csv", "truth_sidescan.csv", "truth_targets.csv"):
            with open(os.path.join(run, name), encoding="utf-8", newline="") as fh:
                truth[name] = fh.read()
    # fenêtre : trames de démarrage (premières écritures de chaque sortie, à t = 0) et écritures de la fenêtre
    bufs = {k: bytearray() for k in FILES}
    index = ["# OpenBathy - écritures des sorties de HydroSim (données SIMULÉES) : heure simulée (s), sortie, position "
             "et taille dans son fichier ; tools/make_t19d_data.py, set set_t19d.json",
             "# t_sim_s\tsortie\tposition\ttaille"]
    last = None  # écritures successives d'une même sortie au même instant : une ligne
    for t, out, b in writes:
        if not (t <= 0.0 or in_win(t)):
            continue
        buf = bufs[out]
        key = ("{:.3f}".format(t), out)
        if key == last:
            p = index[-1].split("\t")
            index[-1] = "\t".join(p[:3] + [str(int(p[3]) + len(b))])
        else:
            index.append("{}\t{}\t{}\t{}".format(key[0], out, len(buf), len(b)))
        last = key
        buf += b
    files = {FILES[k]: bytes(v) for k, v in bufs.items()}
    files["index_t19d.tsv"] = ("\n".join(index) + "\n").encode("utf-8")
    margin = 1.0  # vérité de navigation un peu au-delà de la fenêtre (interpolation)
    files["truth_nav_t19d.csv"] = csv_window(
        truth["truth_nav.csv"], lambda r: WIN_START - margin <= float(r["t_sim"]) <= WIN_END + margin)
    files["truth_depth_t19d.csv"] = csv_window(truth["truth_depth.csv"], lambda r: in_win(float(r["t_sim"])))
    files["truth_bottom_t19d.csv"] = csv_window(
        bottom_csv(truth["truth_depth.csv"], hardness), lambda r: in_win(float(r["t_sim"])))
    files["truth_sidescan_t19d.csv"] = csv_window(truth["truth_sidescan.csv"], lambda r: in_win(float(r["t_sim"])))
    files["truth_targets_t19d.csv"] = csv_window(truth["truth_targets.csv"], lambda r: True)
    files["set_t19d.json"] = set_text.encode("utf-8")
    files["LISEZMOI.md"] = readme(files, hs_version)
    return files


def readme(files: dict, version: str) -> bytes:
    lines = [
        "# Données d'essai de T19d (sonars ouverts en direct) — SIMULATION",
        "",
        "Données **SIMULÉES** par HydroSim {} (non modifié), refaites octet pour octet par".format(version),
        "`tools/make_t19d_data.py` (détail des réductions dans l'outil). Aucune donnée réelle.",
        "",
        "- Set : copie réduite de `sets/essai_ping_cibles.json` (`set_t19d.json`), session HydroSim `{}`.".format(
            SESSION),
        "- Fenêtre : {:.0f} à {:.0f} s du levé (heure simulée ; 0 s = 2026-11-26 10:00:00 UTC), plus les trames de "
        "démarrage de chaque sortie (t = 0).".format(WIN_START, WIN_END),
        "- Navire à {:.0f} nœuds (lignes du set inchangées).".format(SPEED_KN),
        "- Ping 1D : 115 kHz, distance 1212 et profil 1300 (200 points), 10 pings/s, voie UDP 9090 de HydroSim ; "
        "aération du set (pings sans fond : distance 0, confiance 0). Portée manuelle de {:.0f} m : "
        "le 2ᵉ écho est dans le profil.".format(PING1D_RANGE_M),
        "- Omniscan 450 SS : os_ping_params 2197 et os_mono_profile 2198 (bâbord voie 0, tribord voie 1), portée "
        "40 m, {} points par bord, {:.0f} pings/s, voie TCP 51200.".format(OMNI_POINTS, OMNI_RATE_HZ),
        "- NMEA 0183 du HS75 : GGA et HDT à {:.0f} Hz, RMC et ZDA à 1 Hz, $PHBSIM.".format(NAV_HZ),
        "- `index_t19d.tsv` : heure de chaque écriture, pour rejouer les flux à leur rythme.",
        "- Vérité réduite à la fenêtre : `truth_nav` ({:.0f} Hz, ± 1 s), `truth_depth` (Ping 1D), "
        "`truth_bottom` (dureté du fond sous le Ping 1D), "
        "`truth_sidescan` (Omniscan : cible vue, bord, portée oblique, ombre), `truth_targets`.".format(TRUTH_NAV_HZ),
        "- Essai de contrôle sans HydroSim : `sonar_data_t19d` (`tests/libs/test_sonar_data.cpp`).",
        "",
        "Refaire (PowerShell, avec HydroSim) :",
        "",
        "```powershell",
        "D:\\Bathymetry\\Projets\\HydroSim\\.venv\\Scripts\\python.exe -I -B tools\\make_t19d_data.py "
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
