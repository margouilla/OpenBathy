#!/usr/bin/env python3
# OpenBathy - outils : flux d'essai du protocole Ping (T19c), écrits par HydroSim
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
"""Flux SIMULÉS du protocole Ping (Ping 1D et Omniscan 450 SS) de l'essai T19c, écrits par HydroSim (0.9.5 ou plus),
qui n'est pas modifié (son moteur et son encodeur sont importés ; son set est lu, copié et réduit en mémoire).

Exécution réduite du set sets/essai_ping_cibles.json (HS-1) : mêmes appareils, réglages, trajectoire et graine,
DURATION secondes ; les sorties réseau (UDP 9090, TCP 51200, NMEA UDP 10110) sont remplacées par des fichiers (rien
ne part sur le réseau) : les octets émis sont ceux qu'auraient reçus les connexions.

Écrit dans tests/libs/data/sonar :
  simule_ping1d_t19c.bin       octets émis par le Ping 1D (ascii_text, protocol_version, device_information, puis
                               distance 1212 et profile 1300 à 10 pings/s)
  simule_omniscan450_t19c.bin  octets émis par l'Omniscan 450 SS (ascii_text, protocol_version, puis os_ping_params
                               2197 et os_mono_profile 2198 bâbord / tribord à 5 pings/s)
  hydrosim_ping_t19c.tsv       une ligne par trame : appareil, n°, position, taille, identifiant, source,
                               destination, somme juste, champs relus par l'encodeur de HydroSim (decode_payload)
                               et vérité (truth_depth.csv : measured_m du ping ; heure simulée du ping)
  set_t19c.json                copie réduite du set

  make_t19c_data.py --hydrosim D:\\Bathymetry\\Projets\\HydroSim              écrit les données
  make_t19c_data.py --hydrosim ... --check [--exe test_sonar_ping]          refait les données et les compare aux
                                                                           données rangées ; avec --exe, les fait
                                                                           aussi relire par le décodeur d'OpenBathy

Lancer avec le Python de HydroSim (son environnement .venv).
"""

from __future__ import annotations

import argparse
import csv
import json
import os
import struct
import subprocess
import sys
import tempfile
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DATA = os.path.join(ROOT, "tests", "libs", "data", "sonar")
SESSION = "T19C"
DURATION = 12.0
FILES = {"ping1d_udp": "ping1d.bin", "omniscan_tcp": "omniscan450.bin"}
NAMES = {"ping1d.bin": "simule_ping1d_t19c.bin", "omniscan450.bin": "simule_omniscan450_t19c.bin"}
DEVICE = {"ping1d.bin": "ping1d", "omniscan450.bin": "omniscan450"}


def fnv(data: bytes) -> int:
    """FNV-1a 32 bits (empreinte des points d'un profil, recalculée par l'essai C++)."""
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def g9(x: float) -> str:
    return "{:.9g}".format(x)


def reduced_set(hydrosim: str) -> dict:
    with open(os.path.join(hydrosim, "sets", "essai_ping_cibles.json"), encoding="utf-8") as fh:
        d = json.load(fh)
    d["name"] = "Essai T19c"
    d["description"] = (
        "OpenBathy T19c (protocole Ping) : copie réduite du set essai_ping_cibles.json de HydroSim (HS-1), {:.0f} s ; "
        "sorties réseau remplacées par des fichiers (tools/make_t19c_data.py). Données SIMULÉES.".format(DURATION))
    for o in d["outputs"]:
        o.pop("record_file", None)
        name = FILES.get(o["id"], o["id"] + ".txt")
        o["transport"] = {"type": "file", "path": name}
    return d


