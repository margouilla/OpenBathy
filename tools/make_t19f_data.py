#!/usr/bin/env python3
# OpenBathy - outils : journaux d'essai Humminbird et Garmin (T19f), écrits par les encodeurs de HydroSim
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
"""Journaux SIMULÉS Humminbird (.DAT / .SON / .IDX) et Garmin (.RSD) de l'essai T19f, écrits par HydroSim (0.9.4 ou
plus), qui n'est pas modifié (ses encodeurs sont importés ; son set est lu, copié et réduit en mémoire).

1. Petits journaux de contrôle des champs (tests/libs/data/sonar), écrits directement par les encodeurs
   (HumminbirdLog, RsdLog) avec les pings synthétiques de tools/sonarlog_check.py (`gen_meta`) : toutes les voies,
   14 pings (Humminbird) ou 40 (Garmin) ; Humminbird dans ses quatre variantes (9xx, helix, solix, onix), Garmin .RSD.
     simule_gen_<variante>.DAT + dossier simule_gen_<variante>/   simule_gen.RSD
2. Journaux du set aux cibles réduit de T14d (tests/hydrobridge/data), par une exécution de HydroSim : même set
   que tools/make_t14d_data.py (dorsale NMEA 2000, HS75, trajectoire, cibles, graine), l'écran HDS écrivant un
   journal Humminbird 9xx et un journal Garmin .RSD (voie latérale seule) au lieu du .sl2 ; journaux de LOG_START à
   LOG_END s (roche_B vue vers l'est puis vers l'ouest, bloc_C et épave_A vers l'ouest). Humminbird : portée
   HUM_RANGE_M, HUM_RATE_HZ pings/s (pas fixe de 2 cm par échantillon : taille du fichier). La dorsale et la
   navigation sont celles de T14d (vérifié : vérité de navigation identique ligne pour ligne) ; la capture
   hydrosim_n2k_t14d.tsv sert telle quelle.
     simule_hum_t19f.DAT + dossier simule_hum_t19f/   simule_rsd_t19f.RSD
     hydrosim_journaux_t19f.tsv : « # premier_ping » de chaque journal (heure vraie du premier ping) et
                                  truth_sidescan.csv des deux journaux (colonnes telles quelles)
     set_t19f.json : copie réduite du set

  make_t19f_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim          écrit les données
  make_t19f_data.py --hydrosim ... --check                              vérifie les données rangées

Lancer avec le Python de HydroSim (son environnement .venv).
"""

from __future__ import annotations

import argparse
import csv
import io
import json
import math
import os
import random
import sys
import tempfile
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DATA_HB = os.path.join(ROOT, "tests", "hydrobridge", "data")
DATA_LIBS = os.path.join(ROOT, "tests", "libs", "data", "sonar")
SESSION = "T14D"      # même session que T14d : même vérité
LOG_START = 85.0
LOG_END = 250.0
DURATION = 255.0
HUM_RANGE_M = 30.0
HUM_RATE_HZ = 2.5
HUM_NAME = "hum_t19f.DAT"
RSD_NAME = "rsd_t19f.RSD"
VARIANTS = ("9xx", "helix", "solix", "onix")
GEN_HUM_PINGS = 14    # pings synthétiques par journal Humminbird de contrôle (2 cm par échantillon : taille)
GEN_RSD_PINGS = 40


def gen_meta(k: int) -> dict:
    """Pings synthétiques (même suite que tools/sonarlog_check.py)."""
    depth = 12.0 + 2.0 * math.sin(k / 7.0)
    return dict(time_ms=100 * k + 3, creation_unix=1795687200 + k // 10, depth_m=depth if k % 13 else None,
                keel_m=0.4, lat=48.3801 + k * 1e-5, lon=-4.4923 + k * 2e-5, gps_speed_kn=6.0 + 0.01 * k,
                track_rad=1.5 + 0.001 * k, heading_rad=1.52 if k % 2 else None, temp_c=13.9,
                water_speed_kn=5.8, altitude_m=None if k % 3 else 41.0)


