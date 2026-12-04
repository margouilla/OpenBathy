#!/usr/bin/env python3
# OpenBathy - outils : NMEA 2000 par passerelle, calcul indépendant pour les essais de HydroBridge (T09)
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
"""Calcule, indépendamment du code C++ de HydroBridge, ce que la lecture NMEA 2000 et la recette « direct » 0.3
doivent donner sur la capture tests/hydrobridge/data/hydrosim_n2k_t09.tsv (données SIMULÉES ; consigne T09).

Lecture des trois passerelles (sorties de la capture) :
- yd (Yacht Devices RAW) : « hh:mm:ss.sss R <id CAN> <octets> », une trame par ligne ; identifiant 29 bits :
  priorité = bits 26–28, PGN = bits 8–25 (PDU1, PF < 240 : octet bas = destination), source = bits 0–7 ;
  fast-packet (129029, 126996 …) : trame 0 = [séq<<5, longueur, 6 octets], suivantes = [séq<<5 | rang, 7 octets] ;
- ascii (Actisense N2K ASCII) : « Ahhmmss.sss SSDDP PPPPP <données hex> » ;
- ngt1 (Actisense NGT-1) : « DLE STX 93 long prio PGN×3 dest src temps×4 n données somme DLE ETX », 0x10 doublés,
  somme nulle modulo 256.
Les trois passerelles portent les mêmes mesures : leurs messages (PGN, source, données) doivent être identiques.

PGN (canboat) : 129029 (jours, secondes 1e-4, lat / lon 1e-16 °, méthode bits 252–255, satellites, HDOP 0,01),
129025 (lat / lon 1e-7 °), 129026 (référence vraie, route 1e-4 rad, vitesse 0,01 m/s), 126992 (heure),
128267 (profondeur 0,01 m, décalage 0,001 m), 127250 (cap 1e-4 rad, référence), 127257 (lacet, tangage, roulis
1e-4 rad), 127252 (pilonnement 0,01 m, + haut), 126996 (modèle). Valeur absente : tous les bits à 1 (non signé)
ou plus grand positif (signé), et la valeur suivante (erreur).

Recette 0.3 (réglages : fragment de hydrobridge.json, ligne « # reglages » du fichier attendu) :
- sondeur N2K = connexion × adresse (« n2k/35 »), chemin 128267 ; sondeur NMEA 0183 de la même sonde
  (« sonde0183/SD », chemin DPT) : un second flux (A-VALIDER Q36 c1) ;
- positions : 129029 (qualité : méthode) et 129025 avec la qualité du dernier 129029 (avant le premier : écarté) ;
  interpolation entre les deux positions qui encadrent la sonde (règles de c2_expected.py : 3 s, estime 10 s) ;
- corrections navire (règles de la recette 0.2, c2_expected.py) avec cap 127250, assiette 127257, pilonnement
  127252 (positif vers le haut), interpolés entre deux mesures espacées d'au plus 1 s.

  n2k_expected.py                 écrit tests/hydrobridge/data/hydrosim_c2_attendu_t09.tsv (sondes) et
                                  hydrosim_n2k_decode_t09.tsv (valeurs décodées des 30 premières secondes)
  n2k_expected.py --check         vérifie que les fichiers rangés sont reproduits (ctest hydrobridge_n2k_attendu)
  n2k_expected.py --verite V      comparaison à la vérité de HydroSim (flux N2K ; seuils THRESHOLDS de c2_expected)
"""

from __future__ import annotations

import argparse
import bisect
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I : le dossier du script n'est pas dans le chemin
import c2_expected as c2  # noqa: E402  (aides communes : lecture de la capture, Series, shift, f32, vérité)
import gnss_rules as gnss  # noqa: E402
import tvu_rules  # noqa: E402

DATA = c2.DATA
CAPTURE = os.path.join(DATA, "hydrosim_n2k_t09.tsv")
OUT = os.path.join(DATA, "hydrosim_c2_attendu_t09.tsv")
DECODE = os.path.join(DATA, "hydrosim_n2k_decode_t09.tsv")
DECODE_S = 30.0
GATEWAYS = ("yd", "ascii", "ngt1")
NS = c2.NS

