#!/usr/bin/env python3
# OpenBathy - outils : capture NMEA 0183 de référence pour les essais de HydroBridge (T04)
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
"""Fabrique tests/hydrobridge/data/hydrosim_nmea0183.tsv (données SIMULÉES) en faisant tourner HydroSim en mode
rapide sur le set tests/hydrobridge/data/set_t04.json. HydroSim n'est pas modifié : son moteur est appelé avec
des sorties en mémoire et sa fonction `monitor` reçoit chaque écriture.

  make_nmea_capture.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim            écrit la capture
  make_nmea_capture.py --hydrosim ... --check                                 vérifie la capture rangée
  make_nmea_capture.py --hydrosim ... --out FICHIER                           écrit ailleurs
  make_nmea_capture.py --hydrosim ... --set SET --session S --duree D --out F [--verite V]
                                     autre set (T08), session HydroSim figée, durée (s) ; V : vérité réduite

Lancer avec le Python de HydroSim (son environnement .venv).

Sorties passerelles NMEA 2000 (T09 : yd_raw, actisense_n2k_ascii, actisense_ngt1) : une ligne par écriture de
HydroSim (YD RAW : toutes les trames d'un message), colonnes somme et gnss_utc_ns à « - » ; octets binaires du NGT-1
relus dans la sortie en mémoire (le moniteur de HydroSim n'en donne que la lecture en clair).

Format (UTF-8, une ligne par écriture de HydroSim, champs séparés par une tabulation) :
  t_sim_s   sortie   somme   gnss_utc_ns   phrase
- t_sim_s : temps simulé en secondes (3 décimales) ;
- somme : 1 si la somme de contrôle est juste, 0 sinon ;
- gnss_utc_ns : heure UTC en ns lue dans ZDA, ou dans RMC de statut A, somme juste ; « - » sinon (lecture
  indépendante du code C++ de HydroBridge : vérification croisée) ;
- phrase : octets tels qu'émis, « \\r », « \\n », « \\t », « \\\\ » et « \\xHH » échappés.
Les lignes commençant par « # » sont des commentaires.

Vérité réduite (--verite, T08 : comparaison des corrections navire) : colonnes de truth_depth.csv de HydroSim
(spécification § 7 : empreinte de l'axe incliné du faisceau, fond sous la surface à cette empreinte, portée
minimale du cône, attitude et pilonnement vrais au temps de la mesure, pilonnement + vers le haut), une ligne par
ping, séparées par une tabulation, lignes « # » de commentaires.
"""

from __future__ import annotations

import argparse
import calendar
import os
import sys
import tempfile
from datetime import datetime, timezone

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "tests", "hydrobridge", "data")
SET = os.path.join(DATA, "set_t04.json")
OUT = os.path.join(DATA, "hydrosim_nmea0183.tsv")
DURATION_S = 240.0
SESSION = "t04ref00"  # session HydroSim figée ($PHBSIM) : capture reproductible


def escape(b: bytes) -> str:
    out = []
    for c in b:
        if c == 0x0D:
            out.append("\\r")
        elif c == 0x0A:
            out.append("\\n")
        elif c == 0x09:
            out.append("\\t")
        elif c == 0x5C:
            out.append("\\\\")
        elif 0x20 <= c < 0x7F:
            out.append(chr(c))
        else:
            out.append("\\x{:02X}".format(c))
    return "".join(out)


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
        return x == int(s[star + 1:], 16)
    except ValueError:
        return False


def hms_ns(f: str):
    if len(f) < 6 or not f[:6].isdigit():
        return None
    h, m = int(f[0:2]), int(f[2:4])
    sec = float(f[4:]) if len(f) > 6 else float(f[4:6])
    if h > 23 or m > 59 or sec >= 61:
        return None
    ip = int(f[4:6])
    frac = f[7:] if len(f) > 7 and f[6] == "." else ""
    ns = int((frac + "000000000")[:9]) if frac else 0
    return ((h * 60 + m) * 60 + ip) * 1000000000 + ns


def day_ns(y: int, mo: int, d: int):
    try:
        datetime(y, mo, d, tzinfo=timezone.utc)
    except ValueError:
        return None
    return calendar.timegm((y, mo, d, 0, 0, 0)) * 1000000000


