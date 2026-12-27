#!/usr/bin/env python3
# BathyView - table des ports secondaires de Nouvelle-Zélande (LINZ) pour src/core/NzSecondaryPorts.inc
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""CSV « Secondary ports » du New Zealand Nautical Almanac (LINZ, CC BY 4.0, une édition par an, de juillet à juin),
enregistré depuis la page « Tide predictions » de LINZ -> table C++.

Un port sans différence d'heure (pleine et basse mer), niveau moyen ou rapport de marnage est laissé de côté.

Usage : nz_secondary_ports.py NZNA_Secondary-ports-2026-27.csv 2026-27 src/core/NzSecondaryPorts.inc
"""
import csv
import re
import sys

PORTS = {"Auckland": "070", "Bluff": "072", "Gisborne": "078", "Lyttelton": "107", "Marsden Point": "079",
         "Napier": "097", "Nelson": "077", "Onehunga": "027", "Picton": "043", "Port Chalmers": "030",
         "Port Taranaki": "076", "Tauranga": "073", "Timaru": "034", "Wellington": "071", "Westport": "074"}


def minutes(s):
    m = re.fullmatch(r"([+-]?)(\d\d)([0-5]\d)", s)
    return None if not m else (-1 if m[1] == "-" else 1) * (int(m[2]) * 60 + int(m[3]))


def number(s):
    return float(s) if re.fullmatch(r"-?\d+(\.\d+)?", s) else None


def main():
    src, edition, dst = sys.argv[1:4]
    rows = [[c.strip() for c in r] for r in csv.reader(open(src, encoding="utf-8-sig"))]
    if rows[2][0:2] != ["No.", "Port"] or rows[2][14:16] != ["MSL", "Ratio"]:
        sys.exit("entête inattendu : format du CSV changé")
    out, left, std, seen = [], [], None, set()
    for r in rows[3:]:
        if len(r) > 6 and r[6] == "hhmm":  # port principal du groupe
            std = (PORTS[r[1]], number(r[14]))
        elif r[0]:
            v = (minutes(r[6]), minutes(r[8]), number(r[14]), number(r[15]))
            if None in v:
                left.append(r[1])
                continue
            if r[0] in seen or not (-3 * 60 <= v[0] <= 6 * 60 and 0.2 < v[3] < 3):
                sys.exit("ligne à vérifier : " + str(r))
            seen.add(r[0])
            lat, lon = -(int(r[2]) + int(r[3]) / 60), int(r[4]) + int(r[5].rstrip("W ")) / 60
            if r[5].endswith("W"):  # îles Chatham
                lon = -lon
            if not (-53 < lat < -28 and (165 < lon < 180 or -180 < lon < -175)):
                sys.exit("position à vérifier : " + str(r))
            out.append('{"%s", "%s", %.4f, %.4f, "%s", %d, %d, %.2f, %.2f, %.2f, %s},' % (
                r[0], r[1].replace("\u2019", "'").replace("\u2013", "-"), lon, lat, std[0], v[0], v[1], std[1], v[2], v[3],
                "true" if r[16] == "*" else "false"))
    with open(dst, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Généré par tools/nz_secondary_ports.py : ports secondaires, New Zealand Nautical Almanac %s\n"
                "// Source : Toitū Te Whenua Land Information New Zealand, CC BY 4.0\n"
                "// numéro, nom, lon, lat, port principal, pleine mer (min), basse mer (min), niveau moyen du port principal,\n"
                "// niveau moyen, rapport de marnage, données approximatives\n" % edition)
        f.write("\n".join(out) + "\n")
    print("%d ports écrits, %d incomplets laissés : %s" % (len(out), len(left), ", ".join(left)))


if __name__ == "__main__":
    main()