# Géométrie de set_t09.json (celle de T08) : décalage du transducteur [1,0 ; 0,3 ; 3,8] par rapport à l'antenne du
# HS75, immersion statique 0,6 m. Même réglage pour le sondeur 0183 (même transducteur).
SETTINGS = {
    "connections": [{"name": "n2k", "port": 1457, "format": "yd_raw"}, {"name": "sonde0183", "port": 10112}],
    "sounders": [{"key": "n2k/35", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8]},
                 {"key": "sonde0183/SD", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8]}]}

FAST = {126996, 129029, 129540, 127237}  # fast-packet présents dans la capture


# ---------------------------------------------------------------- lecture des passerelles

def yd_lines(b: bytes):
    for line in b.split(b"\n"):
        line = line.strip(b"\r")
        if line:
            yield line.decode("ascii")


class YdReader:
    def __init__(self):
        self.partial = {}
        self.incomplete = 0

    def push(self, b: bytes):
        out = []
        for line in yd_lines(b):
            w = line.split()
            cid = int(w[2], 16)
            data = bytes(int(x, 16) for x in w[3:])
            prio, src = (cid >> 26) & 7, cid & 0xFF
            pgn = (cid >> 8) & 0x3FFFF
            dst = 255
            if ((pgn >> 8) & 0xFF) < 240:
                dst, pgn = pgn & 0xFF, pgn & 0x3FF00
            if pgn not in FAST:
                out.append((pgn, prio, src, dst, data))
                continue
            seq, idx = data[0] >> 5, data[0] & 0x1F
            key = (src, pgn)
            if idx == 0:
                if key in self.partial:
                    self.incomplete += 1
                self.partial[key] = [seq, 1, data[1], bytearray(data[2:]), prio, dst]
            else:
                p = self.partial.get(key)
                if p is None:
                    continue
                if p[0] != seq or p[1] != idx:
                    self.incomplete += 1
                    del self.partial[key]
                    continue
                p[1] += 1
                p[3] += data[1:]
            p = self.partial.get(key)
            if p is not None and len(p[3]) >= p[2]:
                out.append((pgn, p[4], src, p[5], bytes(p[3][:p[2]])))
                del self.partial[key]
        return out


def ascii_msg(b: bytes):
    w = b.decode("ascii").split()
    head, pgn = int(w[1], 16), int(w[2], 16)
    data = bytes.fromhex(w[3]) if len(w) > 3 else b""
    return [(pgn, head & 0xF, (head >> 12) & 0xFF, (head >> 4) & 0xFF, data)]


def ngt1_msg(b: bytes):
    assert b[:2] == b"\x10\x02" and b[-2:] == b"\x10\x03"
    body = b[2:-2].replace(b"\x10\x10", b"\x10")
    if sum(body) & 0xFF:
        return []
    n = body[12]
    return [(body[3] | body[4] << 8 | body[5] << 16, body[2], body[7], body[6], bytes(body[13:13 + n]))]


def messages(rows, gateway):
    """(t, pgn, prio, src, dst, données) des messages d'une passerelle, dans l'ordre de la capture."""
    yd = YdReader()
    out = []
    for t, o, b in rows:
        if o != gateway:
            continue
        if gateway == "yd":
            ms = yd.push(b)
        elif gateway == "ascii":
            ms = ascii_msg(b)
        else:
            ms = ngt1_msg(b)
        out.extend((t,) + m for m in ms)
    return out


# ---------------------------------------------------------------- champs

def bits(d: bytes, off: int, n: int):
    if off + n > 8 * len(d):
        return None
    v = int.from_bytes(d, "little") >> off
    return v & ((1 << n) - 1)


def unsigned(d, off, n, res):
    v = bits(d, off, n)
    if v is None or v >= (1 << n) - 2 + (1 if n < 4 else 0):  # absente (tous les bits à 1) ou erreur
        return None
    return v * res