def write_gen(hydrosim: str, out_dir: str) -> list:
    """Petits journaux de contrôle (pings synthétiques) ; rend les chemins écrits (.DAT, .RSD)."""
    sys.path.insert(0, hydrosim)
    try:
        from hydrosim.acoustics import SonarSynth, auto_range_m, side_bytes, sidescan_bytes  # noqa: PLC0415
    except ImportError:  # HydroSim antérieur
        from hydrosim.encoders.sl2 import SonarSynth, auto_range_m, side_bytes, sidescan_bytes  # noqa: PLC0415
    from hydrosim.encoders.sonarlogs import HumminbirdLog, RsdLog  # noqa: PLC0415
    paths = []

    def pings(w, split: bool, rng: random.Random, n: int):
        synth = SonarSynth(rng)
        for k in range(n):
            meta = gen_meta(k)
            depth = 12.0 + 2.0 * math.sin(k / 7.0)
            for ch, fk in (("primary", 200), ("secondary", 83), ("downscan", 455)):
                lower = auto_range_m(depth)
                data = synth.ping(256, 0.0, lower, depth, fk, 0.6, downscan=ch == "downscan")
                w.write_ping(ch, fk, 0.0, lower, data, meta)
            bins = [0.4 + 0.3 * math.sin(j / 9.0) for j in range(100)]
            if split:
                w.write_ping("sidescan_port", 455, 0.0, 4.0, side_bytes(bins, rng), meta)
                w.write_ping("sidescan_stbd", 455, 0.0, 4.0, side_bytes(list(reversed(bins)), rng), meta)
            else:
                w.write_ping("sidescan_composite", 455, 0.0, 4.0, sidescan_bytes(bins, bins, rng), meta)

    for v in VARIANTS:
        path = os.path.join(out_dir, "simule_gen_{}.DAT".format(v))
        with open(path, "wb") as fh:
            w = HumminbirdLog(fh, path, "salt_shallow", v)
            pings(w, True, random.Random(2026), GEN_HUM_PINGS)
            w.close()
        paths.append(path)
    path = os.path.join(out_dir, "simule_gen.RSD")
    with open(path, "wb") as fh:
        w = RsdLog(fh)
        pings(w, False, random.Random(2026), GEN_RSD_PINGS)
        w.close()
    paths.append(path)
    return paths


def reduced_set(hydrosim: str) -> dict:
    sys.path.insert(0, HERE)
    import make_t14d_data as t14d  # noqa: PLC0415
    d = t14d.reduced_set(hydrosim)
    d["name"] = "Essai T19f"
    d["description"] = (
        "OpenBathy T19f (journaux Humminbird et Garmin) : copie réduite du set essai_cibles_sl.json de HydroSim, "
        "comme T14d (tools/make_t14d_data.py) ; l'écran HDS écrit un journal Humminbird 9xx (latéral seul, ±{:.0f} m, "
        "{} pings/s) et un journal Garmin .RSD (latéral seul, {} échantillons) de {:.0f} à {:.0f} s au lieu du .sl2 "
        "(tools/make_t19f_data.py). Données SIMULÉES.".format(HUM_RANGE_M, HUM_RATE_HZ, t14d.SAMPLES, LOG_START, LOG_END))
    d["outputs"] = [o for o in d["outputs"] if o["id"] != "hds_sl2"] + [
        {"id": "hds_hum", "format": "humminbird", "name": "Journal Humminbird (simulé)",
         "transport": {"type": "file", "path": HUM_NAME}},
        {"id": "hds_rsd", "format": "rsd", "name": "Journal Garmin .RSD (simulé)",
         "transport": {"type": "file", "path": RSD_NAME}},
    ]
    for dev in d["devices"]:
        if dev["id"] == "hds":
            base = dev["connections"][0]
            hum = json.loads(json.dumps(base))
            hum["output"] = "hds_hum"
            hum["humminbird_variant"] = "9xx"
            hum["ping_rate_hz"] = HUM_RATE_HZ
            hum["channels"][0]["range_m"] = HUM_RANGE_M
            hum.pop("bytes_per_sounding", None)
            rsd = json.loads(json.dumps(base))
            rsd["output"] = "hds_rsd"
            rsd.pop("bytes_per_sounding", None)
            dev["connections"] = [hum, rsd]
    d["fault_schedule"] = [f for f in d["fault_schedule"] if f["output"] != "hds_sl2"]
    for out in ("hds_hum", "hds_rsd"):
        d["fault_schedule"] += [
            {"kind": "output_off", "output": out, "t": 0.0, "duration_s": LOG_START},
            {"kind": "output_off", "output": out, "t": LOG_END, "duration_s": DURATION},
        ]
    return d