def gnss_utc_ns(b: bytes):
    """Heure UTC (ns) d'une phrase ZDA, ou RMC de statut A, à somme juste ; None sinon."""
    if not checksum_ok(b):
        return None
    s = b.rstrip(b"\r\n").decode("ascii", "replace")
    body = s[1:s.rfind("*")]
    f = body.split(",")
    kind = f[0][-3:] if len(f[0]) == 5 else ""
    if kind == "ZDA" and len(f) >= 5:
        t = hms_ns(f[1])
        if t is None or not (f[2].isdigit() and f[3].isdigit() and f[4].isdigit() and len(f[4]) == 4):
            return None
        d = day_ns(int(f[4]), int(f[3]), int(f[2]))
        return None if d is None else d + t
    if kind == "RMC" and len(f) >= 10 and f[2] == "A":
        t = hms_ns(f[1])
        dt = f[9]
        if t is None or len(dt) != 6 or not dt.isdigit():
            return None
        yy = int(dt[4:6])
        y = 2000 + yy if yy < 80 else 1900 + yy  # 1980–2079
        d = day_ns(y, int(dt[2:4]), int(dt[0:2]))
        return None if d is None else d + t
    return None


# Vérité réduite (--verite, T08 : comparaison des corrections navire) : colonnes de truth_depth.csv de HydroSim
# (spécification § 7 : empreinte de l'axe incliné du faisceau, fond sous la surface à cette empreinte, portée
# minimale du cône, attitude et pilonnement vrais au temps de la mesure, pilonnement positif vers le haut), une ligne
# par ping, séparées par une tabulation ; lignes « # » : commentaires.
TRUTH_COLUMNS = ["t_sim", "transducer_lat", "transducer_lon", "transducer_down_m", "footprint_lat", "footprint_lon",
                 "range_min_m", "measured_m", "outlier", "seabed_below_surface_m", "roll_deg", "pitch_deg",
                 "heading_deg", "heave_m"]
# Vérité de navigation réduite (--verite-nav, T14c) : colonnes de truth_nav.csv de HydroSim (état du navire à son
# point de référence, cadence `truth_nav_rate_hz`)
NAV_COLUMNS = ["t_sim", "lat", "lon", "heading_deg", "cog_deg", "sog_mps", "roll_deg", "pitch_deg", "heave_m"]


def spec_version(hydrosim: str) -> str:
    """Version de la spécification de HydroSim (première ligne « … (v0.9.2) »)."""
    try:
        with open(os.path.join(hydrosim, "docs", "HydroSim-specification.md"), encoding="utf-8") as fh:
            first = fh.readline()
    except OSError:
        return "?"
    return first[first.rfind("(") + 1:first.rfind(")")] if "(" in first else "?"


def reduce_truth(run_dir: str, set_rel: str, session: str, version: str) -> str:
    import csv
    lines = ["# OpenBathy - vérité terrain de HydroSim réduite (données SIMULÉES), tools/make_nmea_capture.py",
             "# set {}, session HydroSim {}, HydroSim {} ; truth_depth.csv (spécification § 7)".format(
                 set_rel, session, version),
             "# " + "\t".join(TRUTH_COLUMNS)]
    path = os.path.join(run_dir, "truth_depth.csv")
    if not os.path.exists(path):
        return ""
    with open(path, encoding="utf-8", newline="") as fh:
        for row in csv.DictReader(fh):
            lines.append("\t".join(row.get(c, "") or "" for c in TRUTH_COLUMNS))
    return "\n".join(lines) + "\n"


LAST_FAULTS = [""]  # défauts injectés de la dernière capture (texte, --defauts)
LAST_NAV = [""]     # vérité de navigation réduite de la dernière capture (texte, --verite-nav, T14c)
LAST_LOGS = {}      # journaux sonar de la dernière capture : nom → octets (--journaux, T14c)
LAST_TARGETS = {}   # vérité de la dernière capture : truth_targets.csv, truth_sidescan.csv (T14d), truth_seabed.csv (T14f) → texte


