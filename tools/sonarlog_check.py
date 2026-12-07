#!/usr/bin/env python3
# OpenBathy - outils : lecture croisée des journaux sonar .sl2 / .sl3 (SonarLog C++ contre sllib)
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
"""Compare, trame par trame, le lecteur SonarLog de libs/sonar (via « test_sonar --dump ») à sllib, le lecteur
Python installé avec HydroSim (celui de « hydrosim sonarlog »).

  sonarlog_check.py --exe <test_sonar> [--hydrosim <dossier HydroSim>] [--dir <dossier temporaire>] [journal…]

- Journaux donnés en argument (par exemple tests/libs/data/sonar/*.sl2, SIMULÉS) ;
- avec --hydrosim : journaux SIMULÉS écrits en plus par les encodeurs de HydroSim (importés, jamais modifiés) :
  .sl2 profil HDS (version 0), .sl2 profil Elite (version 1), .sl3, et une copie tronquée de chacun.

Lancer avec le Python de HydroSim (qui a sllib), par exemple :
  & D:\\Bathymetry\\Projets\\HydroSim\\.venv\\Scripts\\python.exe -I -B tools\\sonarlog_check.py `
      --exe build-x64\\bin\\Release\\test_sonar.exe --hydrosim D:\\Bathymetry\\Projets\\HydroSim tests\\libs\\data\\sonar\\simule_hds_pro.sl2
Lancé par ctest (essai « sonar_sllib ») quand l'environnement de HydroSim est trouvé.

Champs comparés : position, taille, voie, taille et empreinte des échantillons, n° de trame, limites, profondeur,
quille (SL2), vitesses, température, position Mercator et en degrés, route, altitude, cap, drapeaux, heure. Écarts
connus de sllib, contrôlés autrement :
- SL3 : sllib nomme « lower_limit » le champ +20 et « upper_limit » le champ +24 ; SonarLog suit l'ordre du SL2
  (+20 haute, +24 basse ; latéral combiné : −portée puis +portée, comme HydroSim) ;
- SL2 : sllib lit la fréquence à +50, les fichiers réels et HydroSim la mettent à +53 (doc memotech) : comparée à
  l'octet +53 lu ici ; date (+60) lue ici aussi (absente de sllib) ;
- trame coupée en fin de fichier : sllib la rend avec des échantillons incomplets, SonarLog la marque
  « tronquée » (même entête, pas d'échantillons).
"""

from __future__ import annotations

import argparse
import hashlib
import math
import os
import random
import shutil
import struct
import subprocess
import sys


def f32(text: str) -> float:
    """Valeur f32 exacte d'un nombre écrit à 9 chiffres par le C++."""
    return struct.unpack("<f", struct.pack("<f", float(text)))[0]


def same_f32(a: float, b: float) -> bool:
    if math.isnan(a) or math.isnan(b):
        return math.isnan(a) and math.isnan(b)
    return struct.pack("<f", a) == struct.pack("<f", b)


def dump(exe: str, path: str):
    out = subprocess.run([exe, "--dump", path], capture_output=True, check=False)
    text = out.stdout.decode("utf-8")
    head, frames, end = None, [], None
    for line in text.splitlines():
        p = line.split("\t")
        if p[0] == "journal":
            head = dict(format=int(p[1]), version=int(p[2]), block=int(p[3]), size=int(p[4]), start=int(p[5]))
        elif p[0] == "trame":
            names = ("pos size samples truncated channel chan index upper lower freq date depth keel gps_speed temp "
                     "east north water_speed cog alt heading flags time lat lon data_pos utc_us sha").split()
            frames.append(dict(zip(names, p[1:])))
        elif p[0] == "fin":
            end = p[1]
        elif p[0] == "erreur":
            raise SystemExit("{} : {}".format(path, p[1]))
    if head is None or end is None:
        raise SystemExit("{} : sortie de --dump incomplète (code {})".format(path, out.returncode))
    return head, frames, end