def run_set(hydrosim: str):
    sys.path.insert(0, HERE)
    sys.path.insert(0, hydrosim)
    import make_nmea_capture as mnc  # noqa: PLC0415
    from hydrosim.engine import Engine  # noqa: PLC0415
    from hydrosim.setfile import load  # noqa: PLC0415
    d = reduced_set(hydrosim)
    set_text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    files = {}
    with tempfile.TemporaryDirectory() as tmp:
        set_path = os.path.join(tmp, "set_t19f.json")
        with open(set_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(set_text)
        data = load(set_path)
        start = datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc)
        eng = Engine(data, out_dir=os.path.join(tmp, "out"), start_utc=start)
        eng.session = SESSION
        eng.run(duration_s=DURATION, fast=True)
        run = eng.run_dir
        first = {}
        for rec in eng.recorders:
            if rec.t0_unix is not None:
                first[os.path.basename(rec.transport.path)] = rec.t0_unix - eng.world.unix(0.0)
        set_rel = "tests/hydrobridge/data/set_t19f.json"
        nav = mnc.reduce_nav(run, set_rel, SESSION, mnc.spec_version(hydrosim), first)
        with open(os.path.join(run, "truth_sidescan.csv"), encoding="utf-8", newline="") as fh:
            rows = list(csv.reader(io.StringIO(fh.read())))
        # journaux : .DAT + dossier, .RSD
        stem = os.path.splitext(HUM_NAME)[0]
        files["simule_" + HUM_NAME] = open(os.path.join(run, HUM_NAME), "rb").read()
        for name in sorted(os.listdir(os.path.join(run, stem))):
            files["simule_{}/{}".format(stem, name)] = open(os.path.join(run, stem, name), "rb").read()
        files["simule_" + RSD_NAME] = open(os.path.join(run, RSD_NAME), "rb").read()
    # navigation : identique à celle de T14d (sinon la capture de T14d ne convient pas)
    ref = open(os.path.join(DATA_HB, "hydrosim_nav_t14d.tsv"), encoding="utf-8").read()
    mine = [ln for ln in nav.splitlines() if not ln.startswith("#") and float(ln.split("\t", 1)[0]) >= 79.0]
    theirs = [ln for ln in ref.splitlines() if not ln.startswith("#")]
    if not mine or mine != theirs[:len(mine)]:
        raise SystemExit("vérité de navigation différente de celle de T14d : capture hydrosim_n2k_t14d.tsv inutilisable")
    out = ["# OpenBathy - journaux de T19f et échos des cibles (truth_sidescan.csv) de HydroSim (données SIMULÉES), "
           "tools/make_t19f_data.py, set set_t19f.json"]
    for name in (HUM_NAME, RSD_NAME):
        out.append("# premier_ping\t{}\t{:.6f}".format(name, first[name]))
    out.append("# " + "\t".join(rows[0]))
    for r in rows[1:]:
        if dict(zip(rows[0], r)).get("output") in ("hds_hum", "hds_rsd"):
            out.append("\t".join(r))
    files["hydrosim_journaux_t19f.tsv"] = ("\n".join(out) + "\n").encode("utf-8")
    files["set_t19f.json"] = set_text.encode("utf-8")
    return files


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--check", action="store_true", help="vérifie que les données rangées sont reproduites")
    a = ap.parse_args()
    hydrosim = os.path.abspath(a.hydrosim)
    files = {}
    with tempfile.TemporaryDirectory() as tmp:
        for p in write_gen(hydrosim, tmp):
            names = [os.path.basename(p)]
            stem = os.path.splitext(p)[0]
            if os.path.isdir(stem):
                names += [os.path.basename(stem) + "/" + n for n in sorted(os.listdir(stem))]
            for n in names:
                files[("libs", n)] = open(os.path.join(tmp, n), "rb").read()
    for n, data in run_set(hydrosim).items():
        files[("hb", n)] = data
    same = True
    for (where, name), data in sorted(files.items()):
        path = os.path.join(DATA_LIBS if where == "libs" else DATA_HB, *name.split("/"))
        if a.check:
            try:
                with open(path, "rb") as fh:
                    ok = fh.read() == data
            except OSError:
                ok = False
            print(("identique : " if ok else "DIFFÉRENT : ") + name)
            same = same and ok
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as fh:
                fh.write(data)
            print("{} : {} octets".format(path, len(data)))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
