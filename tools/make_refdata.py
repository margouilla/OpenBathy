#!/usr/bin/env python3
# bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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
"""Fabrique les fichiers .hbj de référence de tests/libs/data/ à partir de tests/libs/data/truth_depth.csv
(vérité terrain HydroSim, données simulées), avec tools/hbj.py seul (pas de code C++).

  make_refdata.py            écrit les fichiers dans tests/libs/data/
  make_refdata.py --check    vérifie que les fichiers rangés sont identiques octet pour octet
  make_refdata.py --out DIR  écrit ailleurs
Voir tests/libs/data/LISEZMOI.md pour le contenu de chaque fichier.
"""

from __future__ import annotations

import argparse
import dataclasses
import os
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hbj  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "tests", "libs", "data")
SESSION = bytes.fromhex("3f2a00000000400080000000000000b1")
HYDROSIM_SESSION = "bd3215a8"   # run.json de l'exécution HydroSim (voir LISEZMOI.md)
EDGE_COUNT = 40                 # sondes des fichiers de cas limites
F_KHZ = {"dst810": 200, "hds": 83}

FILES = ["ref_36.hbj", "ref_36.csv", "ref_52.hbj", "ref_52.csv", "ref_tronque.hbj", "ref_tronque.csv",
         "ref_60.hbj", "ref_60.csv", "ref_masque.hbj", "ref_masque.csv", "ref_32.hbj", "ref_v2.hbj",
         "ref_56.hbj", "ref_56.csv"]
V012 = hbj.M_KNOWN_V012   # fichiers d'avant thu (contrat v0.12), gardés tels quels : « anciens fichiers »


def with_attributes(ss: list[hbj.Sounding], devices: list[str]) -> list[hbj.Sounding]:
    """Attributs de fond INVENTÉS (formules simples, documentées dans LISEZMOI.md)."""
    out = []
    for i, s in enumerate(ss):
        e1 = 100.0 + (i % 50)
        out.append(dataclasses.replace(
            s, tvu=0.05 + 0.01 * s.z, fix=8, bi=-20.0 - 0.5 * s.z, e1=e1, e2=0.25 * e1,
            f_khz=F_KHZ.get(devices[s.stream], 200), chan=0))
    return out


def as_read(ss: list[hbj.Sounding], mask: int, record_size: int) -> list[hbj.Sounding]:
    """Ce qu'un lecteur doit rendre : valeurs arrondies en float32, champs hors masque absents."""
    h = hbj.Header(mask=mask, record_size=record_size)
    return [hbj.decode_record(hbj.encode_record(s, mask, record_size), h) for s in ss]


def write_csv(path: str, ss: list[hbj.Sounding], fields: list[str] = hbj.CSV_FIELDS) -> None:
    with open(path, "w", newline="", encoding="utf-8") as fh:
        hbj.soundings_to_csv(ss, fh, fields)


def write_csv_v012(path: str, ss: list[hbj.Sounding]) -> None:
    write_csv(path, ss, hbj.CSV_FIELDS_V012)


def patch(path_in: str, path_out: str, offset: int, fmt: str, value: int, cut: int = 0) -> None:
    with open(path_in, "rb") as fh:
        b = bytearray(fh.read())
    struct.pack_into(fmt, b, offset, value)
    with open(path_out, "wb") as fh:
        fh.write(b[:len(b) - cut] if cut else b)


def build(out: str) -> None:
    os.makedirs(out, exist_ok=True)
    ss, devices = hbj.from_truth(os.path.join(DATA, "truth_depth.csv"))
    t0 = ss[0].t_us
    js36 = hbj.truth_json(devices, HYDROSIM_SESSION, t0)
    js52 = hbj.truth_json(devices, HYDROSIM_SESSION, t0,
                          {d: {"chan": 0, "f_khz": F_KHZ.get(d, 200)} for d in devices})
    p = lambda n: os.path.join(out, n)  # noqa: E731

    # 1. référence 36 octets : vérité terrain seule (masque 0)
    h36 = hbj.Header(record_size=0, simulated=True, session=SESSION, json_text=js36)
    hbj.write_hbj(p("ref_36.hbj"), ss, h36)
    write_csv_v012(p("ref_36.csv"), as_read(ss, 0, 36))

    # 2. référence 52 octets : mêmes sondes + tvu, fix et attributs de fond inventés (masque complet)
    s52 = with_attributes(ss, devices)
    h52 = hbj.Header(mask=V012, record_size=0, simulated=True, session=SESSION, json_text=js52)
    hbj.write_hbj(p("ref_52.hbj"), s52, h52)
    write_csv_v012(p("ref_52.csv"), as_read(s52, V012, 52))

    # cas limites, sur les EDGE_COUNT premières sondes
    e36, e52 = ss[:EDGE_COUNT], s52[:EDGE_COUNT]
    tmp36 = p("_e36.hbj")
    hbj.write_hbj(tmp36, e36, dataclasses.replace(h36, record_size=0))
    # 3. arrêt brutal : coupé au milieu du dernier enregistrement (17 octets en moins)
    patch(tmp36, p("ref_tronque.hbj"), 4, "<H", 1, cut=17)
    write_csv_v012(p("ref_tronque.csv"), as_read(e36[:-1], 0, 36))
    # 4. extension future : enregistrements de 60 octets, 8 octets inconnus (0xA5) à sauter
    hbj.write_hbj(p("ref_60.hbj"), e52, dataclasses.replace(h52, record_size=60), fill=0xA5)
    write_csv_v012(p("ref_60.csv"), as_read(e52, V012, 52))
    # 5. masque partiel : bit tvu à 0 alors que les octets portent une valeur -> tvu absent
    tmp52 = p("_e52.hbj")
    hbj.write_hbj(tmp52, e52, dataclasses.replace(h52, record_size=0))
    patch(tmp52, p("ref_masque.hbj"), 12, "<I", V012 & ~hbj.M_TVU)
    write_csv_v012(p("ref_masque.csv"), as_read(e52, V012 & ~hbj.M_TVU, 52))
    # 6. taille d'enregistrement 32 (< 36) : refusé
    patch(tmp36, p("ref_32.hbj"), 6, "<H", 32)
    # 7. version de format 2 : refusé (G3)
    patch(tmp36, p("ref_v2.hbj"), 4, "<H", 2)
    # 8. thu (contrat C2 v0.13) : enregistrements de 56 octets, masque complet, thu INVENTÉE
    s56 = [dataclasses.replace(s, thu=0.05 + 0.01 * (i % 200)) for i, s in enumerate(s52)]
    h56 = dataclasses.replace(h52, mask=hbj.M_KNOWN, record_size=0)
    hbj.write_hbj(p("ref_56.hbj"), s56, h56)
    write_csv(p("ref_56.csv"), as_read(s56, hbj.M_KNOWN, 56))
    os.remove(tmp36)
    os.remove(tmp52)


def main() -> int:
    hbj.utf8_console()
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument("--check", action="store_true")
    a.add_argument("--out", default=None)
    args = a.parse_args()
    if not args.check:
        build(args.out or DATA)
        print(f"fichiers de référence écrits dans {args.out or DATA}")
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        build(tmp)
        bad = []
        for n in FILES:
            with open(os.path.join(tmp, n), "rb") as x, open(os.path.join(DATA, n), "rb") as y:
                if x.read() != y.read():
                    bad.append(n)
    if bad:
        print("ÉCHEC : fichiers de référence différents : " + ", ".join(bad), file=sys.stderr)
        return 1
    print(f"{len(FILES)} fichiers de référence identiques")
    return 0


if __name__ == "__main__":
    sys.exit(main())