def read_sllib(path: str):
    import sllib  # noqa: PLC0415  (installé avec HydroSim)
    with open(path, "rb") as fh:
        r = sllib.Reader(fh, strict=True)
        hdr = r.header
        frames = []
        while True:
            try:
                fr = next(r)
            except StopIteration:
                break
            except Exception:  # entête coupé en fin de fichier
                break
            frames.append(fr)
    return hdr, frames


def compare(exe: str, path: str) -> int:
    head, mine, end = dump(exe, path)
    hdr, ref = read_sllib(path)
    raw = open(path, "rb").read()
    errors = []

    def err(i, what, a, b):
        if len(errors) < 20:
            errors.append("trame {} : {} {} (SonarLog) / {} (sllib)".format(i, what, a, b))

    if (head["format"], head["version"], head["block"]) != (hdr.format, hdr.version, hdr.framesize):
        errors.append("entête : {} / {}".format(head, hdr))
    if len(mine) != len(ref):
        errors.append("{} trames (SonarLog) / {} (sllib)".format(len(mine), len(ref)))
    sl3 = head["format"] == 3
    for i, (m, r) in enumerate(zip(mine, ref)):
        pos = int(m["pos"])
        ints = [("pos", pos, r.offset), ("taille", int(m["size"]), r.framesize), ("voie", int(m["channel"]), r.channel),
                ("échantillons", int(m["samples"]), r.packetsize & 0xFFFF), ("n° de trame", int(m["index"]), r.frame_index),
                ("Est", int(m["east"]), r.lon_enc), ("Nord", int(m["north"]), r.lat_enc), ("drapeaux", int(m["flags"]), r.flags),
                ("heure", int(m["time"]) & 0xFFFFFFFF, r.time1)]
        chan = r.channel if r.channel <= 5 else 255
        ints.append(("code de voie", int(m["chan"]), chan))
        if sl3:
            ints.append(("date", int(m["date"]), r.created_at))
            ints.append(("fréquence", int(m["freq"]), min(r.frequency, 255)))
        else:
            ints.append(("date", int(m["date"]), struct.unpack_from("<I", raw, pos + 60)[0]))
            ints.append(("fréquence", int(m["freq"]), raw[pos + 53]))
        for what, a, b in ints:
            if a != b:
                err(i, what, a, b)
        upper, lower = (r.lower_limit, r.upper_limit) if sl3 else (r.upper_limit, r.lower_limit)
        floats = [("limite haute", m["upper"], upper), ("limite basse", m["lower"], lower),
                  ("profondeur", m["depth"], r.water_depth), ("vitesse GPS", m["gps_speed"], r.gps_speed),
                  ("température", m["temp"], r.temperature), ("vitesse surface", m["water_speed"], r.water_speed),
                  ("route", m["cog"], r.course), ("altitude", m["alt"], r.altitude), ("cap", m["heading"], r.heading)]
        if not sl3:
            floats.append(("quille", m["keel"], r.keel_depth))
        for what, a, b in floats:
            if not same_f32(f32(a), b):
                err(i, what, a, b)
        for what, a, b in (("latitude", float(m["lat"]), r.latitude), ("longitude", float(m["lon"]), r.longitude)):
            if abs(a - b) > 1e-9:
                err(i, what, a, b)
        truncated = m["truncated"] == "1"
        whole = len(r.packet) == int(m["samples"])
        if truncated == whole:
            err(i, "trame coupée", truncated, not whole)
        elif not truncated:
            if hashlib.sha256(r.packet).hexdigest() != m["sha"]:
                err(i, "échantillons", m["sha"][:16], hashlib.sha256(r.packet).hexdigest()[:16])
    name = os.path.basename(path)
    chans = {}
    for m in mine:
        chans[int(m["channel"])] = chans.get(int(m["channel"]), 0) + 1
    if errors:
        print("ÉCHEC {} :".format(name))
        for e in errors:
            print("  " + e)
        return 1
    print("{} : {} trames identiques à sllib ({}), fin : {}".format(
        name, len(mine), ", ".join("voie {} : {}".format(k, v) for k, v in sorted(chans.items())), end))
    return 0


