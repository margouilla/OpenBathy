#!/usr/bin/env python3
# OpenBathy - outils : contrôle croisé de l'export CSV de HydroBridge
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""Contrôle d'un CSV écrit par `hydrobridge export` (consigne T06, A-VALIDER Q28 c).

Les sondes du journal `.hbj` sont lues par tools/hbj.py (implémentation Python écrite d'après le contrat C2, sans le
code C++), triées par temps puis par flux, sans les rejetées (sauf --rejected), puis comparées ligne à ligne au CSV :
entête exacte, heure ISO 8601 UTC à la µs, lat / lon à 5e-9 °, z, tvu et thu au mm, état, simulé (sonde ou entête),
estime, fix, flux, voie, fréquence, attributs de fond ; champ vide = inconnu.

Usage : check_csv.py --hbj <journal.hbj> [<suivant_2.hbj>…] --csv <fichier.csv> [--rejected]
Code de sortie 0 si tout concorde, 1 sinon.
"""
import argparse
import csv
import datetime
import importlib.util
import math
import pathlib
import sys

HEADER = ["time_utc", "lat", "lon", "z_m", "zref", "quality", "simulated", "dead_reckoning", "fix", "tvu_m",
          "stream", "chan", "f_khz", "bi_db", "e1", "e2", "thu_m"]  # thu_m : A-VALIDER Q40 b
QUALITY = ["valid", "doubtful", "rejected", "interpolated"]


def load_hbj_module():
    p = pathlib.Path(__file__).resolve().parent / "hbj.py"
    spec = importlib.util.spec_from_file_location("hbj", p)
    m = importlib.util.module_from_spec(spec)
    sys.modules["hbj"] = m  # les dataclasses de hbj.py cherchent leur module ici
    spec.loader.exec_module(m)
    return m


def iso(t_us: int) -> str:
    d = datetime.datetime(1970, 1, 1, tzinfo=datetime.timezone.utc) + datetime.timedelta(microseconds=t_us)
    return d.strftime("%Y-%m-%dT%H:%M:%S.") + f"{d.microsecond:06d}Z"


def close(text: str, v, tol: float, rel: bool = False) -> bool:
    if v is None or (isinstance(v, float) and math.isnan(v)):
        return text == ""
    if text == "":
        return False
    x = float(text)
    return abs(x - v) <= (tol * max(1.0, abs(v)) if rel else tol)


def same_int(text: str, v) -> bool:
    return text == ("" if v is None else str(v))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--hbj", nargs="+", required=True)
    ap.add_argument("--csv", required=True)
    ap.add_argument("--rejected", action="store_true")
    a = ap.parse_args()
    hbj = load_hbj_module()
    sounds = []
    head = None
    for p in a.hbj:
        h, s = hbj.read_hbj(p)
        head = head or h
        sounds.extend(s)
    sounds.sort(key=lambda s: (s.t_us, s.stream))  # tri stable, comme l'export
    if not a.rejected:
        sounds = [s for s in sounds if s.state != hbj.REJECTED]
    zref = "surface"
    if head.zref_datum:
        import json
        zref = (json.loads(head.json_text or "{}").get("datum") or "datum")
    with open(a.csv, newline="", encoding="utf-8") as f:
        rows = list(csv.reader(f))
    errors = []
    if not rows or rows[0] != HEADER:
        errors.append(f"entête différente : {rows[0] if rows else None}")
    rows = rows[1:]
    if len(rows) != len(sounds):
        errors.append(f"{len(rows)} lignes, {len(sounds)} sondes attendues")
    for i, (r, s) in enumerate(zip(rows, sounds)):
        if len(r) != len(HEADER):
            errors.append(f"ligne {i + 2} : {len(r)} colonnes")
            continue
        sim = "1" if (s.simulated or head.simulated) else "0"
        checks = [
            ("time_utc", r[0] == iso(s.t_us)),
            ("lat", close(r[1], s.lat, 5e-9)),
            ("lon", close(r[2], s.lon, 5e-9)),
            ("z_m", close(r[3], s.z, 5e-4)),
            ("zref", r[4] == zref),
            ("quality", r[5] == QUALITY[s.state]),
            ("simulated", r[6] == sim),
            ("dead_reckoning", r[7] == ("1" if s.dr else "0")),
            ("fix", same_int(r[8], s.fix)),
            ("tvu_m", close(r[9], s.tvu, 5e-4)),
            ("stream", r[10] == str(s.stream)),
            ("chan", same_int(r[11], s.chan)),
            ("f_khz", same_int(r[12], s.f_khz)),
            ("bi_db", close(r[13], s.bi, 5e-3)),
            ("e1", close(r[14], s.e1, 1e-5, True)),
            ("e2", close(r[15], s.e2, 1e-5, True)),
            ("thu_m", close(r[16], s.thu, 5e-4)),
        ]
        bad = [n for n, ok in checks if not ok]
        if bad:
            errors.append(f"ligne {i + 2} : {', '.join(bad)} : {','.join(r)}")
        if len(errors) > 20:
            break
    if errors:
        for e in errors[:20]:
            print(e)
        print("ÉCHEC du contrôle du CSV")
        return 1
    print(f"CSV conforme au journal : {len(rows)} sondes ({a.csv})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
