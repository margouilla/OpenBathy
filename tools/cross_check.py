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
"""Lecture croisée .hbj entre le C++ (bathycore::model, via test_model) et tools/hbj.py.

  cross_check.py --exe <test_model> --dir <dossier temporaire>

1. les fichiers de référence de tests/data/ sont reproduits à l'identique par make_refdata.py ;
2. C++ -> Python : test_model écrit un .hbj depuis un CSV, hbj.py le relit et le compare ;
3. Python -> C++ : hbj.py écrit un .hbj (masques complet et partiel), test_model le relit et le compare.
Lancé par ctest (essai « cross_python »). Fichiers temporaires effacés si tout a réussi.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hbj  # noqa: E402
import make_refdata  # noqa: E402

DATA = make_refdata.DATA


def run(cmd: list[str]) -> int:
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    out = (r.stdout + r.stderr).strip()
    if out:
        print("    " + out.replace("\n", "\n    "))
    return r.returncode


def main() -> int:
    hbj.utf8_console()
    a = argparse.ArgumentParser()
    a.add_argument("--exe", required=True)
    a.add_argument("--dir", required=True)
    args = a.parse_args()
    shutil.rmtree(args.dir, ignore_errors=True)
    os.makedirs(args.dir)
    tmp = lambda n: os.path.join(args.dir, n)  # noqa: E731
    ref = lambda n: os.path.join(DATA, n)  # noqa: E731
    fails = 0

    def step(title: str, code: int) -> None:
        nonlocal fails
        print(("OK    " if code == 0 else "ÉCHEC ") + title)
        fails += code != 0

    # 1. données de référence reproductibles
    step("données de référence reproduites par make_refdata.py",
         run([sys.executable, "-I", "-B", os.path.join(HERE, "make_refdata.py"), "--check"]))

    # 2. C++ -> Python
    for name, m in (("ref_36", "0"), ("ref_52", "0x7f")):
        out = tmp(f"cpp_{name}.hbj")
        code = run([args.exe, "--write", ref(f"{name}.csv"), out, "--mask", m, "--simulated"])
        if code == 0:
            code = run([sys.executable, "-I", "-B", os.path.join(HERE, "hbj.py"), "compare", out, ref(f"{name}.csv")])
        step(f"C++ écrit {name}, Python relit", code)

    # 3. Python -> C++ (masque complet, puis partiel : tvu + bi + voie)
    src = hbj.soundings_from_csv(ref("ref_52.csv"))
    for title, m in (("masque complet", hbj.M_KNOWN), ("masque partiel 0x45", hbj.M_TVU | hbj.M_BI | hbj.M_CHAN)):
        out = tmp(f"py_{m:02x}.hbj")
        h = hbj.Header(mask=m, record_size=0, simulated=True, json_text='{"hb_version":"cross_check"}')
        hbj.write_hbj(out, src, h)
        expected = tmp(f"py_{m:02x}.csv")
        make_refdata.write_csv(expected, make_refdata.as_read(src, m, h.record_size))
        step(f"Python écrit ({title}), C++ relit", run([args.exe, "--compare", out, expected]))

    # 4. les fichiers refusés le sont aussi par Python, avec le même motif
    for name, why in (("ref_32.hbj", "taille d'enregistrement 32"), ("ref_v2.hbj", "version de format 2 inconnue")):
        try:
            hbj.read_hbj(ref(name))
            code = 1
        except hbj.HbjError as e:
            code = 0 if why in str(e) else 1
        step(f"Python refuse {name}", code)

    if fails:
        print(f"ÉCHEC : {fails} étape(s) ; fichiers gardés dans {args.dir}")
        return 1
    shutil.rmtree(args.dir, ignore_errors=True)
    print("lecture croisée C++ / Python réussie")
    return 0


if __name__ == "__main__":
    sys.exit(main())
