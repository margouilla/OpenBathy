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

Recette « direct » 0.2, corrections navire (consigne T08, A-VALIDER Q34 ; --cas t08 ou t08_xdr) : réglages écrits
dans l'entête du fichier attendu (« # reglages », fragment de hydrobridge.json relu par l'essai C++
hydrobridge_recette_t08, qui fait passer la capture dans la recette au temps simulé). Règles :
- décalage (avant, tribord, bas) du transducteur par rapport au point de position GNSS, tourné par
  R = Rz(cap)·Ry(tangage)·Rx(roulis) (contrat C2 § 1 : roulis + tribord vers le bas, tangage + étrave vers le haut) ;
  empreinte à la verticale du transducteur (Q34 g) : position + composantes nord / est (rayons de courbure WGS84) ;
- z = profondeur + immersion + (composante verticale du décalage tourné − décalage vertical) − pilonnement (+ haut) ;
- cap : HDT / THS (rang 0), $PASHR (1), HDG avec déclinaison (2) ; sinon route fond RMC des deux positions qui
  encadrent la sonde, vitesse ≥ 0,5 m/s ; sinon dernier cap connu de moins de 30 s ; assiette : $PASHR (0), XDR (1) ;
  pilonnement : $PASHR de variante réglée (sbg : positif vers le bas dans la phrase), sinon écarté ;
- source de chaque grandeur : la première vue, remplacée par une de meilleur rang ou si elle se tait 3 s ; prise
  telle qu'elle est à l'arrivée de la position qui suit la sonde (sources stables dans les captures) ;
