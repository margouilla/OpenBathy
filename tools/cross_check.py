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

1. les fichiers de référence de tests/libs/data/ sont reproduits à l'identique par make_refdata.py ;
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


def run_out(cmd: list[str]) -> tuple[int, str]:
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    out = (r.stdout + r.stderr).strip()
    if out:
        print("    " + out.replace("\n", "\n    "))
    return r.returncode, out


def run(cmd: list[str]) -> int:
    return run_out(cmd)[0]


def refusal(out: str) -> str:
    """Motif d'un refus d'écriture, sans le préfixe propre à chaque outil."""
    for prefix in ("ÉCHEC ", "écriture refusée : "):
        if out.startswith(prefix):
            return out[len(prefix):].strip()
    return out.strip()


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
    for name, m in (("ref_36", "0"), ("ref_52", "0x7f"), ("ref_56", "0xff")):
        out = tmp(f"cpp_{name}.hbj")
        code = run([args.exe, "--write", ref(f"{name}.csv"), out, "--mask", m, "--simulated"])
        if code == 0:
            code = run([sys.executable, "-I", "-B", os.path.join(HERE, "hbj.py"), "compare", out, ref(f"{name}.csv")])
        step(f"C++ écrit {name}, Python relit", code)

    # 3. Python -> C++ (masque complet avec thu, masque d'avant thu, partiels : tvu + bi + voie ; thu + fix)
    src = hbj.soundings_from_csv(ref("ref_56.csv"))
    for title, m in (("masque complet", hbj.M_KNOWN), ("masque d'avant thu 0x7f", hbj.M_KNOWN_V012),
                     ("masque partiel 0x45", hbj.M_TVU | hbj.M_BI | hbj.M_CHAN),
                     ("masque partiel 0x82", hbj.M_THU | hbj.M_FIX)):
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

    # 5. ordre par flux (G5) : les deux écrivains refusent les mêmes cas, avec le même motif
    base = src[:6]
    cases = {
        "recul dans un lot": ([(1, 100), (2, 50), (1, 100), (1, 90), (2, 60), (1, 110)], 0),
        "recul d'un lot au suivant": ([(1, 100), (2, 50), (1, 120), (2, 40), (1, 130), (2, 70)], 2),
    }
    for title, (tv, lot) in cases.items():
        ss = [hbj.dataclasses_replace(s, stream=st, t_us=t) for s, (st, t) in zip(base, tv)]
        csv_path = tmp(f"ordre_{lot}.csv")
        make_refdata.write_csv(csv_path, ss)
        lot_args = ["--lot", str(lot)] if lot else []
        c_code, c_out = run_out([args.exe, "--write", csv_path, tmp(f"ordre_cpp_{lot}.hbj"), "--mask", "0x7f",
                                 *lot_args])
        p_code, p_out = run_out([sys.executable, "-I", "-B", os.path.join(HERE, "hbj.py"), "write", csv_path,
                                 tmp(f"ordre_py_{lot}.hbj"), "--mask", "0x7f", *lot_args])
        same_msg = refusal(c_out) == refusal(p_out) and "antérieure à la précédente du même flux" in c_out
        step(f"ordre, {title} : refusé par C++ et Python, même motif", 0 if c_code and p_code and same_msg else 1)
    # flux entremêlés et égalité acceptés par les deux
    ss = [hbj.dataclasses_replace(s, stream=st, t_us=t)
          for s, (st, t) in zip(base, [(1, 100), (2, 50), (1, 100), (2, 50), (1, 101), (2, 51)])]
    csv_path = tmp("ordre_ok.csv")
    make_refdata.write_csv(csv_path, ss)
    code = run([args.exe, "--write", csv_path, tmp("ordre_ok.hbj"), "--mask", "0x7f", "--lot", "2"])
    code |= run([sys.executable, "-I", "-B", os.path.join(HERE, "hbj.py"), "write", csv_path, tmp("ordre_ok_py.hbj"),
                 "--mask", "0x7f", "--lot", "2"])
    step("ordre : égalité et flux entremêlés acceptés par C++ et Python", code)
    # les fichiers de référence valides passent « hbj.py check »
    bad = [n for n in ("ref_36", "ref_52", "ref_60", "ref_masque", "ref_tronque")
           if hbj.order_violations(hbj.read_hbj(ref(f"{n}.hbj"))[1])]
    step("fichiers de référence sans recul de t dans un flux (hbj.py check)", 1 if bad else 0)

    # 6. champ absent (G4) : bits fix et chan à 0, octets 7 et 3 -> absents pour Python aussi
    s7 = hbj.dataclasses_replace(src[0], fix=7, chan=3)
    p = tmp("absent.hbj")
    hbj.write_hbj(p, [s7], hbj.Header(mask=hbj.M_KNOWN, record_size=0))
    b = bytearray(open(p, "rb").read())
    b[12:16] = (hbj.M_KNOWN & ~(hbj.M_FIX | hbj.M_CHAN)).to_bytes(4, "little")
    open(p, "wb").write(b)
    got = hbj.read_hbj(p)[1][0]
    step("champ absent : fix et chan inconnus pour Python malgré les octets 7 et 3",
         0 if got.fix is None and got.chan is None and got.f_khz == s7.f_khz else 1)

    if fails:
        print(f"ÉCHEC : {fails} étape(s) ; fichiers gardés dans {args.dir}")
        return 1
    shutil.rmtree(args.dir, ignore_errors=True)
    print("lecture croisée C++ / Python réussie")
    return 0


if __name__ == "__main__":
    sys.exit(main())