def reduce_nav(run_dir: str, set_rel: str, session: str, version: str, first_ping=None) -> str:
    """truth_nav.csv de l'exécution réduit aux colonnes NAV_COLUMNS (T14c), précédé de l'heure vraie (t_sim, s) du
    premier ping de chaque journal sonar (« # premier_ping<TAB>fichier<TAB>t_sim »)."""
    import csv
    path = os.path.join(run_dir, "truth_nav.csv")
    if not os.path.exists(path):
        return ""
    lines = ["# OpenBathy - vérité de navigation de HydroSim réduite (données SIMULÉES), tools/make_nmea_capture.py",
             "# set {}, session HydroSim {}, HydroSim {} ; truth_nav.csv (point de référence du navire)".format(
                 set_rel, session, version)]
    for name in sorted(first_ping or {}):
        lines.append("# premier_ping\t{}\t{:.6f}".format(name, first_ping[name]))
    lines.append("# " + "\t".join(NAV_COLUMNS))
    with open(path, encoding="utf-8", newline="") as fh:
        for row in csv.DictReader(fh):
            lines.append("\t".join(row.get(c, "") or "" for c in NAV_COLUMNS))
    return "\n".join(lines) + "\n"


def reduce_faults(run_dir: str, set_rel: str, session: str, version: str) -> str:
    """faults.csv de l'exécution (début et fin de chaque défaut injecté), colonnes telles quelles (T11)."""
    import csv
    path = os.path.join(run_dir, "faults.csv")
    if not os.path.exists(path):
        return ""
    with open(path, encoding="utf-8", newline="") as fh:
        rd = list(csv.reader(fh))
    if not rd:
        return ""
    lines = ["# OpenBathy - défauts injectés par HydroSim (données SIMULÉES), tools/make_nmea_capture.py",
             "# set {}, session HydroSim {}, HydroSim {} ; faults.csv (spécification § 5 quater)".format(
                 set_rel, session, version),
             "# " + "\t".join(rd[0])]
    lines += ["\t".join(r) for r in rd[1:]]
    return "\n".join(lines) + "\n"