def generate(hydrosim: str, out_dir: str):
    """Journaux SIMULÉS écrits par les encodeurs de HydroSim (pings synthétiques), et leurs copies tronquées."""
    sys.path.insert(0, hydrosim)
    from hydrosim.encoders.sl2 import SonarSynth, auto_range_m, sidescan_bytes  # noqa: PLC0415
    from hydrosim.encoders.sonarlogs import Sl2Log, Sl3Log  # noqa: PLC0415
    rng = random.Random(2026)
    synth = SonarSynth(rng)
    paths = []
    for name, make, chans in (("simule_gen_hds.sl2", lambda fh: Sl2Log(fh, 3200), (0, 1, 2, 5)),
                              ("simule_gen_elite.sl2", lambda fh: Sl2Log(fh, 1970), (0, 2)),
                              ("simule_gen.sl3", lambda fh: Sl3Log(fh, 3200), (0, 1, 2, 5))):
        path = os.path.join(out_dir, name)
        with open(path, "wb") as fh:
            w = make(fh)
            for k in range(40):
                depth = 12.0 + 2.0 * math.sin(k / 7.0)
                meta = dict(time_ms=100 * k + 3, creation_unix=1795687200 + k // 10, depth_m=depth if k % 13 else None,
                            keel_m=0.4, lat=48.3801 + k * 1e-5, lon=-4.4923 + k * 2e-5, gps_speed_kn=6.0 + 0.01 * k,
                            track_rad=1.5 + 0.001 * k, heading_rad=1.52 if k % 2 else None, temp_c=13.9,
                            water_speed_kn=5.8, altitude_m=None if k % 3 else 41.0)
                for ch in chans:
                    if ch == 5:
                        bins = [0.4 + 0.3 * math.sin(j / 9.0) for j in range(700)]
                        data = sidescan_bytes(bins, bins, rng)
                        w.write_ping("sidescan_composite", 455, 0.0, 40.0, data, meta)
                    else:
                        lower = auto_range_m(depth)
                        fk = {0: 200, 1: 83, 2: 455}[ch]
                        data = synth.ping(512, 0.0, lower, depth, fk, 0.6, downscan=ch == 2)
                        w.write_ping({0: "primary", 1: "secondary", 2: "downscan"}[ch], fk, 0.0, lower, data, meta)
        paths.append(path)
        cut = path.replace(".sl", "_tronque.sl")
        data = open(path, "rb").read()
        open(cut, "wb").write(data[:-700])
        paths.append(cut)
    return paths


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True, help="essai test_sonar (mode --dump)")
    ap.add_argument("--hydrosim", help="dossier de HydroSim : journaux écrits en plus par ses encodeurs")
    ap.add_argument("--dir", help="dossier temporaire des journaux écrits (effacé si tout a réussi)")
    ap.add_argument("logs", nargs="*", help="journaux .sl2 / .sl3")
    a = ap.parse_args()
    try:
        import sllib  # noqa: F401, PLC0415
    except ImportError:
        print("sllib introuvable : lancer ce script avec le Python de HydroSim")
        return 2
    logs = list(a.logs)
    tmp = None
    if a.hydrosim:
        tmp = a.dir or os.path.join(os.path.abspath("."), "tmp_sonarlog_check")
        shutil.rmtree(tmp, ignore_errors=True)
        os.makedirs(tmp)
        logs += generate(a.hydrosim, tmp)
    if not logs:
        print("aucun journal à comparer")
        return 2
    bad = sum(compare(a.exe, p) for p in logs)
    if bad:
        print("{} journal(aux) différent(s) de sllib".format(bad))
        return 1
    if tmp:
        shutil.rmtree(tmp, ignore_errors=True)
    print("SonarLog = sllib sur {} journaux".format(len(logs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