def signed(d, off, n, res):
    v = bits(d, off, n)
    if v is None:
        return None
    if v >= (1 << (n - 1)) - 2 and v < (1 << (n - 1)):  # plus grand positif (absente) ou erreur
        return None
    if v >= 1 << (n - 1):
        v -= 1 << n
    return v * res


DEG = 180.0 / math.pi


def decode(pgn, d):
    """Valeurs lues d'un PGN de la recette : dict, ou None si le PGN n'est pas lu ou sa valeur principale absente."""
    if pgn == 129029:
        days, secs = unsigned(d, 8, 16, 1), unsigned(d, 24, 32, 1)
        lat, lon = signed(d, 56, 64, 1e-16), signed(d, 120, 64, 1e-16)
        m = bits(d, 252, 4)
        return {"utc_ns": None if days is None or secs is None else int(days) * 86400 * NS + int(secs) * 100000,
                "lat": lat, "lon": lon, "method": m if m <= 8 else 0, "sats": unsigned(d, 264, 8, 1),
                "hdop": signed(d, 272, 16, 0.01)}
    if pgn == 129025:
        lat, lon = signed(d, 0, 32, 1e-7), signed(d, 32, 32, 1e-7)
        return None if lat is None or lon is None else {"lat": lat, "lon": lon}
    if pgn == 129026:
        cog, sog = unsigned(d, 16, 16, 1e-4), unsigned(d, 32, 16, 0.01)
        if bits(d, 8, 2) != 0 or cog is None or sog is None:
            return None
        return {"cog": math.fmod(cog * DEG, 360.0), "sog": sog}
    if pgn == 126992:
        days, secs = unsigned(d, 16, 16, 1), unsigned(d, 32, 32, 1)
        if bits(d, 8, 4) > 1 or days is None or secs is None:
            return None
        return {"utc_ns": int(days) * 86400 * NS + int(secs) * 100000}
    if pgn == 128267:
        z = unsigned(d, 8, 32, 0.01)
        return None if z is None else {"depth": z, "offset": signed(d, 40, 16, 0.001)}
    if pgn == 127250:
        h = unsigned(d, 8, 16, 1e-4)
        ref = bits(d, 56, 2)
        if h is None:
            return None
        h *= DEG
        if ref == 1:
            var, dev = signed(d, 40, 16, 1e-4), signed(d, 24, 16, 1e-4)
            if var is None:
                return None
            h += var * DEG + (dev * DEG if dev is not None else 0.0)
        elif ref != 0:
            return None
        return {"heading": h % 360.0}
    if pgn == 127257:
        p, r = signed(d, 24, 16, 1e-4), signed(d, 40, 16, 1e-4)
        if p is None and r is None:
            return None
        return {"pitch": None if p is None else p * DEG, "roll": None if r is None else r * DEG}
    if pgn == 127252:
        h = signed(d, 8, 16, 0.01)
        return None if h is None else {"heave": h}
    if pgn == 126996:
        txt = d[4:36].split(b"\xff")[0].split(b"\x00")[0].decode("ascii", "replace").rstrip(" @")
        soft = d[36:68].split(b"\xff")[0].decode("ascii", "replace")
        ver = d[68:100].split(b"\xff")[0].decode("ascii", "replace")
        return {"model": txt, "simulated": soft.startswith("HydroSim") or ver == "SIMULATED"}
    return None


def fmt(v):
    if v is None:
        return "-"
    if isinstance(v, bool):
        return "1" if v else "0"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, str):
        return v
    return "%.9f" % v


DECODE_KEYS = {129029: ("utc_ns", "lat", "lon", "method", "sats", "hdop"), 129025: ("lat", "lon"),
               129026: ("cog", "sog"), 126992: ("utc_ns",), 128267: ("depth", "offset"), 127250: ("heading",),
               127257: ("roll", "pitch"), 127252: ("heave",), 126996: ("model", "simulated")}