def capture(hydrosim: str, set_path: str = SET, session: str = SESSION, duration: float = DURATION_S):
    """Capture (texte) et vérité réduite (texte) ; défauts injectés dans LAST_FAULTS[0]."""
    sys.path.insert(0, hydrosim)
    from hydrosim.engine import Engine  # noqa: E402
    from hydrosim.setfile import load  # noqa: E402

    data = load(set_path)
    rows = []
    gateways = {o["id"] for o in data.get("outputs", []) if o.get("network")}
    holder = []

    def monitor(t, out_id, b):
        out = holder[0].outputs[out_id] if holder else None
        if out is not None and getattr(out.formatter, "binary", False):
            b = out.transport.chunks[-1]  # octets écrits (le moniteur reçoit la lecture en clair)
        rows.append((t, out_id, bytes(b)))

    set_rel = os.path.relpath(set_path, ROOT).replace(os.sep, "/")
    version = spec_version(hydrosim)
    with tempfile.TemporaryDirectory() as tmp:
        start = datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc)
        eng = Engine(data, out_dir=tmp, start_utc=start, monitor=monitor)
        holder.append(eng)
        eng.session = session
        eng.run(duration_s=duration, fast=True)
        truth = reduce_truth(eng.run_dir, set_rel, session, version)  # avant la suppression du dossier
        LAST_FAULTS[0] = reduce_faults(eng.run_dir, set_rel, session, version)
        # heure vraie du premier ping de chaque journal : la date du journal est tronquée à la seconde et son heure
        # relative part du premier ping (phase tirée au hasard par HydroSim) ; seule vérité de l'heure des pings
        first = {}
        for rec in getattr(eng, "recorders", []):
            if rec.t0_unix is not None:
                first[os.path.basename(rec.transport.path)] = rec.t0_unix - eng.world.unix(0.0)
        LAST_NAV[0] = reduce_nav(eng.run_dir, set_rel, session, version, first)
        LAST_LOGS.clear()
        for name in sorted(os.listdir(eng.run_dir)):  # journaux sonar écrits par les sorties « file » (T14c)
            if name.lower().endswith((".sl2", ".sl3")):
                with open(os.path.join(eng.run_dir, name), "rb") as fh:
                    LAST_LOGS[name] = fh.read()
        LAST_TARGETS.clear()
        # cibles du sonar latéral (HydroSim 0.9.3, T14d) ; nature du fond sous chaque ping (HydroSim 0.9.4, T14f)
        for name in ("truth_targets.csv", "truth_sidescan.csv", "truth_seabed.csv"):
            path = os.path.join(eng.run_dir, name)
            if os.path.exists(path):
                with open(path, encoding="utf-8", newline="") as fh:
                    LAST_TARGETS[name] = fh.read()

    title = "NMEA 0183 et NMEA 2000" if gateways else "NMEA 0183"
    lines = ["# OpenBathy - capture {} de HydroSim (données SIMULÉES), tools/make_nmea_capture.py".format(title),
             "# set {}, {:.0f} s, session HydroSim {}".format(set_rel, duration, session)]
    if os.path.abspath(set_path) != os.path.abspath(SET):  # capture de T04 : entête inchangé (--check)
        lines.append("# HydroSim {}".format(version))
    lines.append("# t_sim_s\tsortie\tsomme\tgnss_utc_ns\tphrase")
    for t, out_id, b in rows:
        if out_id in gateways:
            lines.append("{:.3f}	{}	-	-	{}".format(t, out_id, escape(b)))
            continue
        g = gnss_utc_ns(b)
        lines.append("{:.3f}\t{}\t{}\t{}\t{}".format(t, out_id, 1 if checksum_ok(b) else 0,
                                                      "-" if g is None else g, escape(b)))
    return "\n".join(lines) + "\n", truth


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--check", action="store_true", help="vérifie que la capture rangée est reproduite")
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--set", default=SET, help="set HydroSim (défaut : set de T04)")
    ap.add_argument("--session", default=SESSION, help="session HydroSim figée ($PHBSIM)")
    ap.add_argument("--duree", type=float, default=DURATION_S, help="durée simulée (s)")
    ap.add_argument("--verite", default=None, help="vérité réduite (truth_depth.csv) écrite ou vérifiée")
    ap.add_argument("--defauts", default=None, help="défauts injectés (faults.csv) écrits ou vérifiés (T11)")
    ap.add_argument("--verite-nav", default=None,
                    help="vérité de navigation réduite (truth_nav.csv) écrite ou vérifiée (T14c)")
    ap.add_argument("--journaux", default=None,
                    help="dossier des journaux sonar (.sl2, .sl3) écrits ou vérifiés, préfixés « simule_ » (T14c)")
    a = ap.parse_args()
    text, truth = capture(os.path.abspath(a.hydrosim), os.path.abspath(a.set), a.session, a.duree)
    faults = LAST_FAULTS[0]
    if a.check:
        with open(a.out, "r", encoding="utf-8", newline="") as fh:
            same = fh.read() == text
        print("capture identique" if same else "capture DIFFÉRENTE : " + a.out)
        if a.verite:
            with open(a.verite, "r", encoding="utf-8", newline="") as fh:
                same_t = fh.read() == truth
            print("vérité identique" if same_t else "vérité DIFFÉRENTE : " + a.verite)
            same = same and same_t
        if a.defauts:
            with open(a.defauts, "r", encoding="utf-8", newline="") as fh:
                same_f = fh.read() == faults
            print("défauts identiques" if same_f else "défauts DIFFÉRENTS : " + a.defauts)
            same = same and same_f
        if a.verite_nav:
            with open(a.verite_nav, "r", encoding="utf-8", newline="") as fh:
                same_n = fh.read() == LAST_NAV[0]
            print("vérité de navigation identique" if same_n else "vérité de navigation DIFFÉRENTE : " + a.verite_nav)
            same = same and same_n
        if a.journaux:
            for name, data in LAST_LOGS.items():
                path = os.path.join(a.journaux, "simule_" + name)
                try:
                    with open(path, "rb") as fh:
                        same_l = fh.read() == data
                except OSError:
                    same_l = False
                print("journal identique : " + name if same_l else "journal DIFFÉRENT : " + path)
                same = same and same_l
        return 0 if same else 1
    with open(a.out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)
    if a.verite:
        with open(a.verite, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(truth)
    if a.defauts:
        with open(a.defauts, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(faults)
    if a.verite_nav:
        with open(a.verite_nav, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(LAST_NAV[0])
    if a.journaux:
        os.makedirs(a.journaux, exist_ok=True)
        for name, data in LAST_LOGS.items():
            with open(os.path.join(a.journaux, "simule_" + name), "wb") as fh:
                fh.write(data)
            print("{} : {} octets".format(os.path.join(a.journaux, "simule_" + name), len(data)))
    n = text.count("\n") - 3
    print("{} : {} phrases".format(a.out, n))
    return 0


if __name__ == "__main__":
    sys.exit(main())
