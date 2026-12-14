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
Python installé avec HydroSim (celui de « hydrosim sonarlog ») ; T19f : journaux Humminbird (.DAT) et Garmin (.RSD)
comparés champ par champ aux lecteurs de HydroSim (read_humminbird, read_rsd ; encoders/sonarlogs.py) ; T19g : journaux
XTF et EdgeTech JSF comparés champ par champ à read_xtf et read_jsf (encoders/sidescanlogs.py, HydroSim 0.9.6 ou plus).

  sonarlog_check.py --exe <test_sonar> [--hydrosim <dossier HydroSim>] [--dir <dossier temporaire>] [journal…]

- Journaux donnés en argument (par exemple tests/libs/data/sonar/*.sl2, SIMULÉS) ;
- avec --hydrosim : journaux SIMULÉS écrits en plus par les encodeurs de HydroSim (importés, jamais modifiés) :
  .sl2 profil HDS (version 0), .sl2 profil Elite (version 1), .sl3, et une copie tronquée de chacun ; T19f :
  Humminbird 9xx, Helix, Solix, Onix et Garmin .RSD (tools/make_t19f_data.py, write_gen) ; T19g : un XTF et un JSF
  de pings synthétiques (champs facultatifs absents un ping sur trois, bords différents), si HydroSim a les écrivains
  XTF et JSF (HS-2).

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
XTF et JSF (T19g) : échantillons de 16 bits ramenés à 8 bits par SonarLog (16·log2 A − 16 N + référence, bornés à
1..255) ; niveaux et référence (99,5e centile des 200 premiers enregistrements latéraux à 240) recalculés ici, référence
comparée à la ligne « niveaux » de --dump. Écart connu (A-VALIDER Q63) : SonarLog lit le bord bâbord XTF du large vers
le nadir, HydroSim l'écrit du nadir vers le large ; l'empreinte est comparée dans l'ordre de SonarLog et l'écart affiché.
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
            head = dict(format=int(p[1]), version=int(p[2]), block=int(p[3]), size=int(p[4]), start=int(p[5]),
                        kind=p[6] if len(p) > 6 else "", variant=p[7] if len(p) > 7 else "", files=[], notes=[])
        elif p[0] == "fichier":
            head["files"].append(p[2])
        elif p[0] == "trame":
            names = ("pos size samples truncated channel chan index upper lower freq date depth keel gps_speed temp "
                     "east north water_speed cog alt heading flags time lat lon data_pos utc_us sha pos_code freq_hz "
                     "file split side0 side1 freq_khz depth_m").split()
            frames.append(dict(zip(names, p[1:])))
        elif p[0] == "fin":
            end = p[1]
            if head is not None:
                head["end_detail"] = p[2] if len(p) > 2 else ""
        elif p[0] == "note" and head is not None:
            head["notes"].append(p[1])
        elif p[0] == "niveaux" and head is not None:
            head["level_ref"] = int(p[1])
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


def _close(a: float, b: float, tol: float) -> bool:
    if math.isnan(a) or math.isnan(b):
        return math.isnan(a) and math.isnan(b)
    return abs(a - b) <= tol


# faisceau Humminbird -> voie (SonarLog : numéros Lowrance) ; voie Garmin selon le faisceau (2D : fréquence)
HUM_CHANNEL = {0: 1, 1: 0, 2: 5, 3: 5, 4: 2}


def compare_humminbird(exe: str, path: str, hydrosim: str) -> int:
    """SonarLog (C++) contre read_humminbird de HydroSim : DAT, puis chaque ping de chaque .SON."""
    sys.path.insert(0, hydrosim)
    from hydrosim.encoders.sonarlogs import read_humminbird  # noqa: PLC0415
    head, mine, end = dump(exe, path)
    info, ref = read_humminbird(path)
    errors = []

    def err(what, a, b):
        if len(errors) < 20:
            errors.append("{} : {} (SonarLog) / {} (HydroSim)".format(what, a, b))

    if head["kind"] != "Humminbird":
        err("format", head["kind"], "Humminbird")
    if head["start"] != (info.get("unix") or 0):
        err("date de départ", head["start"], info.get("unix"))
    names = head["files"]
    if sorted(n[:-4] for n in names) != sorted(ref):
        err("fichiers .SON", names, sorted(ref))
    by_file = {}   # n° de fichier -> trames simples, dans l'ordre
    sides = []
    for m in mine:
        if m["split"] == "1":
            sides.append(m)
        else:
            by_file.setdefault(int(m["file"]), []).append(m)
    total = sum(len(v) for v in ref.values())
    if total != info["records"]:
        err("pings du .DAT", total, info["records"])
    if end != "fin":
        err("fin de lecture", end, "fin")

    def check_ping(tag, m, r, single):
        if int(m["time"]) != r["time_ms"]:
            err(tag + " heure", m["time"], r["time_ms"])
        for what, a, b in (("latitude", float(m["lat"]), r["lat"]), ("longitude", float(m["lon"]), r["lon"])):
            if not _close(a, b, 1e-9):
                err(tag + " " + what, a, b)
        flags = int(m["flags"])
        hd = math.radians(r["heading_deg"])
        if flags & 0x0100:
            if not _close(f32(m["heading"]), hd, 1e-6):
                err(tag + " cap", m["heading"], hd)
        elif r["heading_deg"] != 0:
            err(tag + " cap absent", m["heading"], r["heading_deg"])
        sp = f32(m["gps_speed"]) * 1852.0 / 3600.0
        if (flags & 0x0002 and not _close(sp, r["speed_mps"], 1e-5)) or (not flags & 0x0002 and r["speed_mps"] != 0):
            err(tag + " vitesse", sp, r["speed_mps"])
        d = float(m["depth_m"])
        want = r["depth_m"] if r["depth_m"] > 0 else float("nan")
        if not _close(d, want, 1e-5):
            err(tag + " profondeur", d, want)
        if int(m["freq_hz"]) != r["freq_hz"]:
            err(tag + " fréquence", m["freq_hz"], r["freq_hz"])
        if single:
            if int(m["samples"]) != r["n"]:
                err(tag + " échantillons", m["samples"], r["n"])
            if int(m["channel"]) != HUM_CHANNEL.get(r["beam"], 100 + r["beam"]):
                err(tag + " voie", m["channel"], r["beam"])
            if m["truncated"] == "0" and hashlib.sha256(r["samples"]).hexdigest() != m["sha"]:
                err(tag + " échantillons (empreinte)", m["sha"][:16], "")
            if not _close(f32(m["lower"]) * 0.3048, r["n"] * 0.02, 1e-4):
                err(tag + " portée", f32(m["lower"]) * 0.3048, r["n"] * 0.02)

    for k, name in enumerate(names):
        stem = name[:-4]
        pings = ref.get(stem, [])
        if stem in ("B002", "B003"):
            continue
        got = by_file.get(k, [])
        if len(got) != len(pings):
            err(stem + " pings", len(got), len(pings))
        for i, (m, r) in enumerate(zip(got, pings)):
            check_ping("{} ping {}".format(stem, i), m, r, True)
    port, stbd = ref.get("B002", []), ref.get("B003", [])
    if len(sides) != max(len(port), len(stbd)):
        err("pings du latéral", len(sides), max(len(port), len(stbd)))
    for i, m in enumerate(sides):
        p = port[i] if i < len(port) else None
        q = stbd[i] if i < len(stbd) else None
        lead = p or q
        check_ping("latéral ping {}".format(i), m, lead, False)
        n0, n1 = (p["n"] if p else 0), (q["n"] if q else 0)
        half = max(n0, n1)
        if (int(m["side0"]), int(m["side1"]), int(m["samples"]), int(m["channel"])) != (n0, n1, 2 * half, 5):
            err("latéral ping {} tailles".format(i), (m["side0"], m["side1"], m["samples"], m["channel"]), (n0, n1))
        comp = bytearray(2 * half)
        if p:
            comp[half - n0:half] = bytes(reversed(p["samples"]))
        if q:
            comp[half:half + n1] = q["samples"]
        if m["truncated"] == "0" and hashlib.sha256(bytes(comp)).hexdigest() != m["sha"]:
            err("latéral ping {} échantillons".format(i), m["sha"][:16], hashlib.sha256(bytes(comp)).hexdigest()[:16])
        if not _close(f32(m["lower"]) * 0.3048, half * 0.02, 1e-4) or f32(m["upper"]) != -f32(m["lower"]):
            err("latéral ping {} portée".format(i), (m["upper"], m["lower"]), half * 0.02)
    name = os.path.basename(path)
    if errors:
        print("ÉCHEC {} :".format(name))
        for e in errors:
            print("  " + e)
        return 1
    print("{} ({}, entête {} octets) : {} pings identiques à read_humminbird ({} trames dont {} latérales), fin : {}"
          .format(name, head["variant"], head["version"], total, len(mine), len(sides), end))
    return 0


def compare_rsd(exe: str, path: str, hydrosim: str) -> int:
    """SonarLog (C++) contre read_rsd de HydroSim (qui vérifie toutes les CRC) : chaque enregistrement."""
    sys.path.insert(0, hydrosim)
    from hydrosim.encoders.sonarlogs import read_rsd  # noqa: PLC0415
    head, mine, end = dump(exe, path)
    hdr, ref = read_rsd(path)
    errors = []

    def err(i, what, a, b):
        if len(errors) < 20:
            errors.append("enregistrement {} : {} {} (SonarLog) / {} (HydroSim)".format(i, what, a, b))

    if head["kind"] != "RSD" or head["start"] != int(hdr["date_unix"]):
        err("-", "entête", (head["kind"], head["start"]), ("RSD", hdr["date_unix"]))
    if len(mine) != len(ref):
        err("-", "nombre", len(mine), len(ref))
    if end != "fin":
        err("-", "fin de lecture", end, "fin")
    for i, (m, r) in enumerate(zip(mine, ref)):
        if (int(m["index"]), int(m["time"]), int(m["samples"])) != (r["seq"], r["time_ms"], r["n"]):
            err(i, "n°, heure, échantillons", (m["index"], m["time"], m["samples"]), (r["seq"], r["time_ms"], r["n"]))
        want_ch = {3: 5, 2: 2}.get(r["beam"])
        if want_ch is not None and int(m["channel"]) != want_ch:
            err(i, "voie", m["channel"], r["beam"])
        if r["beam"] == 1 and int(m["channel"]) not in (0, 1):
            err(i, "voie 2D", m["channel"], r["channel"])
        d = float(m["depth_m"])
        want = r["depth_m"] if r["depth_m"] > 0 else float("nan")
        if not _close(d, want, 1e-5):
            err(i, "profondeur", d, want)
        lo = f32(m["lower"]) * 0.3048
        if not _close(lo, r["lower_m"], 1e-5):
            err(i, "limite basse", lo, r["lower_m"])
        if "lat" in r:
            if not (_close(float(m["lat"]), r["lat"], 1e-9) and _close(float(m["lon"]), r["lon"], 1e-9)):
                err(i, "position", (m["lat"], m["lon"]), (r["lat"], r["lon"]))
        elif int(m["east"]) or int(m["north"]):
            err(i, "position absente", (m["east"], m["north"]), "-")
        if hashlib.sha256(r["samples"]).hexdigest() != m["sha"]:
            err(i, "échantillons", m["sha"][:16], hashlib.sha256(r["samples"]).hexdigest()[:16])
    name = os.path.basename(path)
    if errors:
        print("ÉCHEC {} :".format(name))
        for e in errors:
            print("  " + e)
        return 1
    chans = {}
    for m in mine:
        chans[int(m["channel"])] = chans.get(int(m["channel"]), 0) + 1
    print("{} : {} enregistrements identiques à read_rsd ({}), CRC vérifiées, fin : {}".format(
        name, len(mine), ", ".join("voie {} : {}".format(k, v) for k, v in sorted(chans.items())), end))
    return 0


# ---- T19g : XTF et EdgeTech JSF (lecteurs read_xtf, read_jsf de HydroSim, encoders/sidescanlogs.py)
LEVEL_TARGET = 240      # libs/sonar : niveau du 99,5e centile (référence automatique)
CALIB_RECORDS = 200     # enregistrements latéraux lus pour la référence


def level16(a: int) -> int:
    """round(16·log2 a), arrondi « au plus loin de zéro » comme std::lround (a > 0)."""
    return int(math.floor(16.0 * math.log2(a) + 0.5))


def level_reference(records) -> int:
    """Référence des niveaux : records = suite de (échantillons u16, N) des premiers enregistrements latéraux."""
    hist = {}
    for samples, weight in records[:CALIB_RECORDS]:
        for a in samples:
            if a:
                v = level16(a) - 16 * weight
                hist[v] = hist.get(v, 0) + 1
    total = sum(hist.values())
    if not total:
        return 0
    want = (total * 995 + 999) // 1000
    c = 0
    for v in sorted(hist):
        c += hist[v]
        if c >= want:
            return LEVEL_TARGET - v
    return LEVEL_TARGET - max(hist)


def levels(samples, weight: int, ref: int) -> bytes:
    return bytes(0 if a == 0 else max(1, min(255, level16(a) - 16 * weight + ref)) for a in samples)


def side_sha(port_near_far: bytes, stbd_near_far: bytes) -> str:
    """Voie latérale réunie de SonarLog : bâbord du large vers le nadir, puis tribord du nadir vers le large."""
    half = max(len(port_near_far), len(stbd_near_far))
    comp = bytearray(2 * half)
    comp[half - len(port_near_far):half] = bytes(reversed(port_near_far))
    comp[half:half + len(stbd_near_far)] = stbd_near_far
    return hashlib.sha256(bytes(comp)).hexdigest()


def report(name: str, errors, ok_text: str) -> int:
    if errors:
        print("ÉCHEC {} :".format(name))
        for e in errors:
            print("  " + e)
        return 1
    print("{} : {}".format(name, ok_text))
    return 0


def compare_xtf(exe: str, path: str, hydrosim: str) -> int:
    """SonarLog (C++) contre read_xtf de HydroSim : un ping latéral (voies 0 bâbord, 1 tribord) par paquet sonar."""
    sys.path.insert(0, hydrosim)
    from hydrosim.encoders.sidescanlogs import read_xtf  # noqa: PLC0415
    head, mine, end = dump(exe, path)
    hdr, notes, ref = read_xtf(path)
    errors = []

    def err(i, what, a, b):
        if len(errors) < 20:
            errors.append("ping {} : {} {} (SonarLog) / {} (HydroSim)".format(i, what, a, b))

    if head["kind"] != "XTF" or head["version"] != hdr["format"] or end != "fin":
        err("-", "entête, fin", (head["kind"], head["version"], end), ("XTF", hdr["format"], "fin"))
    kinds = [c["type"] for c in hdr["chans"]]
    if kinds[:2] != [1, 2]:
        err("-", "voies (1 bâbord, 2 tribord attendues)", kinds, "")
    if ref and head["start"] != int(ref[0]["time"].timestamp()):
        err("-", "date de départ", head["start"], int(ref[0]["time"].timestamp()))
    if len(mine) != len(ref):
        err("-", "nombre de pings", len(mine), len(ref))
    level_ref = level_reference([(c["samples"], 0) for r in ref for c in r["chans"]])
    if head.get("level_ref") != level_ref:
        err("-", "référence des niveaux", head.get("level_ref"), level_ref)
    inverse = 0
    for i, (m, r) in enumerate(zip(mine, ref)):
        port, stbd = r["chans"][0], r["chans"][1]
        if (int(m["channel"]), int(m["index"]), m["split"]) != (5, i, "1"):
            err(i, "voie, n°, bords séparés", (m["channel"], m["index"], m["split"]), (5, i, "1"))
        if int(m["utc_us"]) != int(round(r["time"].timestamp() * 1e6)):
            err(i, "heure (µs)", m["utc_us"], r["time"].isoformat())
        if not (_close(float(m["lat"]), r["sensor_lat"], 1e-7) and _close(float(m["lon"]), r["sensor_lon"], 1e-7)):
            err(i, "position du capteur", (m["lat"], m["lon"]), (r["sensor_lat"], r["sensor_lon"]))
        if not _close(f32(m["heading"]), math.radians(r["heading"]), 1e-6):
            err(i, "cap du capteur", m["heading"], r["heading"])
        if r["sensor_speed_kn"] > 0 and not same_f32(f32(m["gps_speed"]), r["sensor_speed_kn"]):
            err(i, "vitesse du capteur", m["gps_speed"], r["sensor_speed_kn"])
        if r["water_temp_c"] != 0 and not same_f32(f32(m["temp"]), r["water_temp_c"]):
            err(i, "température", m["temp"], r["water_temp_c"])
        if not _close(float(m["depth_m"]), r["altitude"], 1e-5):
            err(i, "hauteur au-dessus du fond", m["depth_m"], r["altitude"])
        lo = f32(m["lower"]) * 0.3048
        if not _close(lo, port["slant_range"], 1e-4) or f32(m["upper"]) != -f32(m["lower"]):
            err(i, "portée", (m["upper"], m["lower"]), port["slant_range"])
        khz = hdr["chans"][0]["frequency"]
        if int(m["freq_hz"]) != int(round(khz * 1000.0)):
            err(i, "fréquence", m["freq_hz"], khz)
        if (int(m["side0"]), int(m["side1"]), int(m["samples"])) != (port["n"], stbd["n"], 2 * max(port["n"], stbd["n"])):
            err(i, "tailles", (m["side0"], m["side1"], m["samples"]), (port["n"], stbd["n"]))
        lp, ls = levels(port["samples"], 0, level_ref), levels(stbd["samples"], 0, level_ref)
        # SonarLog : bâbord rangé du large vers le nadir (hypothèse) ; HydroSim : du nadir vers le large (Q63)
        if m["sha"] != side_sha(bytes(reversed(lp)), ls):
            err(i, "échantillons", m["sha"][:16], side_sha(bytes(reversed(lp)), ls)[:16])
        if m["sha"] != side_sha(lp, ls):
            inverse += 1
    text = "{} pings identiques à read_xtf (heure, position et cap du capteur, vitesse, température, hauteur, portée, " \
           "fréquence, échantillons ; référence des niveaux {}), {} note(s) sautée(s), fin : {}".format(
               len(mine), level_ref, len(notes), end)
    if inverse:
        text += "\n  ÉCART CONNU (A-VALIDER Q63) : bord bâbord de {} ping(s) lu dans l'ordre inverse de HydroSim".format(
            inverse)
    return report(os.path.basename(path), errors, text)


def compare_jsf(exe: str, path: str, hydrosim: str) -> int:
    """SonarLog (C++) contre read_jsf de HydroSim : messages 80 du sous-système 20 appariés par n° de ping."""
    sys.path.insert(0, hydrosim)
    from hydrosim.encoders.sidescanlogs import read_jsf  # noqa: PLC0415
    head, mine, end = dump(exe, path)
    msgs = read_jsf(path)
    errors = []

    def err(i, what, a, b):
        if len(errors) < 20:
            errors.append("ping {} : {} {} (SonarLog) / {} (HydroSim)".format(i, what, a, b))

    if head["kind"] != "JSF" or end != "fin":
        err("-", "entête, fin", (head["kind"], end), ("JSF", "fin"))
    pings = {}
    order = []
    for msg in msgs:
        if msg["subsystem"] != 20 or msg["channel"] not in (0, 1):
            err("-", "message inattendu", (msg["subsystem"], msg["channel"]), "sous-système 20, voies 0 et 1")
            continue
        if msg["ping_number"] not in pings:
            order.append(msg["ping_number"])
        pings.setdefault(msg["ping_number"], {})[msg["channel"]] = msg
    if len(mine) != len(order):
        err("-", "nombre de pings", len(mine), len(order))
    level_ref = level_reference([(m["samples"], m["weight"]) for m in msgs])
    if head.get("level_ref") != level_ref:
        err("-", "référence des niveaux", head.get("level_ref"), level_ref)
    for i, (m, num) in enumerate(zip(mine, order)):
        port, stbd = pings[num].get(0), pings[num].get(1)
        if port is None or stbd is None:
            err(i, "bord absent", num, "")
            continue
        r = port
        if (int(m["channel"]), int(m["index"]), m["split"]) != (5, i, "1"):
            err(i, "voie, n°, bords séparés", (m["channel"], m["index"], m["split"]), (5, i, "1"))
        if int(m["utc_us"]) != int(round(r["unix"] * 1000.0)) * 1000:
            err(i, "heure (µs)", m["utc_us"], r["unix"])
        if r["validity"] & 1:
            if not (_close(float(m["lat"]), r["lat"], 1e-7) and _close(float(m["lon"]), r["lon"], 1e-7)):
                err(i, "position", (m["lat"], m["lon"]), (r["lat"], r["lon"]))
        elif int(m["flags"]) & 0x0010:
            err(i, "position sans drapeau de validité", (m["lat"], m["lon"]), "-")
        if r["validity"] & 8 and not _close(f32(m["heading"]), math.radians(r["heading_deg"]), 1e-6):
            err(i, "cap", m["heading"], r["heading_deg"])
        if r["validity"] & 2 and not _close(f32(m["cog"]), math.radians(r["course_deg"]), 1e-6):
            err(i, "route", m["cog"], r["course_deg"])
        if r["validity"] & 4 and not _close(f32(m["gps_speed"]), r["speed_kn"], 1e-5):
            err(i, "vitesse", m["gps_speed"], r["speed_kn"])
        if r["validity"] & 64 and not _close(float(m["depth_m"]), r["altitude_m"], 1e-5):
            err(i, "hauteur au-dessus du fond", m["depth_m"], r["altitude_m"])
        rng_m = r["n"] * r["interval_ns"] * 1e-9 * r["sound_speed"] / 2.0
        if not _close(f32(m["lower"]) * 0.3048, rng_m, 1e-4) or f32(m["upper"]) != -f32(m["lower"]):
            err(i, "portée", (m["upper"], m["lower"]), rng_m)
        if int(m["freq_hz"]) != r["start_freq_hz"]:
            err(i, "fréquence", m["freq_hz"], r["start_freq_hz"])
        if (int(m["side0"]), int(m["side1"])) != (port["n"], stbd["n"]):
            err(i, "tailles", (m["side0"], m["side1"]), (port["n"], stbd["n"]))
        want = side_sha(levels(port["samples"], port["weight"], level_ref),
                        levels(stbd["samples"], stbd["weight"], level_ref))
        if m["sha"] != want:
            err(i, "échantillons", m["sha"][:16], want[:16])
    return report(os.path.basename(path), errors, "{} pings ({} messages 80) identiques à read_jsf (heure, position, cap, "
                  "route, vitesse, hauteur, portée, fréquence, échantillons ; référence des niveaux {}), fin : {}".format(
                      len(mine), len(msgs), level_ref, end))


def write_xtf_jsf(hydrosim: str, out_dir: str) -> list:
    """T19g : un XTF et un JSF SIMULÉS de pings synthétiques écrits par les encodeurs de HydroSim (HS-2) ; champs
    facultatifs absents un ping sur trois ; bords différents (l'ordre des échantillons compte)."""
    sys.path.insert(0, hydrosim)
    try:
        from hydrosim.encoders.sidescanlogs import JsfLog, SidePing, XtfLog  # noqa: PLC0415
    except ImportError:
        print("HydroSim sans écrivains XTF / JSF (HS-2, 0.9.6 ou plus) : journaux XTF et JSF synthétiques non écrits")
        return []
    rng = random.Random(2026)
    pings = []
    for k in range(40):
        opt = k % 3 != 0
        port = bytes(min(255, int(30 + 200 * math.exp(-j / 60.0) + rng.randint(0, 20))) for j in range(256))
        stbd = bytes(0 if j < 8 else min(255, int(20 + 2 * (j % 50) + rng.randint(0, 10))) for j in range(256))
        pings.append(SidePing(
            unix=1795687200.0 + 0.2 * k + 0.0371, ping_number=1000 + k, time_ms=200 * k, freq_khz=455.0,
            range_m=40.0, sound_speed_mps=1500.0, port=port, stbd=stbd, sensor_lat=48.3801 + k * 1e-5,
            sensor_lon=-4.4923 + k * 2e-5, sensor_depth_m=0.9, altitude_m=12.0 + 0.1 * k, heading_deg=87.0 + 0.5 * k,
            roll_deg=1.5, pitch_deg=-0.5, heave_m=0.1, ship_lat=48.38 if opt else None, ship_lon=-4.49 if opt else None,
            sog_kn=6.0 + 0.01 * k if opt else None, cog_deg=86.0 + 0.4 * k if opt else None,
            water_temp_c=13.9 if opt else None))
    paths = []
    for name, make in (("simule_gen_SIMULATED.xtf", lambda fh, p: XtfLog(fh, p)),
                       ("simule_gen_SIMULATED.jsf", lambda fh, p: JsfLog(fh))):
        path = os.path.join(out_dir, name)
        with open(path, "wb") as fh:
            w = make(fh, path)
            for p in pings:
                w.write(p)
            w.close()
        paths.append(path)
    return paths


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
    # T19f : Humminbird (quatre variantes) et Garmin .RSD écrits par les encodeurs de HydroSim
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import make_t19f_data  # noqa: PLC0415
    paths += make_t19f_data.write_gen(hydrosim, out_dir)
    paths += write_xtf_jsf(hydrosim, out_dir)
    return paths


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True, help="essai test_sonar (mode --dump)")
    ap.add_argument("--hydrosim", help="dossier de HydroSim : journaux écrits en plus par ses encodeurs")
    ap.add_argument("--dir", help="dossier temporaire des journaux écrits (effacé si tout a réussi)")
    ap.add_argument("logs", nargs="*", help="journaux .sl2 / .sl3 ; T19f : .DAT (Humminbird), .RSD (Garmin) ; "
                                            "T19g : .xtf, .jsf")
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
    def one(p):
        ext = os.path.splitext(p)[1].lower()
        if ext in (".dat", ".rsd", ".xtf", ".jsf") and not a.hydrosim:
            print("{} : --hydrosim nécessaire (lecteurs de HydroSim)".format(os.path.basename(p)))
            return 1
        if ext == ".dat":
            return compare_humminbird(a.exe, p, a.hydrosim)
        if ext == ".rsd":
            return compare_rsd(a.exe, p, a.hydrosim)
        if ext == ".xtf":
            return compare_xtf(a.exe, p, a.hydrosim)
        if ext == ".jsf":
            return compare_jsf(a.exe, p, a.hydrosim)
        return compare(a.exe, p)

    bad = sum(one(p) for p in logs)
    if bad:
        print("{} journal(aux) différent(s) de sllib".format(bad))
        return 1
    if tmp:
        shutil.rmtree(tmp, ignore_errors=True)
    print("SonarLog = sllib et lecteurs de HydroSim sur {} journaux".format(len(logs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