def decode_text(msgs) -> str:
    lines = ["# OpenBathy - valeurs NMEA 2000 décodées (données SIMULÉES), tools/n2k_expected.py",
             "# capture tests/hydrobridge/data/hydrosim_n2k_t09.tsv, passerelle yd, %.0f premières secondes" % DECODE_S,
             "# t_sim_s\tpgn\tsource\tvaleurs (ordre de DECODE_KEYS ; « - » : absente)"]
    for t, pgn, _, src, _, d in msgs:
        if t >= DECODE_S or pgn not in DECODE_KEYS:
            continue
        v = decode(pgn, d)
        if v is None:
            continue
        lines.append("%.3f\t%d\t%d\t%s" % (t, pgn, src, "\t".join(fmt(v[k]) for k in DECODE_KEYS[pgn])))
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------- recette 0.3

def compute(rows, gateway="yd"):
    """Sondes (t, z, lat, lon, état, fix, clé du sondeur, profondeur) de la recette 0.3, dans l'ordre (clé, t)."""
    vessel = c2.Vessel(SETTINGS)
    fixes = []        # positions du HS75 (129029 et 129025)
    quality = None    # dernier 129029 : (méthode, satellites, HDOP)
    series = {k: c2.Series() for k in ("heading", "roll", "pitch", "heave")}
    soundings = []
    simulated = False
    events = [(t, "n2k", m) for t, *m in messages(rows, gateway)]
    events += [(t, o, b) for t, o, b in rows if o == "sonde0183"]
    events.sort(key=lambda e: e[0])  # tri stable : ordre de la capture à temps égal
    for t, o, m in events:
        if o == "sonde0183":
            if not c2.checksum_ok(m):
                continue
            addr, f = c2.fields(m)
            if addr[2:] == "DPT":
                d = float(f[0])
                imm, lever = vessel.sounder("sonde0183", addr[:2])
                soundings.append((t, d + imm, lever, d, "SD"))
            continue
        pgn, _, src, _, d = m
        v = decode(pgn, d)
        if v is None:
            continue
        tn = c2.ns(t)
        if pgn == 126996:
            simulated = simulated or v["simulated"]
        elif pgn == 129029:
            quality = (v["method"], v["sats"], v["hdop"])
            if v["lat"] is not None and v["lon"] is not None:
                fixes.append({"t": t, "lat": v["lat"], "lon": v["lon"], "fix": v["method"], "cog": None,
                              "sog": None, "sats": v["sats"], "hdop": v["hdop"]})
        elif pgn == 129025 and quality is not None:
            fixes.append({"t": t, "lat": v["lat"], "lon": v["lon"], "fix": quality[0], "cog": None, "sog": None,
                          "sats": quality[1], "hdop": quality[2]})
        elif pgn == 129026 and fixes:
            fx = fixes[-1]
            if fx["cog"] is None and t - fx["t"] < 1.0:
                fx["cog"], fx["sog"] = v["cog"], v["sog"]
        elif pgn == 128267 and src == 35:
            imm, lever = vessel.sounder("n2k", "35")
            soundings.append((t, v["depth"] + imm, lever, v["depth"], "35"))
        elif pgn == 127250:
            series["heading"].add(tn, v["heading"])
        elif pgn == 127257:
            if v["roll"] is not None:
                series["roll"].add(tn, v["roll"])
            if v["pitch"] is not None:
                series["pitch"].add(tn, v["pitch"])
        elif pgn == 127252:
            series["heave"].add(tn, v["heave"])
    # début de l'estime de chaque position
    dr = None
    prev = None
    for fx in fixes:
        if fx["fix"] == 6:
            dr = fx["t"] if dr is None else dr
        else:
            dr = None
        fx["dr"] = dr
        gnss.dr_chain(prev, fx)  # thu de l'estime du récepteur (recette 0.7)
        prev = fx

    def state(fx, t):
        if fx["fix"] in (0, 7):
            return 2
        if fx["fix"] == 6:
            return 2 if t - fx["dr"] > c2.DR_MAX else 1
        return 1 if gnss.weak(fx) else 0

    times = [x["t"] for x in fixes]
    res = []
    for t, z, lever, dep, key in soundings:
        i = bisect.bisect_left(times, t)
        f2 = fixes[i] if i < len(fixes) else None
        f1 = fixes[i - 1] if i > 0 else None
        if f2 is not None and f2["t"] == t:
            f1 = f2
        w, doubtful = 0.0, False
        hb = None  # estime de HydroBridge (recette 0.6, tools/gnss_rules.py)
        if f1 and f2:
            if f2["t"] - f1["t"] <= c2.MAX_GAP:
                a, b = f1, f2
                w = 0.0 if f2["t"] == f1["t"] else (t - f1["t"]) / (f2["t"] - f1["t"])
            elif (hb := gnss.dead_reckon(fixes, i, t, 1.0)) is None:
                a = b = f1 if t - f1["t"] <= f2["t"] - t else f2
                doubtful = True
        elif f1:
            hb = gnss.dead_reckon(fixes, i, t, 1.0)
            if hb is None:
                if t - f1["t"] > c2.MAX_GAP:
                    continue
                a = b = f1
                doubtful = True
        else:
            if f2["t"] - t > c2.MAX_GAP:
                continue
            a = b = f2
            doubtful = True
        if hb is not None:
            a = b = fixes[hb[2]]
            lat, lon = hb[0], hb[1]
            st, worst = max(state(a, t), gnss.dr_state(a, t, c2.DR_MAX)), {"fix": 6}
        else:
            lat = a["lat"] + w * (b["lat"] - a["lat"])
            lon = a["lon"] + w * (b["lon"] - a["lon"])
            sa, sb = state(a, t), state(b, t)
            st = max(sa, sb, 1 if doubtful else 0)
            worst = b if sb > sa else a
        tn = c2.ns(t)
        ox, oy, oz = lever
        hdg = series["heading"].interp(tn, True)
        if hdg is None and a["cog"] is not None and b["cog"] is not None and min(a["sog"], b["sog"]) >= c2.COG_MIN_MS:
            hdg = (a["cog"] + w * ((b["cog"] - a["cog"] + 180.0) % 360.0 - 180.0)) % 360.0  # route fond
        if hdg is None:
            last = series["heading"].last(tn)
            hdg = last[1] if last is not None and tn - last[0] <= c2.HOLD_NS else None
        roll, pitch = series["roll"].interp(tn, False), series["pitch"].interp(tn, False)
        heave = series["heave"].interp(tn, False)
        r, p = math.radians(roll or 0.0), math.radians(pitch or 0.0)
        x = math.cos(p) * ox + math.sin(p) * math.sin(r) * oy + math.sin(p) * math.cos(r) * oz
        y = math.cos(r) * oy - math.sin(r) * oz
        dz = -math.sin(p) * ox + math.cos(p) * math.sin(r) * oy + math.cos(p) * math.cos(r) * oz
        if roll is not None or pitch is not None:
            z += dz - oz
        if heave is not None:
            z -= heave
        if hdg is not None:
            h = math.radians(hdg)
            lat, lon = c2.shift(lat, lon, math.cos(h) * x - math.sin(h) * y, math.sin(h) * x + math.cos(h) * y)
        thu = gnss.sounding_thu(a, b, hb, doubtful, math.hypot(x, y), hdg is not None)
        tvu = tvu_rules.sounding_tvu(z, True, heave is not None, roll is not None or pitch is not None, lever)
        res.append((t, c2.f32(z), lat, lon, st, worst["fix"], key, dep, hdg is None, thu, tvu))
    res.sort(key=lambda s: (s[6], s[0]))
    return res, simulated