def describe(pp, dev: str, buf: bytes, truth: list) -> list:
    """Lignes du TSV : trames du flux relues par l'encodeur de HydroSim, avec la vérité."""
    rows = []
    off = 0
    k = 0
    depth = [r for r in truth if r["device"] == "ping1d"]
    while off < len(buf):
        if buf[off:off + 2] != b"BR":
            raise SystemExit("flux {} : trame attendue à l'octet {}".format(dev, off))
        ln, mid, src, dst = struct.unpack_from("<HHBB", buf, off + 2)
        end = off + pp.HEADER_SIZE + ln
        size = end + pp.CHECKSUM_SIZE - off
        ok = struct.unpack_from("<H", buf, end)[0] == pp.checksum(buf[off:end])
        pl = buf[off + pp.HEADER_SIZE:end]
        f = []
        dec = pp.decode_payload(mid, pl)
        if mid == pp.ASCII_TEXT:
            f.append("text=" + pl.decode("ascii").replace("\t", " "))
        elif mid == pp.PROTOCOL_VERSION:
            f.append("version={}.{}.{}".format(*struct.unpack_from("<BBB", pl)))
        elif mid == pp.DEVICE_INFORMATION:
            f.append("device={},{},{},{},{}".format(*struct.unpack_from("<BBBBB", pl)))
        elif mid in (pp.DISTANCE, pp.PROFILE):
            for key in ("distance", "confidence", "transmit_duration", "ping_number", "scan_start", "scan_length",
                        "gain_setting"):
                f.append("{}={}".format(key, dec[key]))
            if mid == pp.PROFILE:
                f.append("points={}".format(len(dec["profile_data"])))
                f.append("fnv={}".format(fnv(dec["profile_data"])))
            t = depth[dec["ping_number"]]
            f.append("measured_m=" + (t["measured_m"] or "nan"))
            f.append("t_sim=" + t["t_sim"])
        elif mid == pp.OS_PING_PARAMS:
            for key in ("start_mm", "length_mm", "msec_per_ping"):
                f.append("{}={}".format(key, dec[key]))
            for key in ("reserved_1", "reserved_2", "pulse_len_percent", "filter_duration_percent"):
                f.append("{}={}".format(key, g9(dec[key])))
            for key in ("gain_index", "num_results", "enable"):
                f.append("{}={}".format(key, dec[key]))
        elif mid == pp.OS_MONO_PROFILE:
            for key in ("ping_number", "start_mm", "length_mm", "timestamp_ms", "ping_hz", "gain_index",
                        "num_results", "sos_dmps", "channel_number"):
                f.append("{}={}".format(key, dec[key]))
            for key in ("pulse_duration_sec", "analog_gain", "max_pwr_db", "min_pwr_db", "transducer_heading_deg",
                        "vehicle_heading_deg"):
                f.append("{}={}".format(key, g9(dec[key])))
            pw = dec["pwr_results"]
            f.append("points={}".format(len(pw)))
            f.append("fnv={}".format(fnv(struct.pack("<{}H".format(len(pw)), *pw))))
            f.append("t_sim={:.3f}".format(dec["timestamp_ms"] / 1000.0))
        rows.append("\t".join([dev, str(k), str(off), str(size), str(mid), str(src), str(dst), "1" if ok else "0",
                               ";".join(f)]))
        off += size
        k += 1
    return rows


def run_set(hydrosim: str) -> dict:
    sys.path.insert(0, hydrosim)
    from hydrosim.encoders import ping as pp  # noqa: PLC0415
    from hydrosim.engine import Engine  # noqa: PLC0415
    from hydrosim.setfile import load  # noqa: PLC0415
    d = reduced_set(hydrosim)
    set_text = json.dumps(d, ensure_ascii=False, indent=2) + "\n"
    files = {}
    with tempfile.TemporaryDirectory() as tmp:
        set_path = os.path.join(tmp, "set_t19c.json")
        with open(set_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(set_text)
        data = load(set_path)
        start = datetime(2026, 11, 26, 10, 0, 0, tzinfo=timezone.utc)
        eng = Engine(data, out_dir=os.path.join(tmp, "out"), start_utc=start)
        eng.session = SESSION
        eng.run(duration_s=DURATION, fast=True)
        run = eng.run_dir
        with open(os.path.join(run, "truth_depth.csv"), encoding="utf-8", newline="") as fh:
            truth = list(csv.DictReader(fh))
        rows = ["# OpenBathy - trames des flux du protocole Ping de T19c relues par l'encodeur de HydroSim "
                "(hydrosim/encoders/ping.py, decode_payload) et vérité (truth_depth.csv) ; données SIMULÉES, "
                "tools/make_t19c_data.py, set set_t19c.json",
                "# appareil\tn°\tposition\ttaille\tidentifiant\tsource\tdestination\tsomme_juste\tchamps"]
        for src in ("ping1d.bin", "omniscan450.bin"):
            with open(os.path.join(run, src), "rb") as fh:
                buf = fh.read()
            files[NAMES[src]] = buf
            rows += describe(pp, DEVICE[src], buf, truth)
    files["hydrosim_ping_t19c.tsv"] = ("\n".join(rows) + "\n").encode("utf-8")
    files["set_t19c.json"] = set_text.encode("utf-8")
    return files


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hydrosim", required=True, help="dossier de HydroSim")
    ap.add_argument("--check", action="store_true", help="vérifie que les données rangées sont reproduites")
    ap.add_argument("--exe", help="test_sonar_ping : relit aussi les flux refaits avec le décodeur d'OpenBathy")
    ap.add_argument("--dir", help="dossier de travail de --exe (sinon dossier temporaire)")
    a = ap.parse_args()
    files = run_set(os.path.abspath(a.hydrosim))
    same = True
    for name, data in sorted(files.items()):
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
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as fh:
                fh.write(data)
            print("{} : {} octets".format(path, len(data)))
    if a.exe:
        work = a.dir or tempfile.mkdtemp(prefix="t19c_")
        os.makedirs(work, exist_ok=True)
        for name, data in files.items():
            with open(os.path.join(work, name), "wb") as fh:
                fh.write(data)
        tsv = os.path.join(work, "hydrosim_ping_t19c.tsv")
        for name in ("simule_ping1d_t19c.bin", "simule_omniscan450_t19c.bin"):
            r = subprocess.run([os.path.abspath(a.exe), "--compare", os.path.join(work, name), tsv], check=False)
            print(("relu par OpenBathy, identique à HydroSim : " if r.returncode == 0 else "ÉCART avec HydroSim : ")
                  + name)
            same = same and r.returncode == 0
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
