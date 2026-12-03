#!/usr/bin/env python3
# OpenBathy - outils : modèle d'horloge et latences, calcul indépendant pour les essais de HydroBridge (T10)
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
"""Calcule, indépendamment du code C++ de HydroBridge, les sondes que la recette « direct » 0.4 doit produire à
partir de la capture tests/hydrobridge/data/hydrosim_n2k_t10.tsv (données SIMULÉES ; consigne T10, A-VALIDER Q37).

Capture (set_t10.json) : celle de T09 (HS75 à l'adresse 10 et DST810 à l'adresse 35 sur une dorsale NMEA 2000 lue
par trois passerelles, DST810 aussi en NMEA 0183 sur sonde0183) avec gigue de latence (DST810 0,2 ± 0,02 s, HS75
0,05 ± 0,005 s), horloge du HS75 décalée de +0,25 s et dérivant de 50 ppm, saut de −2 s de cette horloge à 110 s,
HS75 coupé de 30 à 36 s, estime de 60 à 90 s.

Horloge du PC de l'essai (comme l'essai C++ hydrobridge_recette_t10_*) : heure de réception = temps simulé (ms) en
ns, heure monotone = r + (r // 10⁶) × PC_DRIFT_PPM, heure du PC = début + PC_OFFSET + heure monotone.

Règles de la recette 0.4 (réglages : SETTINGS, latences de Q37 b, c) :
- repères d'horloge : PGN 126992 et 129029 du HS75 (heure GNSS + latence de la connexion n2k) ; écart
  d = réception − heure ; source unique (connexion × adresse) ; segment : enveloppe basse (plus petit d) des repères
  reçus dans les 30 s qui finissent au dernier repère reçu au plus tard à l'instant demandé ; repère à plus de
  0,5 s de l'estimation : en attente, 3 repères de suite concordants (à 0,5 s de leur minimum) ouvrent un nouveau
  segment (saut noté), sinon écartés ;
- instant d'une mesure (heure de la recette, ns) : 129029 = heure GNSS + d (modèle à sa réception) si
  |réception − latence − instant| ≤ 0,5 s, sinon réception − latence ; 129025 = réception − retard du dernier
  129029 ; cap 127250, assiette 127257, pilonnement 127252 = réception − latence de la connexion ; sondes (128267,
  DPT) = réception − latence du sondeur ; mesure plus ancienne que la précédente de la même série : écartée ;
- heure d'une sonde = instant − d, d connu juste avant sa réception ; dans les 10 premières secondes, avant tout
  repère : d du premier segment s'il commence au plus 3 s après sa réception ; sinon heure du PC ;
- position, état, corrections navire : règles de la recette 0.3 (n2k_expected.py) sur ces instants ; une sonde
  prend la position suivante si elle est reçue moins de 3 s après son instant (sinon elle est résolue sans elle,
  comme la recette qui ne l'attend pas plus) ; la recette résout une sonde dès que cette position est reçue : une
  route fond (129026) rattachée à une position n'y sert que si elle est reçue avant (cas des premières sondes,
  mesurées avant le premier cap) ; ordre G5 : une sonde dont l'heure recule dans son flux est écartée.

  t10_expected.py                  écrit tests/hydrobridge/data/hydrosim_c2_attendu_t10.tsv
  t10_expected.py --check          vérifie qu'il est reproduit (ctest hydrobridge_t10_attendu)
  t10_expected.py --compteurs F    compare l'horloge et les compteurs écrits par l'essai C++ (--compteurs)
  t10_expected.py --verite V       comparaison à la vérité de HydroSim avant (recette 0.3 : heure du PC, latences
                                   nulles) / après (0.4) ; seuils et raisons : THRESHOLDS
"""

from __future__ import annotations

import argparse
import bisect
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I : le dossier du script n'est pas dans le chemin
import c2_expected as c2  # noqa: E402
import n2k_expected as n2k  # noqa: E402

DATA = c2.DATA
CAPTURE = os.path.join(DATA, "hydrosim_n2k_t10.tsv")
OUT = os.path.join(DATA, "hydrosim_c2_attendu_t10.tsv")
SET = os.path.join(DATA, "set_t10.json")
NS = c2.NS
START_NS = 1795687200 * NS  # 2026-11-26T10:00:00Z
PC_OFFSET_NS = 2100000000   # horloge du PC en avance de 2,1 s (exemple de Q37 a)
PC_DRIFT_PPM = 30           # et rapide de 30 ppm