def expected_text(res) -> str:
    lines = ["# OpenBathy - sondes attendues de la recette « direct » 0.9 (données SIMULÉES), tools/n2k_expected.py",
             "# capture tests/hydrobridge/data/hydrosim_n2k_t09.tsv ; flux PGN 128267 (n2k/35) et DPT (sonde0183/SD)",
             "# reglages\t" + json.dumps(SETTINGS, separators=(",", ":")),
             "# t_sim_s\tz_m\tlat\tlon\tq\tfix\tsondeur\tthu_m\ttvu_m"]
    for t, z, lat, lon, st, fx, key, _, _, thu, tvu in res:
        lines.append("%.3f\t%.4f\t%.9f\t%.9f\t%d\t%d\t%s\t%s\t%s" % (t, z, lat, lon, st, fx, key, gnss.thu_text(thu),
                                                                  tvu_rules.tvu_text(tvu)))
    return "\n".join(lines) + "\n"


def truth_compare(rows, path) -> int:
    """Flux N2K comparé à la vérité de HydroSim (mêmes seuils et raisons que T08 : c2_expected.THRESHOLDS)."""
    res, _ = compute(rows)
    n2k = [s for s in res if s[6] == "35" and s[4] == 0]
    pings = [p for p in c2.load_truth(path) if not p["outlier"]]
    tp = [float(p["t_sim"]) for p in pings]
    h, x, v = [], [], []
    for t, z, lat, lon, _, _, _, dep, _, _, _ in n2k:
        i = bisect.bisect_right(tp, t) - 1
        while i >= 0 and t - tp[i] < 1.0 and abs(round(float(pings[i]["measured_m"]), 2) - dep) > 0.006:
            i -= 1
        if i < 0 or t - tp[i] >= 1.0 or i + 1 >= len(pings):
            continue
        p, q = pings[i], pings[i + 1]
        w = (t - tp[i]) / (tp[i + 1] - tp[i])
        lerp = lambda k: float(p[k]) + w * (float(q[k]) - float(p[k]))  # noqa: E731
        dn, de = c2.north_east(lerp("transducer_lat"), lerp("transducer_lon"), lat, lon)
        hd = math.radians(float(p["heading_deg"]))
        h.append(math.hypot(dn, de))
        x.append(-dn * math.sin(hd) + de * math.cos(hd))
        v.append(z - (lerp("transducer_down_m") + float(p["measured_m"])))
    rms = lambda a: math.sqrt(sum(e * e for e in a) / len(a)) if a else 0.0  # noqa: E731
    amax = lambda a: max(map(abs, a), default=0.0)  # noqa: E731
    T = c2.THRESHOLDS
    print("vérité t09 (flux PGN 128267) : %d sondes ; horizontal %.3f / %.3f m, travers %.3f / %.3f m, vertical "
          "%.3f / %.3f m [moyenne quadratique / max]" % (len(h), rms(h), amax(h), rms(x), amax(x), rms(v), amax(v)))
    ok = (len(h) >= 100 and rms(x) <= T["x_rms"] and amax(x) <= T["x_max"] and rms(h) <= T["h_rms"] and
          amax(h) <= T["h_max"] and rms(v) <= T["v_rms"] and amax(v) <= T["v_max"])
    print("  " + ("seuils tenus" if ok else "SEUILS DÉPASSÉS"))
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--verite", default=None)
    a = ap.parse_args()
    rows = c2.load(CAPTURE)
    if a.verite:
        return truth_compare(rows, a.verite)
    # les trois passerelles : mêmes messages
    ref = [m[1:] for m in messages(rows, "yd")]
    for g in GATEWAYS[1:]:
        other = [m[1:] for m in messages(rows, g)]
        if other != ref:
            print("passerelle %s : messages différents de yd (%d / %d)" % (g, len(other), len(ref)))
            return 1
    res, simulated = compute(rows)
    if not simulated:
        print("capture non marquée simulée (126996)")
        return 1
    for g in GATEWAYS[1:]:
        if compute(rows, g)[0] != res:
            print("passerelle %s : sondes différentes" % g)
            return 1
    if any(s[8] for s in res):
        print("sondes sans cap")
        return 1
    texts = {OUT: expected_text(res), DECODE: decode_text(messages(rows, "yd"))}
    n35 = sum(1 for s in res if s[6] == "35")
    print("%d messages par passerelle, identiques ; %d sondes (%d PGN 128267, %d DPT)" %
          (len(ref), len(res), n35, len(res) - n35))
    bad = 0
    for path, t in texts.items():
        if a.check:
            with open(path, encoding="utf-8", newline="") as f:
                same = f.read() == t
            print("%s : %s" % (os.path.basename(path), "reproduit" if same else "DIFFÉRENT"))
            bad += 0 if same else 1
        else:
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(t)
            print("%s écrit" % path)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
