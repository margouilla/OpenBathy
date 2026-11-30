#!/usr/bin/env python3
# OpenBathy - outils : sondes attendues de la recette « direct » pour la capture HydroSim (essai hydrobridge_ws)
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
"""Calcule, indépendamment du code C++ de HydroBridge, les sondes que la recette « direct » doit produire à partir
de tests/hydrobridge/data/hydrosim_nmea0183.tsv (données SIMULÉES), et les écrit dans
tests/hydrobridge/data/hydrosim_c2_attendu.tsv. Règles (contrat C2 § 2 bis, § 3 ; conception § 13 B.9 ;
A-VALIDER Q16) :
- sondeur sonde0183 : chemin DPT (présent dès la première seconde) ; DBT laissé au brut ;
- z = profondeur sous le transducteur + décalage DPT s'il est positif (sinon sous le transducteur, « douteux ») ;
- position : interpolation linéaire, au temps de réception, entre les deux positions GNSS qui encadrent la sonde
  (RMC et GGA de la même heure fusionnées : position de la première, qualité de GGA) ; positions espacées de plus
  de 3 s : la plus proche, « douteux » ; après la dernière position : dernière position, « douteux » ;
- état : fix 0 ou 7 rejeté ; 6 (estime) douteux pendant 10 s depuis le début de l'estime puis rejeté ; statut RMC V
  au moins douteux ; la sonde prend l'état le plus mauvais des deux positions ; fix rapporté : celui de la plus
  mauvaise (la première à égalité).
Les temps sont ceux de la capture (secondes simulées) ; l'essai les compare à l'échelle du rejeu accéléré.

  c2_expected.py            écrit le fichier attendu
  c2_expected.py --check    vérifie que le fichier rangé est reproduit (essai ctest hydrobridge_c2_attendu)
  c2_expected.py --capture recu.tsv --compare sondes.tsv
                            essai croisé (hydrobridge_ws_croise) : sondes recalculées à partir des phrases telles que
                            HydroBridge les a reçues (heures de réception relues dans son brut) et comparées exactement
                            à celles qu'il a envoyées (même temps à 1 ms simulée, même position à 1e-7 °, même z, même
                            état, même fix)

Format (UTF-8, tabulations) : t_sim_s  z_m  lat  lon  q  fix  v ; lignes « # » : commentaires (dont les compteurs).
v : vitesse de l'interpolation (degrés par seconde simulée, plus grande des deux composantes ; 0 sans
interpolation) : l'essai en tire sa tolérance de position (écart de temps de réception du rejeu).
"""

from __future__ import annotations

import argparse
import bisect
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "tests", "hydrobridge", "data")
CAPTURE = os.path.join(DATA, "hydrosim_nmea0183.tsv")
OUT = os.path.join(DATA, "hydrosim_c2_attendu.tsv")
MAX_GAP = 3.0
DR_MAX = 10.0


def unescape(s: str) -> bytes:
    out = bytearray()
    i = 0
    while i < len(s):
        c = s[i]
        if c != "\\":
            out += c.encode("utf-8")
            i += 1
            continue
        n = s[i + 1]
        if n == "r":
            out.append(13)
        elif n == "n":
            out.append(10)
        elif n == "t":
            out.append(9)
        elif n == "\\":
            out.append(92)
        elif n == "x":
            out.append(int(s[i + 2:i + 4], 16))
            i += 2
        i += 2
    return bytes(out)


def checksum_ok(b: bytes) -> bool:
    s = b.rstrip(b"\r\n")
    if len(s) < 4 or s[:1] not in (b"$", b"!"):
        return False
    star = s.rfind(b"*")
    if star < 1 or len(s) - star != 3:
        return False
    x = 0
    for c in s[1:star]:
        x ^= c
    try:
        return x == int(s[star + 1:].decode("ascii"), 16)
    except ValueError:
        return False


def fields(b: bytes):
    s = b.rstrip(b"\r\n").decode("ascii")
    body = s[1:s.rfind("*")]
    parts = body.split(",")
    return parts[0], parts[1:]


def angle(v: str, h: str, dd: int):
    if len(v) < dd + 2 or not v[:dd].isdigit():
        return None
    try:
        m = float(v[dd:])
    except ValueError:
        return None
    if not 0 <= m < 60:
        return None
    a = int(v[:dd]) + m / 60.0
    if h in ("S", "W"):
        return -a
    if h in ("N", "E"):
        return a
    return None


MODE = {"N": 0, "A": 1, "D": 2, "P": 3, "R": 4, "F": 5, "E": 6, "M": 7, "S": 8}


def load(path=CAPTURE):
    rows = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            c = line.rstrip("\n").split("\t", 4)
            rows.append((float(c[0]), c[1], unescape(c[4])))
    return rows