WINDOW_NS = 30 * NS
TOL_NS = NS // 2
CONFIRM = 3
CLOCK_START_NS = 10 * NS
POS_WAIT_NS = 3 * NS
MAX_GAP_NS = 3 * NS
DR_MAX_NS = 10 * NS

# Réglages (fragment de hydrobridge.json relu par l'essai C++) : géométrie de T09, latences de set_t10.json
SETTINGS = {
    "connections": [{"name": "n2k", "port": 1457, "format": "yd_raw", "latency_s": 0.05},
                    {"name": "sonde0183", "port": 10112}],
    "sounders": [{"key": "n2k/35", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8], "latency_s": 0.2},
                 {"key": "sonde0183/SD", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8],
                  "latency_s": 0.2}]}

# Comparaison à la vérité (sondes d'état « bon », pings non aberrants ; référence : le ping de la sonde, au temps de
# sa mesure). Seuils après la recette 0.4 (moyenne quadratique / max) et leurs raisons :
# - le long de la route 0,10 / 0,35 m : gigue de la latence du DST810 (σ 0,02 s × 3,1 m/s ≈ 0,06 m ; maximum : 5 σ,
#   0,1 s ≈ 0,31 m ; mesuré 0,28 s de latence au lieu de 0,2 s pour un ping, 3,8 σ) non corrigible par un réglage ;
#   enveloppe basse des repères biaisée par la gigue du HS75 (≈ −0,01 s, 0,03 m) ; bruit GNSS 0,03 m ;
# - horizontal 0,15 / 0,35 m : en plus, travers de T08 (0,05 / 0,12 m) ;
# - vertical 0,10 / 0,25 m : comme T08 (enfoncement dynamique de HydroSim ≈ 0,05 m, pilonnement 0,03 m) ;
# - heure 0,04 / 0,10 s par rapport à l'heure GNSS vraie de la mesure (horloge du HS75 : décalage, dérive, saut),
#   hors des 3 s qui suivent le saut (sondes datées par l'ancien segment avant sa confirmation) ;
# - avant (recette 0.3 : heure du PC, latences nulles) : le long de la route au moins 0,4 m (latence 0,2 s × 3,1 m/s)
#   et heure à plus de 1,5 s (horloge du PC à +2,1 s) : sinon la comparaison ne prouverait rien.
# Information seulement : écart vertical équivalent sur le fond en pente (pente locale le long de la route tirée de
# la vérité × écart le long de la route).
THRESHOLDS = {"l_rms": 0.10, "l_max": 0.35, "h_rms": 0.15, "h_max": 0.35, "v_rms": 0.10, "v_max": 0.25,
              "t_rms": 0.04, "t_max": 0.10, "l_before_min": 0.4, "t_before_min": 1.5}