- valeurs interpolées entre les deux mesures qui encadrent la sonde, espacées d'au plus 1 s ; sinon non appliquées ;
- z arrondi en flottant 32 bits comme dans la sonde C2.

  c2_expected.py --cas t08 [--check]    sondes attendues de la capture T08 (écrites, ou vérifiées)
  c2_expected.py --cas t08 --verite hydrosim_verite_t08.tsv
                            comparaison à la vérité de HydroSim, avant (position de l'antenne, immersion statique) et
                            après corrections ; seuils et leurs raisons : THRESHOLDS ci-dessous
"""

from __future__ import annotations

import argparse
import bisect
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I : le dossier du script n'est pas dans le chemin
import gnss_rules as gnss  # noqa: E402
import tvu_rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "tests", "hydrobridge", "data")
CAPTURE = os.path.join(DATA, "hydrosim_nmea0183.tsv")
OUT = os.path.join(DATA, "hydrosim_c2_attendu.tsv")
MAX_GAP = 3.0
DR_MAX = 10.0

# recette 0.2 (ns, comme les heures monotones de HydroBridge)
NS = 1000000000
ATT_GAP_NS = NS          # mesures plus espacées : pas de correction
SILENCE_NS = 3 * NS      # source choisie muette : remplacée
HOLD_NS = 30 * NS        # dernier cap connu gardé
COG_MIN_MS = 0.5         # route fond prise comme cap au-delà
KN = 1852.0 / 3600.0

# Cas de la recette 0.2 : capture, fichier attendu, réglages (fragment de hydrobridge.json ; connexions nommées comme
# les sorties de HydroSim). Géométrie de set_t08*.json : transducteur [1,5 ; 0,3 ; 1,0], point de position GNSS
# (antenne du HS75, centrale de l'Ellipse-D) [0,5 ; 0 ; −2,8] ⇒ décalage [1,0 ; 0,3 ; 3,8] ; immersion statique 0,6 m
# (flottaison 0,4 m).
CASES = {
    "t08": ("hydrosim_nmea0183_t08.tsv", "hydrosim_c2_attendu_t08.tsv", {
        "connections": [{"name": "gnss0183", "port": 10110, "pashr": "sbg"}, {"name": "sonde0183", "port": 10112}],
        "sounders": [{"key": "sonde0183/SD", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8]}]}),
    "t08_xdr": ("hydrosim_nmea0183_t08_xdr.tsv", "hydrosim_c2_attendu_t08_xdr.tsv", {
        "connections": [{"name": "gnss0183", "port": 10110}, {"name": "sonde0183", "port": 10112}],
        "sounders": [{"key": "sonde0183/SD", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8]}]}),
}

# Comparaison à la vérité de HydroSim (sondes d'état « bon », pings non aberrants). Référence : position et
# immersion vraies du transducteur interpolées au temps de la sonde (réception de la DPT, 0,2 s après le ping :
# latence du sondeur non corrigée en V1, retirée ainsi de la comparaison) ; profondeur vraie sous la surface =
# immersion vraie + portée mesurée du ping (même valeur que la DPT, à l'arrondi 0,005 m près).
# Écart horizontal décomposé le long de la route (cap vrai du ping) et en travers. Seuils après corrections
# (moyenne quadratique, maximum) et leurs raisons (mesurés sur la capture T08 : long −0,15 ± 0,02 m, travers
# −0,01 ± 0,02 m, vertical −0,05 ± 0,04 m) :
# - travers 0,05 / 0,12 m : c'est là que portent le décalage tribord (0,3 m) et le roulis (3° × 3,8 m ≈ 0,2 m) ;
#   restent le bruit GNSS (0,02 m), le cap (0,2° × 1 m), les positions RMC au 1e-5 de minute (≈ 0,02 m) ;
# - horizontal 0,25 / 0,35 m : en plus, la latence du GNSS (lag_s 0,05 s du set × 3,1 m/s ≈ 0,15 m le long de la
#   route), non corrigée en V1 (modèles d'horloge) ;
# - vertical 0,10 / 0,25 m : enfoncement dynamique (squat) de HydroSim ≈ 0,05 m à 6 nœuds, non corrigé (hors champ
#   de T08 : écart de la vérité à son propre modèle, attitude et pilonnement vrais, 0,050 ± 0,009 m) ; bruit du
#   pilonnement 0,05 m ; DPT au centimètre ;
# - avant corrections, écart horizontal d'au moins 0,8 m (bras de levier de 1,04 m dans le plan) et vertical plus
#   grand qu'après : sinon la comparaison ne prouverait rien ;
# - empreinte de la vérité = axe incliné du faisceau (HydroSim § 7), la recette prend la verticale (Q34 g) : l'écart
#   à cette empreinte (≈ profondeur × tan(inclinaison), plus la latence du sondeur 0,2 s × vitesse ≈ 0,6 m) est
#   seulement affiché.
THRESHOLDS = {"x_rms": 0.05, "x_max": 0.12, "h_rms": 0.25, "h_max": 0.35, "v_rms": 0.10, "v_max": 0.25,
              "h_before_min": 0.8}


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


def num(s):
    try:
        v = float(s)
    except ValueError:
        return None
    return v if math.isfinite(v) else None


def attitude(addr, f):
    """(phrase, cap, roulis, tangage, pilonnement tel qu'écrit) d'une phrase de cap ou d'assiette ; None sinon."""
    kind = addr[2:] if len(addr) == 5 else addr
    if addr == "PASHR":
        if len(f) < 6:
            return None
        hd = num(f[1]) if f[1] and f[2] == "T" else None
        r, p, h = (num(f[3]) if f[3] else None), (num(f[4]) if f[4] else None), (num(f[5]) if f[5] else None)
        if hd is None and r is None and p is None:
            return None
        return "PASHR", (None if hd is None else hd % 360.0), r, p, h
    if kind == "HDT" and len(f) >= 2 and f[0] and f[1] == "T":
        v = num(f[0])
        return None if v is None else ("HDT", v % 360.0, None, None, None)
    if kind == "THS" and len(f) >= 2 and f[0] and f[1] in ("A", "E"):
        v = num(f[0])
        return None if v is None else ("THS", v % 360.0, None, None, None)
    if kind == "HDG" and len(f) >= 5 and f[0] and f[3] and f[4] in ("E", "W"):
        m, var = num(f[0]), num(f[3])
        if m is None or var is None:
            return None
        dev = num(f[1]) if f[1] and f[2] in ("E", "W") else 0.0
        dev = -dev if f[2] == "W" else dev
        var = -var if f[4] == "W" else var
        return "HDG", (m + dev + var) % 360.0, None, None, None
    if kind == "XDR":
        r = p = None
        for i in range(0, len(f) - 3, 4):
            if f[i] == "A" and f[i + 2] == "D" and num(f[i + 1]) is not None:
                if f[i + 3] in ("PTCH", "PITCH"):
                    p = num(f[i + 1])
                elif f[i + 3] == "ROLL":
                    r = num(f[i + 1])
        return None if r is None and p is None else ("XDR", None, r, p, None)
    return None


def ns(t):
    return int(round(t * 1000)) * 1000000


class Series:
    """Mesures d'une grandeur par une source (heures ns croissantes)."""

    def __init__(self):
        self.t, self.v = [], []

    def add(self, t, v):
        self.t.append(t)
        self.v.append(v)

    def interp(self, t, angle):
        """Valeur interpolée au temps t (jamais extrapolée) ; None si absente ou mesures trop espacées."""
        i = bisect.bisect_left(self.t, t)
        if i < len(self.t) and self.t[i] == t:
            return self.v[i]
        if 0 < i < len(self.t):
            t1, t2 = self.t[i - 1], self.t[i]
            if t2 - t1 > ATT_GAP_NS:
                return None
            w = (t - t1) / (t2 - t1)
            a, b = self.v[i - 1], self.v[i]
            if angle:
                d = (b - a + 180.0) % 360.0 - 180.0
                return (a + w * d) % 360.0
            return a + w * (b - a)
        return None

    def last(self, t):
        i = bisect.bisect_right(self.t, t)
        return (self.t[i - 1], self.v[i - 1]) if i else None


def shift(lat, lon, n, e):
    """Déplacement nord / est (m) sur l'ellipsoïde WGS84 (rayons de courbure méridien et normal au point)."""
    a, e2 = 6378137.0, 6.69437999014e-3
    phi = math.radians(lat)
    w = 1 - e2 * math.sin(phi) ** 2
    m = a * (1 - e2) / w ** 1.5
    nn = a / math.sqrt(w)
    lon2 = lon + math.degrees(e / (nn * math.cos(phi)))
    if lon2 > 180:
        lon2 -= 360
    elif lon2 < -180:
        lon2 += 360
    return lat + math.degrees(n / m), lon2


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


class Vessel:
    """Réglages de la recette 0.2 tirés du fragment de hydrobridge.json d'un cas."""

    def __init__(self, cfg):
        self.depth, self.offset = {}, {}
        for s in cfg.get("sounders", []):
            self.depth[s["key"]] = s["transducer_depth_m"]
            self.offset[s["key"]] = tuple(s.get("offset_m", (0.0, 0.0, 0.0)))
        self.variant = {c["name"]: c["pashr"] for c in cfg.get("connections", []) if c.get("pashr")}
        att = cfg.get("attitude", {})
        self.use = {q: att.get(q, "auto") == "auto" for q in ("heading", "attitude", "heave")}

    def sounder(self, out, talker):
        for k in (out + "/" + talker, out):
            if k in self.depth:
                return self.depth[k], self.offset.get(k, (0.0, 0.0, 0.0))
        return None, (0.0, 0.0, 0.0)


class Nav:
    """Sources de cap, d'assiette et de pilonnement ; choix de la source au fil des phrases."""
    QUANT = ("heading", "attitude", "heave")

    def __init__(self, vessel):
        self.vessel = vessel
        self.series = {}  # (sortie, adresse) -> {heading, roll, pitch, heave: Series}
        self.rank = {}    # (clé, grandeur) -> rang
        self.last = {}    # (clé, grandeur) -> heure
        self.sel = {q: None for q in self.QUANT}

    def _sample(self, key, q, rank, t):
        self.rank[(key, q)] = rank
        self.last[(key, q)] = t
        cur = self.sel[q]
        if cur == key:
            return
        if cur is None or rank < self.rank[(cur, q)] or t - self.last[(cur, q)] > SILENCE_NS:
            self.sel[q] = key

    def add(self, out, addr, t, a):
        kind, hd, r, p, h = a
        key = (out, addr)
        s = self.series.setdefault(key, {n: Series() for n in ("heading", "roll", "pitch", "heave")})
        if hd is not None and self.vessel.use["heading"]:
            s["heading"].add(t, hd)
            self._sample(key, "heading", 0 if kind in ("HDT", "THS") else 1 if kind == "PASHR" else 2, t)
        if (r is not None or p is not None) and self.vessel.use["attitude"]:
            if r is not None:
                s["roll"].add(t, r)
            if p is not None:
                s["pitch"].add(t, p)
            self._sample(key, "attitude", 0 if kind == "PASHR" else 1, t)
        if kind == "PASHR" and h is not None and self.vessel.use["heave"]:
            v = self.vessel.variant.get(out)
            if v in ("sbg", "novatel", "sbg_wassp"):  # sans variante : écarté (la phrase reste dans le brut)
                s["heave"].add(t, -h if v == "sbg" else h)
                self._sample(key, "heave", 0, t)

    def snapshot(self):
        return dict(self.sel)


def compute(rows, cfg=None, rate=1.0):
    """Sondes de la recette « direct » ; cfg : réglages de la recette 0.2 (None : capture de T04, sans correction)."""
    vessel = Vessel(cfg) if cfg is not None else None
    nav = Nav(vessel) if vessel else None
    fixes = []  # dicts : t, tod, lat, lon, fix, gga, rmcV, dr, cog, sog, sel
    dr_start = None
    soundings = []
    dbt_ok = 0
    for t, out, b in rows:
        if not checksum_ok(b):
            continue
        addr, f = fields(b)
        kind = addr[2:]
        if nav is not None and out == "gnss0183" and kind in ("RMC", "GGA"):
            sel = nav.snapshot()  # sources telles qu'elles sont à l'arrivée de cette position
        if nav is not None and not (kind in ("RMC", "GGA", "DPT", "DBT", "VTG") or addr == "PHBSIM"):
            a = attitude(addr, f)
            if a is not None:
                nav.add(out, addr, ns(t), a)
            continue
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
                fx = {"t": t, "tod": tod, "lat": lat, "lon": lon, "fix": 0, "gga": False, "rmcV": False,
                      "cog": None, "sog": None, "sel": sel if nav is not None else None}
                fixes.append(fx)
            if kind == "GGA":
                fx["fix"] = int(f[5])
                fx["gga"] = True
                fx["sats"] = int(f[6]) if len(f) > 6 and f[6].isdigit() else None
                fx["hdop"] = num(f[7]) if len(f) > 7 else None
            else:
                mode = MODE.get(f[11], -1) if len(f) > 11 else -1
                if not fx["gga"]:
                    fx["fix"] = mode if mode >= 0 else (1 if f[1] == "A" else 0)
                fx["rmcV"] = f[1] != "A"
                if len(f) > 7 and num(f[6]) is not None and num(f[7]) is not None:
                    fx["sog"], fx["cog"] = num(f[6]) * KN, num(f[7]) % 360.0
            if fx["fix"] == 6:
                if dr_start is None:
                    dr_start = fx["t"]
            else:
                dr_start = None
            fx["dr"] = dr_start if fx["fix"] == 6 else None
            gnss.dr_chain(fixes[-2] if len(fixes) > 1 else None, fx)  # thu de l'estime du récepteur (0.7)
        elif out == "sonde0183" and kind == "DPT":
            d = float(f[0])
            off = float(f[1]) if len(f) > 1 and f[1] else None
            imm, lever = vessel.sounder(out, addr[:2]) if vessel else (None, (0.0, 0.0, 0.0))
            if imm is not None:
                soundings.append((t, d + imm, False, lever, d))
            elif off is not None and off > 0:
                soundings.append((t, d + off, False, lever, d))
            else:
                soundings.append((t, d, True, lever, d))
        elif out == "sonde0183" and kind == "DBT":
            dbt_ok += 1

    def state(fx, t):
        st = 0
        if fx["fix"] in (0, 7):
            st = 2
        elif fx["fix"] == 6:
            st = 2 if t - fx["dr"] > DR_MAX else 1
        if fx["rmcV"] or gnss.weak(fx):
            st = max(st, 1)
        return st

    times = [x["t"] for x in fixes]
    res = []
    for t, z, doubtful, lever, dpt in soundings:
        draft_known = not doubtful  # immersion inconnue : profondeur sous le transducteur, tvu inconnue (0.9)
        i = bisect.bisect_left(times, t)
        f2 = fixes[i] if i < len(fixes) else None
        f1 = fixes[i - 1] if i > 0 else None
        if f2 is not None and f2["t"] == t:
            f1 = f2
        w = 0.0
        v = 0.0
        nearest = False  # position la plus proche faute de positions encadrantes : thu inconnue (recette 0.7)
        hb = None  # estime de HydroBridge (recette 0.6, tools/gnss_rules.py)
        if f1 and f2:
            if f2["t"] - f1["t"] <= MAX_GAP:
                a, b = f1, f2
                w = 0.0 if f2["t"] == f1["t"] else (t - f1["t"]) / (f2["t"] - f1["t"])
                if f2["t"] > f1["t"]:
                    v = max(abs(f2["lat"] - f1["lat"]), abs(f2["lon"] - f1["lon"])) / (f2["t"] - f1["t"])
            elif (hb := gnss.dead_reckon(fixes, i, t, 1.0, rate=rate)) is None:
                a = b = f1 if t - f1["t"] <= f2["t"] - t else f2
                doubtful = nearest = True
        elif f1:
            hb = gnss.dead_reckon(fixes, i, t, 1.0, rate=rate)
            if hb is None:
                if t - f1["t"] > MAX_GAP:
                    continue
                a = b = f1
                doubtful = nearest = True
        else:
            if f2["t"] - t > MAX_GAP:
                continue
            a = b = f2
            doubtful = nearest = True
        if hb is not None:
            a = b = fixes[hb[2]]
            lat, lon = hb[0], hb[1]
            st, worst = max(state(a, t), gnss.dr_state(a, t, DR_MAX)), {"fix": 6}
        else:
            lat = a["lat"] + w * (b["lat"] - a["lat"])
            lon = a["lon"] + w * (b["lon"] - a["lon"])
            sa, sb = state(a, t), state(b, t)
            st = max(sa, sb)
            worst = b if sb > sa else a
        if doubtful:
            st = max(st, 1)
        lever_h, with_heading, with_heave, with_att = 0.0, False, False, False
        if vessel is not None:
            sel = f2["sel"] if f2 is not None else nav.snapshot()
            lat, lon, z, lever_h, with_heading, with_heave, with_att = correct(nav, sel, fixes, ns(t), z, lever,
                                                                               lat, lon, a, b, w)
        thu = gnss.sounding_thu(a, b, hb, nearest, lever_h, with_heading, rate=rate)
        tvu = tvu_rules.sounding_tvu(z, draft_known, with_heave, with_att, lever)
        res.append((t, z, lat, lon, st, worst["fix"], v, dpt, thu, tvu))
    return res, dbt_ok, dr_starts(fixes)


def heading(nav, key, fixes, t, a, b, w):
    """Cap au temps t (ns) : compas, sinon route fond des positions qui encadrent, sinon dernier cap connu."""
    s = nav.series[key]["heading"] if key else None
    if s is not None:
        h = s.interp(t, True)
        if h is not None:
            return h
    if a["cog"] is not None and b["cog"] is not None and a["sog"] >= COG_MIN_MS and b["sog"] >= COG_MIN_MS:
        d = (b["cog"] - a["cog"] + 180.0) % 360.0 - 180.0
        return (a["cog"] + w * d) % 360.0
    best = s.last(t) if s is not None else None
    for fx in reversed(fixes):
        tf = ns(fx["t"])
        if tf > t:
            continue
        if fx["cog"] is not None and fx["sog"] >= COG_MIN_MS:
            if best is None or tf > best[0]:
                best = (tf, fx["cog"])
            break
    return best[1] if best is not None and t - best[0] <= HOLD_NS else None


def correct(nav, sel, fixes, t, z, lever, lat, lon, a, b, w):
    """Corrections navire d'une sonde (recette 0.2) : position de l'empreinte, z, bras de levier horizontal (m) et
    cap appliqué (thu, recette 0.7)."""
    use = nav.vessel.use
    ox, oy, oz = lever
    anyoff = ox != 0 or oy != 0 or oz != 0
    hdg = heading(nav, sel["heading"], fixes, t, a, b, w) if anyoff and use["heading"] else None
    roll = pitch = None
    if anyoff and use["attitude"] and sel["attitude"]:
        s = nav.series[sel["attitude"]]
        roll, pitch = s["roll"].interp(t, False), s["pitch"].interp(t, False)
    heave = None
    if use["heave"] and sel["heave"]:
        heave = nav.series[sel["heave"]]["heave"].interp(t, False)
    att = roll is not None or pitch is not None
    r, p = math.radians(roll or 0.0), math.radians(pitch or 0.0)
    # Ry(tangage)·Rx(roulis)·décalage : plan horizontal (avant, tribord) et vertical vers le bas
    x = math.cos(p) * ox + math.sin(p) * math.sin(r) * oy + math.sin(p) * math.cos(r) * oz
    y = math.cos(r) * oy - math.sin(r) * oz
    d = -math.sin(p) * ox + math.cos(p) * math.sin(r) * oy + math.cos(p) * math.cos(r) * oz
    if att:
        z += d - oz
    if heave is not None:
        z -= heave
    if (x != 0 or y != 0) and hdg is not None:
        h = math.radians(hdg)
        lat, lon = shift(lat, lon, math.cos(h) * x - math.sin(h) * y, math.sin(h) * x + math.cos(h) * y)
    return lat, lon, f32(z), math.hypot(x, y), hdg is not None, heave is not None, att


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
        "# t_sim_s\tz_m\tlat\tlon\tq\tfix\tv\tthu_m\ttvu_m",
    ]
    for t, z, lat, lon, st, fx, v, _, thu, tvu in res:
        lines.append("%.3f\t%.3f\t%.9f\t%.9f\t%d\t%d\t%.9f\t%s\t%s" % (t, z, lat, lon, st, fx, v, gnss.thu_text(thu),
                                                                   tvu_rules.tvu_text(tvu)))
    return "\n".join(lines) + "\n"


def case_text(name, res, dbt_ok, drs) -> str:
    capture, _, cfg = CASES[name]
    lines = [
        "# OpenBathy - sondes attendues de la recette « direct » 0.9 (données SIMULÉES), tools/c2_expected.py --cas "
        + name,
        "# capture tests/hydrobridge/data/%s ; flux DPT du sondeur sonde0183 ; corrections navire" % capture,
        "# reglages\t%s" % json.dumps(cfg, ensure_ascii=False, sort_keys=True, separators=(",", ":")),
        "# dbt_ok\t%d" % dbt_ok,
        "# dr_start_s\t%s" % ",".join("%.3f" % x for x in drs),
        "# t_sim_s\tz_m\tlat\tlon\tq\tfix\tv\tthu_m\ttvu_m",
    ]
    for t, z, lat, lon, st, fx, v, _, thu, tvu in res:
        lines.append("%.3f\t%.4f\t%.9f\t%.9f\t%d\t%d\t%.9f\t%s\t%s" % (t, z, lat, lon, st, fx, v, gnss.thu_text(thu),
                                                                   tvu_rules.tvu_text(tvu)))
    return "\n".join(lines) + "\n"


def load_truth(path):
    cols = None
    rows = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if line.startswith("# t_sim\t"):
                cols = line[2:].split("\t")
            elif line and not line.startswith("#"):
                rows.append(dict(zip(cols, line.split("\t"))))
    return rows


def north_east(lat1, lon1, lat2, lon2):
    """Composantes nord / est (m) de 1 vers 2, plan tangent local (rayons de courbure WGS84)."""
    a, e2 = 6378137.0, 6.69437999014e-3
    phi = math.radians((lat1 + lat2) / 2)
    w = 1 - e2 * math.sin(phi) ** 2
    n = math.radians(lat2 - lat1) * a * (1 - e2) / w ** 1.5
    e = math.radians(lon2 - lon1) * a / math.sqrt(w) * math.cos(phi)
    return n, e


def truth_compare(name, rows, truth_path) -> int:
    """Écarts à la vérité de HydroSim avant / après corrections ; 0 si les seuils (THRESHOLDS) sont tenus."""
    cfg = CASES[name][2]
    after, _, _ = compute(rows, cfg)
    before_cfg = json.loads(json.dumps(cfg))
    for snd in before_cfg["sounders"]:
        snd["offset_m"] = [0.0, 0.0, 0.0]
    before_cfg["attitude"] = {"heading": "none", "attitude": "none", "heave": "none"}
    before, _, _ = compute(rows, before_cfg)
    pings = [p for p in load_truth(truth_path) if not p["outlier"]]
    tp = [float(p["t_sim"]) for p in pings]

    def reference(t, dpt):
        """Ping de la sonde (dernier ping avant t de même portée) ; transducteur vrai interpolé au temps t."""
        i = bisect.bisect_right(tp, t) - 1
        while i >= 0 and t - tp[i] < 1.0 and abs(round(float(pings[i]["measured_m"]), 2) - dpt) > 0.006:
            i -= 1
        if i < 0 or t - tp[i] >= 1.0 or i + 1 >= len(pings):
            return None
        p, q = pings[i], pings[i + 1]
        w = (t - tp[i]) / (tp[i + 1] - tp[i])
        lerp = lambda k: float(p[k]) + w * (float(q[k]) - float(p[k]))  # noqa: E731
        return (lerp("transducer_lat"), lerp("transducer_lon"), lerp("transducer_down_m") + float(p["measured_m"]),
                p)

    st = {k: {"h": [], "x": [], "l": [], "v": []} for k in ("before", "after")}
    axis, axis_pred = [], []
    n = 0
    for (tb, zb, latb, lonb, qb, _, _, dpt, *_), (ta, za, lata, lona, qa, *_) in zip(before, after):
        if qa != 0 or qb != 0:
            continue
        ref = reference(ta, dpt)
        if ref is None:
            continue
        n += 1
        rlat, rlon, rz, ping = ref
        h = math.radians(float(ping["heading_deg"]))
        for k, (lat, lon, z) in (("before", (latb, lonb, zb)), ("after", (lata, lona, za))):
            dn, de = north_east(rlat, rlon, lat, lon)
            st[k]["h"].append(math.hypot(dn, de))
            st[k]["l"].append(dn * math.cos(h) + de * math.sin(h))
            st[k]["x"].append(-dn * math.sin(h) + de * math.cos(h))
            st[k]["v"].append(z - rz)
        tilt = math.acos(math.cos(math.radians(float(ping["roll_deg"]))) *
                         math.cos(math.radians(float(ping["pitch_deg"]))))
        axis.append(math.hypot(*north_east(lata, lona, float(ping["footprint_lat"]), float(ping["footprint_lon"]))))
        axis_pred.append(float(ping["measured_m"]) * math.tan(tilt))

    def rms(v):
        return math.sqrt(sum(x * x for x in v) / len(v)) if v else 0.0

    def amax(v):
        return max(map(abs, v), default=0.0)

    def mean(v):
        return sum(v) / len(v) if v else 0.0

    b, a = st["before"], st["after"]
    T = THRESHOLDS
    print("vérité %s : %d sondes comparées (état bon, pings non aberrants)" % (name, n))
    for label, k in (("avant", b), ("après", a)):
        print("  %s : horizontal %.3f / %.3f m (long de la route moyenne %+.3f, travers %.3f / %.3f m) ; "
              "vertical %.3f / %.3f m (moyenne %+.3f) [moyenne quadratique / max]" %
              (label, rms(k["h"]), amax(k["h"]), mean(k["l"]), rms(k["x"]), amax(k["x"]), rms(k["v"]), amax(k["v"]),
               mean(k["v"])))
    print("  seuils après : travers %.2f / %.2f m, horizontal %.2f / %.2f m, vertical %.2f / %.2f m ; avant : "
          "horizontal >= %.2f m" % (T["x_rms"], T["x_max"], T["h_rms"], T["h_max"], T["v_rms"], T["v_max"],
                                    T["h_before_min"]))
    print("  empreinte de l'axe incliné (information) : écart moyen %.3f m, profondeur x tan(inclinaison) moyen %.3f m"
          % (mean(axis), mean(axis_pred)))
    ok = (n >= 100 and rms(a["x"]) <= T["x_rms"] and amax(a["x"]) <= T["x_max"] and rms(a["h"]) <= T["h_rms"] and
          amax(a["h"]) <= T["h_max"] and rms(a["v"]) <= T["v_rms"] and amax(a["v"]) <= T["v_max"] and
          rms(b["h"]) >= T["h_before_min"] and rms(b["v"]) > rms(a["v"]))
    print("  " + ("seuils tenus" if ok else "SEUILS DÉPASSÉS"))
    return 0 if ok else 1


def compare(res, path) -> int:
    got = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            c = line.rstrip("\n").split("\t")
            got.append((float(c[0]), float(c[1]), float(c[2]), float(c[3]), int(c[4]), int(c[5]),
                        None if len(c) < 7 or c[6] == "-" else float(c[6]),
                        None if len(c) < 8 or c[7] == "-" else float(c[7])))
    got.sort()
    bad = 0
    if len(got) != len(res):
        print("nombre de sondes : %d reçues, %d attendues" % (len(got), len(res)))
        bad += 1
    for i, (g, e) in enumerate(zip(got, res)):
        t, z, lat, lon, q, fx, thu, tvu = g
        et, ez, elat, elon, eq, efx = e[:6]
        ethu, etvu = e[8], e[9]
        # thu, tvu : au mm dans les messages (contrat C2 § 4.3) ; inconnues des deux côtés ou à 0,6 mm près
        thu_ok = (thu is None) == (ethu is None) and (thu is None or abs(thu - ethu) <= 6e-4)
        tvu_ok = (tvu is None) == (etvu is None) and (tvu is None or abs(tvu - etvu) <= 6e-4)
        if abs(t - et) > 1e-3 or abs(z - ez) > 1e-3 or abs(lat - elat) > 1e-7 or abs(lon - elon) > 1e-7 or \
                q != eq or fx != efx or not thu_ok or not tvu_ok:
            if bad < 20:
                print("sonde %d : t %.4f / %.4f  z %.3f / %.3f  lat %.8f / %.8f  lon %.8f / %.8f  état %d / %d  "
                      "fix %d / %d  thu %s / %s  tvu %s / %s" % (
                          i, t, et, z, ez, lat, elat, lon, elon, q, eq, fx, efx, gnss.thu_text(thu),
                          gnss.thu_text(ethu), tvu_rules.tvu_text(tvu), tvu_rules.tvu_text(etvu)))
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
    ap.add_argument("--cas", choices=sorted(CASES), default=None, help="recette 0.2 : capture et réglages du cas")
    ap.add_argument("--verite", default=None, help="vérité réduite de HydroSim (avec --cas)")
    a = ap.parse_args()
    if a.cas:
        capture, out, cfg = CASES[a.cas]
        rows = load(os.path.join(DATA, capture))
        if a.verite:
            return truth_compare(a.cas, rows, a.verite)
        res, dbt_ok, drs = compute(rows, cfg)
        t = case_text(a.cas, res, dbt_ok, drs)
        path = os.path.join(DATA, out)
        if a.check:
            with open(path, encoding="utf-8", newline="") as f:
                same = f.read() == t
            print("%s : %d sondes, %s" % (out, len(res), "reproduit" if same else "DIFFÉRENT"))
            return 0 if same else 1
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(t)
        print("%s : %d sondes écrites" % (path, len(res)))
        return 0
    rate = 1.0
    if a.compare:  # rejeu cadencé (hydrobridge_ws) : accélération lue dans l'entête de recu.tsv
        with open(a.capture, encoding="utf-8") as f:
            for line in f:
                if line.startswith("# temps : réception réelle × "):
                    rate = float(line.split("× ")[1].split(",")[0])
                    break
    res, dbt_ok, drs = compute(load(a.capture), rate=rate)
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