def compute(rows):
    fixes = []  # dicts : t, tod, lat, lon, fix, gga, rmcV, dr
    dr_start = None
    soundings = []
    dbt_ok = 0
    for t, out, b in rows:
        if not checksum_ok(b):
            continue
        addr, f = fields(b)
        kind = addr[2:]
        if out == "gnss0183" and kind in ("RMC", "GGA"):
            if kind == "RMC":
                lat, lon = angle(f[2], f[3], 2), angle(f[4], f[5], 3)
            else:
                lat, lon = angle(f[1], f[2], 2), angle(f[3], f[4], 3)
            if lat is None or lon is None:
                continue
            tod = f[0]
            if fixes and fixes[-1]["tod"] == tod:
                fx = fixes[-1]
            else:
                fx = {"t": t, "tod": tod, "lat": lat, "lon": lon, "fix": 0, "gga": False, "rmcV": False}
                fixes.append(fx)
            if kind == "GGA":
                fx["fix"] = int(f[5])
                fx["gga"] = True
            else:
                mode = MODE.get(f[11], -1) if len(f) > 11 else -1
                if not fx["gga"]:
                    fx["fix"] = mode if mode >= 0 else (1 if f[1] == "A" else 0)
                fx["rmcV"] = f[1] != "A"
            if fx["fix"] == 6:
                if dr_start is None:
                    dr_start = fx["t"]
            else:
                dr_start = None
            fx["dr"] = dr_start if fx["fix"] == 6 else None
        elif out == "sonde0183" and kind == "DPT":
            d = float(f[0])
            off = float(f[1]) if len(f) > 1 and f[1] else None
            if off is not None and off > 0:
                soundings.append((t, d + off, False))
            else:
                soundings.append((t, d, True))
        elif out == "sonde0183" and kind == "DBT":
            dbt_ok += 1

    def state(fx, t):
        st = 0
        if fx["fix"] in (0, 7):
            st = 2
        elif fx["fix"] == 6:
            st = 2 if t - fx["dr"] > DR_MAX else 1
        if fx["rmcV"]:
            st = max(st, 1)
        return st

    times = [x["t"] for x in fixes]
    res = []
    for t, z, doubtful in soundings:
        i = bisect.bisect_left(times, t)
        f2 = fixes[i] if i < len(fixes) else None
        f1 = fixes[i - 1] if i > 0 else None
        if f2 is not None and f2["t"] == t:
            f1 = f2
        w = 0.0
        v = 0.0
        if f1 and f2:
            if f2["t"] - f1["t"] <= MAX_GAP:
                a, b = f1, f2
                w = 0.0 if f2["t"] == f1["t"] else (t - f1["t"]) / (f2["t"] - f1["t"])
                if f2["t"] > f1["t"]:
                    v = max(abs(f2["lat"] - f1["lat"]), abs(f2["lon"] - f1["lon"])) / (f2["t"] - f1["t"])
            else:
                a = b = f1 if t - f1["t"] <= f2["t"] - t else f2
                doubtful = True
        elif f1:
            if t - f1["t"] > MAX_GAP:
                continue
            a = b = f1
            doubtful = True
        else:
            if f2["t"] - t > MAX_GAP:
                continue
            a = b = f2
            doubtful = True
        lat = a["lat"] + w * (b["lat"] - a["lat"])
        lon = a["lon"] + w * (b["lon"] - a["lon"])
        sa, sb = state(a, t), state(b, t)
        st = max(sa, sb)
        worst = b if sb > sa else a
        if doubtful:
            st = max(st, 1)
        res.append((t, z, lat, lon, st, worst["fix"], v))
    return res, dbt_ok, dr_starts(fixes)


def dr_starts(fixes):
    out = []
    prev = None
    for fx in fixes:
        if fx["fix"] == 6 and prev != 6:
            out.append(fx["t"])
        prev = fx["fix"]
    return out


def text(res, dbt_ok, drs) -> str:
    lines = [
        "# OpenBathy - sondes attendues de la recette « direct » (données SIMULÉES), tools/c2_expected.py",
        "# capture tests/hydrobridge/data/hydrosim_nmea0183.tsv ; flux DPT du sondeur sonde0183",
        "# dbt_ok\t%d" % dbt_ok,
        "# dr_start_s\t%s" % ",".join("%.3f" % x for x in drs),
        "# dr_max_s\t%.3f" % DR_MAX,
        "# t_sim_s\tz_m\tlat\tlon\tq\tfix\tv",
    ]
    for t, z, lat, lon, st, fx, v in res:
        lines.append("%.3f\t%.3f\t%.9f\t%.9f\t%d\t%d\t%.9f" % (t, z, lat, lon, st, fx, v))
    return "\n".join(lines) + "\n"


def compare(res, path) -> int:
    got = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            c = line.rstrip("\n").split("\t")
            got.append((float(c[0]), float(c[1]), float(c[2]), float(c[3]), int(c[4]), int(c[5])))
    got.sort()
    bad = 0
    if len(got) != len(res):
        print("nombre de sondes : %d reçues, %d attendues" % (len(got), len(res)))
        bad += 1
    for i, (g, e) in enumerate(zip(got, res)):
        t, z, lat, lon, q, fx = g
        et, ez, elat, elon, eq, efx, _ = e
        if abs(t - et) > 1e-3 or abs(z - ez) > 1e-3 or abs(lat - elat) > 1e-7 or abs(lon - elon) > 1e-7 or \
                q != eq or fx != efx:
            if bad < 20:
                print("sonde %d : t %.4f / %.4f  z %.3f / %.3f  lat %.8f / %.8f  lon %.8f / %.8f  état %d / %d  "
                      "fix %d / %d" % (i, t, et, z, ez, lat, elat, lon, elon, q, eq, fx, efx))
            bad += 1
    print("essai croisé : %d sondes comparées aux heures de réception réelles, %s" %
          (len(got), "identiques" if not bad else "%d écart(s)" % bad))
    return 0 if not bad else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--capture", default=CAPTURE)
    ap.add_argument("--compare", default=None)
    a = ap.parse_args()
    res, dbt_ok, drs = compute(load(a.capture))
    if a.compare:
        return compare(res, a.compare)
    t = text(res, dbt_ok, drs)
    if a.check:
        with open(a.out, encoding="utf-8", newline="") as f:
            same = f.read() == t
        print("%s : %d sondes, %s" % (os.path.basename(a.out), len(res), "reproduit" if same else "DIFFÉRENT"))
        return 0 if same else 1
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(t)
    print("%s : %d sondes écrites" % (a.out, len(res)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