def mono(r):
    return r + (r // 1000000) * PC_DRIFT_PPM


class Clock:
    """Modèle d'horloge : segments d'enveloppe basse (règles en tête du script)."""

    def __init__(self):
        self.segs = []   # [début, [(réception, d)]]
        self.cand = []
        self.src = None
        self.last = 0
        self.marks = 0
        self.rejected = 0
        self.jumps = []  # (heure GNSS, saut ns)

    @staticmethod
    def est(seg, asof):
        ms = [m for m in seg[1] if m[0] <= asof]
        if not ms:
            return None
        lo = ms[-1][0] - WINDOW_NS
        return min(d for r, d in ms if r >= lo)

    def offset(self, asof):
        for seg in reversed(self.segs):
            if seg[0] <= asof:
                return self.est(seg, asof)
        return None

    def first(self):
        if not self.segs:
            return None
        return self.segs[0][0], self.est(self.segs[0], self.segs[0][0])

    def mark(self, src, recv, g):
        if self.src is not None and src != self.src:
            return  # une seule source dans la capture
        m = (recv, recv - g)
        self.last = recv
        if self.src is None:
            self.src = src
            self.segs.append([recv, [m]])
            self.marks += 1
            return
        cur = self.segs[-1]
        e = self.est(cur, recv)
        if abs(m[1] - e) <= TOL_NS:
            self.rejected += len(self.cand)
            self.cand = []
            cur[1].append(m)
            self.marks += 1
            return
        if self.cand and abs(m[1] - min(d for _, d in self.cand)) > TOL_NS:
            self.rejected += len(self.cand)
            self.cand = []
        self.cand.append(m)
        if len(self.cand) < CONFIRM:
            return
        new = [recv, list(self.cand)]
        self.jumps.append((g, e - self.est(new, recv)))
        self.segs.append(new)
        self.marks += len(self.cand)
        self.cand = []


def latency(cfg):
    conn = {c["name"]: round(c.get("latency_s", 0.0) * 1e9) for c in cfg["connections"]}
    snd = {s["key"]: round(s.get("latency_s", 0.0) * 1e9) for s in cfg["sounders"]}
    return conn, snd


def compute(rows, gateway="yd", cfg=None, gnss_clock=True, pc_offset=PC_OFFSET_NS):
    """Sondes (t_us depuis le début, z, lat, lon, état, fix, sondeur, profondeur, réception (s simulées), sans cap) dans l'ordre
    (sondeur, temps) ; horloge ; compteurs."""
    cfg = SETTINGS if cfg is None else cfg
    vessel = c2.Vessel(cfg)
    lat_conn, lat_snd = latency(cfg)
    lc = lat_conn.get("n2k", 0)
    clock = Clock()
    cnt = {"system_time": 0, "clock_fallback": 0, "time_backwards": 0}
    fixes = []      # t (instant), recv, lat, lon, fix, cog, sog
    quality = None
    lag29 = None
    series = {k: c2.Series() for k in ("heading", "roll", "pitch", "heave")}
    pending = []    # (instant, réception, z, bras de levier, profondeur, sondeur)
    events = [(t, "n2k", m) for t, *m in n2k.messages(rows, gateway)]
    events += [(t, o, b) for t, o, b in rows if o == "sonde0183"]
    events.sort(key=lambda e: e[0])
    first_recv = mono(c2.ns(events[0][0]))

    def measure(recv, g):
        d = clock.offset(recv) if gnss_clock and g is not None else None
        if d is None:
            return recv - lc
        tau = g + d
        if abs(recv - lc - tau) > TOL_NS:
            cnt["clock_fallback"] += 1
            return recv - lc
        return tau

    def add(s, tau, v):
        if s.t and tau < s.t[-1]:
            cnt["time_backwards"] += 1
            return False
        s.add(tau, v)
        return True

    for t, o, m in events:
        recv = mono(c2.ns(t))
        if o == "sonde0183":
            if not c2.checksum_ok(m):
                continue
            addr, f = c2.fields(m)
            if addr[2:] == "DPT":
                d = float(f[0])
                imm, lever = vessel.sounder("sonde0183", addr[:2])
                tau = recv - lat_snd.get("sonde0183/SD", 0)
                pending.append((tau, recv, d + imm, lever, d, "SD", t))
            continue
        pgn, _, src, _, data = m
        v = n2k.decode(pgn, data)
        if v is None:
            continue
        if pgn in (126992, 129029) and v.get("utc_ns") is not None and gnss_clock:
            clock.mark(("n2k", src), recv, v["utc_ns"] + lc)
        if pgn == 129029:
            quality = (v["method"], v["sats"], v["hdop"])
            tau = measure(recv, v["utc_ns"])
            lag29 = recv - tau
            if v["lat"] is not None and v["lon"] is not None:
                if fixes and tau < fixes[-1]["t"]:
                    cnt["time_backwards"] += 1
                else:
                    fixes.append({"t": tau, "recv": recv, "lat": v["lat"], "lon": v["lon"], "fix": v["method"],
                                  "cog": None, "sog": None})
        elif pgn == 129025 and quality is not None:
            tau = recv - (lag29 if lag29 is not None else lc)
            if fixes and tau < fixes[-1]["t"]:
                cnt["time_backwards"] += 1
            else:
                fixes.append({"t": tau, "recv": recv, "lat": v["lat"], "lon": v["lon"], "fix": quality[0],
                              "cog": None, "sog": None})
        elif pgn == 129026 and fixes:
            fx = fixes[-1]
            if fx["cog"] is None and recv - fx["t"] < NS:
                fx["cog"], fx["sog"], fx["cog_recv"] = v["cog"], v["sog"], recv
        elif pgn == 128267 and src == 35:
            imm, lever = vessel.sounder("n2k", "35")
            pending.append((recv - lat_snd.get("n2k/35", 0), recv, v["depth"] + imm, lever, v["depth"], "35", t))
        elif pgn == 127250:
            add(series["heading"], recv - lc, v["heading"])
        elif pgn == 127257:
            if (series["roll"].t and recv - lc < series["roll"].t[-1]) or \
                    (series["pitch"].t and recv - lc < series["pitch"].t[-1]):
                cnt["time_backwards"] += 1
                continue
            if v["roll"] is not None:
                series["roll"].add(recv - lc, v["roll"])
            if v["pitch"] is not None:
                series["pitch"].add(recv - lc, v["pitch"])
        elif pgn == 127252:
            add(series["heave"], recv - lc, v["heave"])
    dr = None
    for fx in fixes:
        dr = (fx["t"] if dr is None else dr) if fx["fix"] == 6 else None
        fx["dr"] = dr

    def state(fx, t):
        if fx["fix"] in (0, 7):
            return 2
        if fx["fix"] == 6:
            return 2 if t - fx["dr"] > DR_MAX_NS else 1
        return 0

    def utc_of(tau, recv):
        if gnss_clock:
            d = clock.offset(recv - 1)
            if d is not None:
                return tau - d, False
            if recv - first_recv < CLOCK_START_NS:
                fs = clock.first()
                if fs is not None and fs[0] <= recv + POS_WAIT_NS:
                    return tau - fs[1], False
        return START_NS + pc_offset + tau, True

    times = [x["t"] for x in fixes]
    res = []
    last_t = {}
    refused = 0
    for tau, recv, z, lever, dep, key, t_rx in pending:
        i = bisect.bisect_left(times, tau)
        f2 = fixes[i] if i < len(fixes) else None
        if f2 is not None and f2["recv"] - tau >= POS_WAIT_NS:
            f2 = None  # reçue trop tard : la recette a résolu la sonde sans elle
        f1 = fixes[i - 1] if i > 0 else None
        if f2 is not None and f2["t"] == tau:
            f1 = f2
        # instant de la résolution : sonde reçue et position suivante reçue (sinon fin de l'attente)
        solved = max(recv, f2["recv"] if f2 is not None else tau + POS_WAIT_NS)

        def cog(fx):
            return fx["cog"] is not None and fx["cog_recv"] <= solved
        w, doubtful = 0.0, False
        if f1 and f2:
            if f2["t"] - f1["t"] <= MAX_GAP_NS:
                a, b = f1, f2
                w = 0.0 if f2["t"] == f1["t"] else (tau - f1["t"]) / (f2["t"] - f1["t"])
            else:
                a = b = f1 if tau - f1["t"] <= f2["t"] - tau else f2
                doubtful = True
        elif f1:
            if tau - f1["t"] > MAX_GAP_NS:
                continue
            a = b = f1
            doubtful = True
        elif f2:
            if f2["t"] - tau > MAX_GAP_NS:
                continue
            a = b = f2
            doubtful = True
        else:
            continue
        lat = a["lat"] + w * (b["lat"] - a["lat"])
        lon = a["lon"] + w * (b["lon"] - a["lon"])
        sa, sb = state(a, tau), state(b, tau)
        st = max(sa, sb, 1 if doubtful else 0)
        worst = b if sb > sa else a
        ox, oy, oz = lever
        hdg = series["heading"].interp(tau, True)
        if hdg is None and cog(a) and cog(b) and min(a["sog"], b["sog"]) >= c2.COG_MIN_MS:
            hdg = (a["cog"] + w * ((b["cog"] - a["cog"] + 180.0) % 360.0 - 180.0)) % 360.0
        if hdg is None:
            hl = series["heading"].last(tau)
            hdg = hl[1] if hl is not None and tau - hl[0] <= c2.HOLD_NS else None
            for fx in reversed(fixes):  # route fond de la dernière position avant la sonde
                if fx["t"] > tau:
                    continue
                if cog(fx) and fx["sog"] >= c2.COG_MIN_MS:
                    if (hl is None or fx["t"] > hl[0]) and tau - fx["t"] <= c2.HOLD_NS:
                        hdg = fx["cog"]
                    break
        roll, pitch = series["roll"].interp(tau, False), series["pitch"].interp(tau, False)
        heave = series["heave"].interp(tau, False)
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
        utc, system = utc_of(tau, recv)
        t_us = utc // 1000
        if key in last_t and t_us < last_t[key]:
            refused += 1
            continue
        last_t[key] = t_us
        if system:
            cnt["system_time"] += 1
        res.append((t_us - START_NS // 1000, c2.f32(z), lat, lon, st, worst["fix"], key, dep, t_rx, hdg is None))
    res.sort(key=lambda s: (s[6], s[0]))
    cnt["refused"] = refused
    return res, clock, cnt


def us_text(us):
    return "%s%d.%06d" % ("-" if us < 0 else "", abs(us) // 1000000, abs(us) % 1000000)


def expected_text(res, clock, cnt) -> str:
    lines = ["# OpenBathy - sondes attendues de la recette « direct » 0.4 (données SIMULÉES), tools/t10_expected.py",
             "# capture tests/hydrobridge/data/hydrosim_n2k_t10.tsv ; flux PGN 128267 (n2k/35) et DPT (sonde0183/SD) ;"
             " horloge du PC +%.1f s, %d ppm" % (PC_OFFSET_NS / 1e9, PC_DRIFT_PPM),
             "# reglages\t" + json.dumps(SETTINGS, separators=(",", ":")),
             "# horloge\trepères %d, écartés %d, sauts %s ; sondes à l'heure du PC %d, mesures datées par leur réception"
             " %d, écartées %d, refusées (ordre) %d" % (
                 clock.marks, clock.rejected, ",".join("%+.4f s" % (j / 1e9) for _, j in clock.jumps),
                 cnt["system_time"], cnt["clock_fallback"], cnt["time_backwards"], cnt["refused"]),
             "# sans_cap\t%d" % sum(1 for s in res if s[9]),
             "# t_s\tz_m\tlat\tlon\tq\tfix\tsondeur"]
    for t, z, lat, lon, st, fx, key, *_ in res:
        lines.append("%s\t%.4f\t%.9f\t%.9f\t%d\t%d\t%s" % (us_text(t), z, lat, lon, st, fx, key))
    return "\n".join(lines) + "\n"


def compare_counters(path, clock, cnt) -> int:
    """Horloge et compteurs de l'essai C++ (--compteurs) comparés au calcul indépendant."""
    got = {}
    jumps = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            c = line.rstrip("\n").split("\t")
            if c[0] == "jump":
                jumps.append((int(c[1]), int(c[2])))
            elif len(c) == 2:
                got[c[0]] = int(c[1])
    fo = clock.offset(clock.last)
    want = {"gnss": 1, "marks": clock.marks, "rejected": clock.rejected, "system_time": cnt["system_time"],
            "clock_fallback": cnt["clock_fallback"], "time_backwards": cnt["time_backwards"],
            "jumps": len(clock.jumps)}
    bad = [k for k, v in want.items() if got.get(k) != v]
    wj = [(g - START_NS, s) for g, s in clock.jumps]
    if jumps != wj:
        bad.append("jump")
    # écart du PC : heure du PC − heure GNSS au dernier repère (le C++ le prend à la dernière phrase reçue : même d)
    pc = START_NS + PC_OFFSET_NS + fo if fo is not None else None
    print("horloge : C++ %s ; attendu %s ; PC - GNSS %+.6f s (attendu %+.6f s)" % (
        {k: got.get(k) for k in want}, want, got.get("pc_minus_gnss_ns", 0) / 1e9, (pc or 0) / 1e9))
    if pc is None or got.get("pc_minus_gnss_ns") != pc:
        bad.append("pc_minus_gnss_ns")
    if bad:
        print("DIFFÉRENT : " + ", ".join(bad))
        return 1
    print("horloge et compteurs identiques")
    return 0


def gnss_clock_error(t_sim, setd):
    """Écart de l'horloge du HS75 (s) au temps simulé t_sim : décalage + dérive + saut programmé."""
    dev = next(d for d in setd["devices"] if d["id"] == "hs75")
    ck = dev.get("clock", {})
    e = float(ck.get("offset_s", 0.0)) + float(ck.get("drift_ppm", 0.0)) * 1e-6 * t_sim
    for f in setd.get("fault_schedule", []):
        if f["kind"] == "clock_shift" and f["device"] == "hs75" and t_sim >= f["t"]:
            e += float(f["value"])
    return e


def truth_compare(rows, path) -> int:
    setd = json.load(open(SET, encoding="utf-8"))
    after, aclock, _ = compute(rows)
    bcfg = json.loads(json.dumps(SETTINGS))
    for c in bcfg["connections"]:
        c.pop("latency_s", None)
    for s in bcfg["sounders"]:
        s.pop("latency_s", None)
    before, _, _ = compute(rows, cfg=bcfg, gnss_clock=False)
    pings = [p for p in c2.load_truth(path) if not p["outlier"]]
    pings.sort(key=lambda p: float(p["t_sim"]))
    tp = [float(p["t_sim"]) for p in pings]
    shift_t = next((f["t"] for f in setd["fault_schedule"] if f["kind"] == "clock_shift"), None)

    def ping_of(recv_s, dep):
        """Ping de la sonde : même profondeur au centimètre, mesuré à 0,1 s près de réception − 0,2 s (latence du
        DST810 ± 5 fois sa gigue ; le ping d'une sonde aberrante, retiré de la vérité, n'est pas remplacé par un autre),
        le plus proche."""
        i = bisect.bisect_right(tp, recv_s)
        best = None
        for k in range(i - 1, -1, -1):
            if recv_s - tp[k] >= 1.0:
                break
            if abs(round(float(pings[k]["measured_m"]), 2) - dep) <= 0.006 and abs(tp[k] - (recv_s - 0.2)) <= 0.1:
                if best is None or abs(tp[k] - (recv_s - 0.2)) < abs(tp[best] - (recv_s - 0.2)):
                    best = k
        return best

    def slope(k):
        """Pente du fond le long de la route au ping k (vérité : pings voisins, empreintes)."""
        for j in (k + 1, k - 1):
            if 0 <= j < len(pings) and abs(tp[j] - tp[k]) > 0.05:
                dn, de = c2.north_east(float(pings[k]["footprint_lat"]), float(pings[k]["footprint_lon"]),
                                       float(pings[j]["footprint_lat"]), float(pings[j]["footprint_lon"]))
                h = math.radians(float(pings[k]["heading_deg"]))
                along = dn * math.cos(h) + de * math.sin(h)
                if abs(along) > 0.05:
                    return (float(pings[j]["seabed_below_surface_m"]) -
                            float(pings[k]["seabed_below_surface_m"])) / along
        return 0.0

    stats = {}
    for label, res in (("avant", before), ("après", after)):
        st = {"h": [], "l": [], "x": [], "v": [], "s": [], "t": [], "tu": []}
        for t_us, z, lat, lon, q, _, key, dep, t_rx, _ in res:
            if q != 0:
                continue
            k = ping_of(t_rx, dep)
            if k is None:
                continue
            p = pings[k]
            dn, de = c2.north_east(float(p["transducer_lat"]), float(p["transducer_lon"]), lat, lon)
            h = math.radians(float(p["heading_deg"]))
            along = dn * math.cos(h) + de * math.sin(h)
            st["h"].append(math.hypot(dn, de))
            st["l"].append(along)
            st["x"].append(-dn * math.sin(h) + de * math.cos(h))
            st["v"].append(z - (float(p["transducer_down_m"]) + float(p["measured_m"])))
            st["s"].append(slope(k) * along)
            tm = tp[k]
            if shift_t is None or not shift_t <= tm < shift_t + 3.0:
                st["t"].append(t_us / 1e6 - (tm + gnss_clock_error(tm, setd)))
            st["tu"].append(t_us / 1e6 - tm)
        stats[label] = st

    rms = lambda a: math.sqrt(sum(e * e for e in a) / len(a)) if a else 0.0  # noqa: E731
    amax = lambda a: max(map(abs, a), default=0.0)  # noqa: E731
    mean = lambda a: sum(a) / len(a) if a else 0.0  # noqa: E731
    print("vérité t10 : sondes d'état bon comparées à leur ping (au temps de sa mesure)")
    for label in ("avant", "après"):
        k = stats[label]
        print("  %s (%d sondes) : le long de la route %.3f / %.3f m (moyenne %+.3f) ; travers %.3f / %.3f m ; "
              "horizontal %.3f / %.3f m ; vertical %.3f / %.3f m (moyenne %+.3f) ; fond en pente %.3f / %.3f m ; "
              "heure / GNSS vraie %.3f / %.3f s (moyenne %+.3f) ; heure / UTC vraie moyenne %+.3f s "
              "[moyenne quadratique / max]" %
              (label, len(k["h"]), rms(k["l"]), amax(k["l"]), mean(k["l"]), rms(k["x"]), amax(k["x"]), rms(k["h"]),
               amax(k["h"]), rms(k["v"]), amax(k["v"]), mean(k["v"]), rms(k["s"]), amax(k["s"]), rms(k["t"]),
               amax(k["t"]), mean(k["t"]), mean(k["tu"])))
    print("  sauts de l'horloge GNSS vus : %s" % ", ".join("%+.3f s à %.1f s" % (s / 1e9, (g - START_NS) / 1e9)
                                                         for g, s in aclock.jumps))
    T = THRESHOLDS
    a, b = stats["après"], stats["avant"]
    ok = (len(a["h"]) >= 300 and rms(a["l"]) <= T["l_rms"] and amax(a["l"]) <= T["l_max"] and
          rms(a["h"]) <= T["h_rms"] and amax(a["h"]) <= T["h_max"] and rms(a["v"]) <= T["v_rms"] and
          amax(a["v"]) <= T["v_max"] and rms(a["t"]) <= T["t_rms"] and amax(a["t"]) <= T["t_max"] and
          rms(b["l"]) >= T["l_before_min"] and rms(b["t"]) >= T["t_before_min"] and rms(a["s"]) < rms(b["s"]) and
          len(aclock.jumps) == 1 and abs(aclock.jumps[0][1] + 2 * NS) < 0.05 * NS)
    print("  seuils après : le long %.2f / %.2f m, horizontal %.2f / %.2f m, vertical %.2f / %.2f m, heure %.2f / "
          "%.2f s ; avant : le long >= %.2f m, heure >= %.1f s ; un saut de -2 s" %
          (T["l_rms"], T["l_max"], T["h_rms"], T["h_max"], T["v_rms"], T["v_max"], T["t_rms"], T["t_max"],
           T["l_before_min"], T["t_before_min"]))
    print("  " + ("seuils tenus" if ok else "SEUILS DÉPASSÉS"))
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--verite", default=None)
    ap.add_argument("--compteurs", default=None)
    a = ap.parse_args()
    rows = c2.load(CAPTURE)
    if a.verite:
        return truth_compare(rows, a.verite)
    res, clock, cnt = compute(rows)
    if a.compteurs:
        return compare_counters(a.compteurs, clock, cnt)
    for g in n2k.GATEWAYS[1:]:
        if compute(rows, g)[0] != res:
            print("passerelle %s : sondes différentes" % g)
            return 1
    if sum(1 for s in res if s[9]) > 2:  # les premières sondes (mesurées avant le premier cap reçu) seulement
        print("sondes sans cap")
        return 1
    text = expected_text(res, clock, cnt)
    n35 = sum(1 for s in res if s[6] == "35")
    print("%d sondes (%d PGN 128267, %d DPT) ; %d repères, %d écartés, sauts %s ; heure du PC %d, datées par leur "
          "réception %d, écartées %d, refusées %d" % (
              len(res), n35, len(res) - n35, clock.marks, clock.rejected,
              [(round((g - START_NS) / 1e9, 3), s / 1e9) for g, s in clock.jumps], cnt["system_time"],
              cnt["clock_fallback"], cnt["time_backwards"], cnt["refused"]))
    if a.check:
        with open(OUT, encoding="utf-8", newline="") as f:
            same = f.read() == text
        print("%s : %s" % (os.path.basename(OUT), "reproduit" if same else "DIFFÉRENT"))
        return 0 if same else 1
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("%s écrit" % OUT)
    return 0


if __name__ == "__main__":
    sys.exit(main())
