#!/usr/bin/env python3
# OpenBathy - outils : qualité GNSS et estime, calcul indépendant pour les essais de HydroBridge (T11)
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
"""Calcule, indépendamment du code C++ de HydroBridge, les sondes que la recette « direct » 0.7 doit produire à
partir de la capture tests/hydrobridge/data/hydrosim_n2k_t11.tsv (données SIMULÉES ; consigne T11, A-VALIDER Q39).

Capture (set_t11.json) : celle de T10b (HS75 à l'adresse 10 et DST810 à l'adresse 35 sur une dorsale NMEA 2000 lue
par trois passerelles, DST810 aussi en NMEA 0183 sur sonde0183) avec un second récepteur, Garmin GPS 19x en NMEA 0183
(sortie gnss0183 : RMC et GGA à 1 Hz, autonome) ; défauts : HS75 en RTK flottant de 15 à 25 s ; HS75 coupé et sortie
du Garmin coupée de 30 à 36 s ; HS75 à l'estime de 60 à 90 s, Garmin de 70 à 80 s ; perte du fix des deux de 100 à
108 s ; saut de −2 s de l'horloge du HS75 à 110 s ; position du HS75 figée de 150 à 160 s ; saut de 50 m du HS75 à
180,05 s (une position). Horloge du PC de l'essai et règles des recettes 0.4 et 0.5 : t10_expected.py.

Règles de la recette 0.6 (écrites d'après A-VALIDER Q39 et le contrat C2 § 2 bis) :
- récepteur = connexion × émetteur (0183) ou adresse (N2K), numéroté dans l'ordre d'apparition (129029, ou
  position 0183 lisible) ; positions : 129029 et 129025 (qualité du dernier 129029) du HS75, RMC et GGA du Garmin
  (même heure du jour : fusionnées, qualité de GGA ; heure différente : deux positions) ; route et vitesse fond :
  129026 rattachée à la dernière position (moins de 1 s, si elle n'en a pas), RMC ; « dernière route et vitesse
  reçues » du récepteur : 129026 et RMC, à leur réception (pour RMC : après les contrôles de sa propre position) ;
- contrôles d'une position, dans l'ordre : figée (à 2 cm de la précédente reçue du récepteur, vitesse de référence
  > 0,5 m/s : max de la dernière vitesse reçue du récepteur, de la vitesse entre ses deux dernières positions
  acceptées différentes, des dernières vitesses des autres récepteurs reçues depuis moins de 3 s) : à la 3e de suite
  et au-delà, écartée et récepteur figé ; saut (position valide, dernière valide acceptée à moins de 3 s, dernière
  vitesse reçue à moins de 3 s) : à plus de max(10 m, 3 × précision) de la position attendue, écartée et comptée ;
  3 écartées concordantes entre elles (même seuil) : acceptées (nouvelle trace) ;
- récepteur valable : dernière position acceptée de code 1 à 5 ou 8 (statut RMC non V), pas figé, reçue depuis au
  plus 1,5 × la médiane basse des intervalles entre ses réceptions des 10 dernières secondes (entre 1 et 3 s ; 3 s
  avec moins de deux réceptions), pas de 129029 sans position de code non valable reçu depuis ; rang RTK fixe (4) >
  RTK flottant (5) > précis (3) > DGNSS (2) > autonome (1, 8) ; à chaque position reçue (acceptée ou non) et à
  chaque 129029 sans position : premier récepteur = meilleur valable, sinon premier vu qui a une position ; suivi non
  valable ⇒ meilleur valable tout de suite ; un autre de meilleur rang depuis 5 s (même récepteur meilleur à chaque
  évaluation) ⇒ changement ; puis positions du récepteur suivi postérieures à la fin de la piste ajoutées à la piste ;
- sondes : interpolées dans la piste telle qu'elle est quand la recette les résout (position suivante entrée dans la
  piste, ou attente de 3 s dépassée) ; estime de HydroBridge : tools/gnss_rules.py.

  t11_expected.py                  écrit tests/hydrobridge/data/hydrosim_c2_attendu_t11.tsv
  t11_expected.py --check          vérifie qu'il est reproduit (ctest hydrobridge_t11_attendu)
  t11_expected.py --compteurs F    compare l'horloge, les compteurs GNSS et les changements de récepteur écrits par
                                   l'essai C++ (--compteurs)
  t11_expected.py --verite V --defauts D
                                   comparaison à la vérité de HydroSim et aux défauts injectés ; seuils : THRESHOLDS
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
import gnss_rules as gnss  # noqa: E402
import tvu_rules  # noqa: E402
import make_nmea_capture as mnc  # noqa: E402
import n2k_expected as n2k  # noqa: E402
import t10_expected as t10  # noqa: E402

DATA = c2.DATA
CAPTURE = os.path.join(DATA, "hydrosim_n2k_t11.tsv")
OUT = os.path.join(DATA, "hydrosim_c2_attendu_t11.tsv")
SET = os.path.join(DATA, "set_t11.json")
NS = c2.NS
START_NS = t10.START_NS
DAY_NS = 86400 * NS
SILENCE_NS = 3 * NS        # horloge : source muette
GNSS_SILENCE_MIN = NS
GNSS_SILENCE_MAX = 3 * NS
BETTER_NS = 5 * NS
MAX_GAP = 3 * NS
KEEP_NS = 120 * NS
RATE_NS = 10 * NS
SAME_M = 0.02
FREEZE_SPEED = 0.5
FREEZE_REPEATS = 3
JUMP_MIN = 10.0
JUMP_FACTOR = 3.0
JUMP_CONFIRM = 3
RANK = {4: 5, 5: 4, 3: 3, 2: 2, 1: 1, 8: 1}
# Signal K (recette 0.10, T12 : règles dans t12_expected.py)
SK_CACHE_NS = NS                 # après le « hello » : valeurs du cache du serveur
# recette 0.11 (A-VALIDER Q44 a) : arrêts du serveur Signal K, valeurs redatées (DirectRecipe.h)
SK_STALL_NS = 250000000          # connexion active muette au-delà : arrêt
SK_BUSY = 20                     # intervalles entre messages gardés (connexion active)
SK_CADENCE = 15                  # intervalles gardés par valeur (cadence)
SK_QUALITY_WAIT_NS = 3 * NS      # position venue de NMEA 2000 sans qualité : code 1 après ce délai
SK_MERGE_NS = 300000000          # « seconde » d'une position venue de NMEA 0183 ; route et vitesse ensemble
RAD_TO_DEG = 180.0 / 3.14159265358979323846
SK_QUALITY = {"no GPS": 0, "GNSS Fix": 1, "DGNSS fix": 2, "Precise GNSS": 3, "RTK fixed integer": 4,
              "RTK float": 5, "Estimated (DR) mode": 6, "Manual input": 7, "Simulator mode": 8}


def t12_time(s):
    """Date ISO 8601 UTC de Signal K (« 2026-11-26T10:00:00.4749Z ») → ns depuis 1970 ; None si illisible."""
    if len(s) < 19 or s[4] != "-" or s[7] != "-" or s[10] not in "T " or s[13] != ":" or s[16] != ":":
        return None
    parts = (s[0:4], s[5:7], s[8:10], s[11:13], s[14:16], s[17:19])
    if not all(x.isdigit() and x.isascii() for x in parts):
        return None
    y, mo, d, h, mi, se = (int(x) for x in parts)
    if not (1 <= mo <= 12 and 1 <= d <= 31 and h <= 23 and mi <= 59 and se <= 60):
        return None
    i, frac, scale = 19, 0, NS
    if i < len(s) and s[i] == ".":
        i += 1
        while i < len(s) and "0" <= s[i] <= "9":
            if scale > 1:
                scale //= 10
                frac += int(s[i]) * scale
            i += 1
    if s[i:] not in ("Z", "z", "+00:00"):
        return None
    import datetime as _dt
    days = (_dt.date(y, mo, 1) - _dt.date(1970, 1, 1)).days + d - 1
    return ((days * 24 + h) * 60 + mi) * 60 * NS + se * NS + frac

# Réglages (fragment de hydrobridge.json relu par l'essai C++) : ceux de T10b et la connexion du Garmin (latence
# 0,1 s, celle du set)
SETTINGS = {
    "connections": [{"name": "n2k", "port": 1457, "format": "yd_raw", "latency_s": 0.05},
                    {"name": "sonde0183", "port": 10112},
                    {"name": "gnss0183", "port": 10113, "latency_s": 0.1}],
    "sounders": [{"key": "n2k/35", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8], "latency_s": 0.05},
                 {"key": "sonde0183/SD", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8],
                  "latency_s": 0.2}]}

# Comparaison à la vérité (sondes comparées à la position vraie du transducteur de leur ping) ; moyenne quadratique /
# maximum de l'écart horizontal par période, et raisons :
# - fix du HS75 en RTK fixe : comme T10 (0,15 m), maximum 0,6 m : au début de la position figée, les deux
#   premières répétitions servent avant que la troisième la fasse reconnaître (0,2 s × 3,1 m/s ≈ 0,6 m ; mesuré
#   0,54 m à 150,35 s, sinon 0,33 m au plus) ; en RTK flottant (gnss_modes, σ 0,2 m par axe, erreur
#   lente) : 0,4 / 0,8 m ;
# - fix du Garmin (autonome, σ 1,5 m par axe, erreur lente) : 4 / 8 m (≈ 2,5 σ horizontal, et l'erreur lente
#   n'est pas moyennée sur la durée de l'essai) ;
# - estime du récepteur (Garmin, 10 s, route et vitesse figées du Garmin, σ 1,5 m au départ) : 6 / 10 m ;
# - estime de HydroBridge (6 et 8 s en ligne droite, route et vitesse du HS75) : 0,5 / 1,5 m (route 129026 σ 0,2°,
#   vitesse σ 0,02 m/s : 8 s × 3 m/s × 0,0035 ≈ 0,1 m ; mouvement de lacet de 1° sur 12 s) ;
# - aucune sonde d'état « bon » à plus de 10 m (saut de 50 m et position figée écartés).
THRESHOLDS = {"hs75": (0.15, 0.6), "hs75_float": (0.4, 0.8), "gps19x": (4.0, 8.0), "dr_rx": (6.0, 10.0), "dr_hb": (0.5, 1.5), "good_max": 10.0}
# thu (recettes 0.7 et 0.8, A-VALIDER Q39 e, Q40 a) : au plus 5 % des sondes dont l'erreur horizontale dépasse thu,
# contrôlé pour chaque période. En 0.7 (RTK fixe 0,05 m, sans terme de temps) : 34 % en RTK fixe, 7 % à l'estime de
# HydroBridge ; en 0.8 (RTK fixe 0,10 m, + vitesse × 0,02 s) : 1,0 % et 0 %.
THU_OVER_MAX = 0.05
THU_CHECKED = ("hs75", "hs75_float", "gps19x", "dr_rx", "dr_hb")
# tvu (recette 0.9, A-VALIDER Q41 e) : au plus 5 % des sondes dont l'erreur verticale (z − fond sous la surface de la
# vérité) dépasse tvu, contrôlé pour chaque sondeur, pilonnement appliqué et non appliqué (réglage « ne pas corriger »)
TVU_OVER_MAX = 0.05
EDGE_BEFORE = 1.3   # s : sondes à l'estime avant le début d'une période sans fix (entre la dernière position valide et la première à l'estime du Garmin : 1 Hz)
EDGE_AFTER = 1.3    # s : et après sa fin (première position valable du Garmin : 1 Hz, latence 0,1 s)


class Clock(t10.Clock):
    """Modèle d'horloge de t10_expected.py, avec le changement de source : une autre source n'est prise que si la
    source suivie s'est tue plus de 3 s (nouveau segment ; saut noté si l'écart change de plus de 0,5 s)."""

    def __init__(self):
        super().__init__()
        self.lastsrc = 0

    def open_segment(self, start, marks, g, changed):
        dold = self.offset_seg(start) if self.segs else None
        new = [start, list(marks)]
        dnew = self.est(new, start)
        if dold is not None and (not changed or abs(dold - dnew) > t10.TOL_NS):
            self.jumps.append((g, dold - dnew))
        self.segs.append(new)

    def offset_seg(self, asof):
        return self.est(self.segs[-1], asof)

    def mark(self, src, recv, g):
        same = src == self.src
        if not same and self.src is not None and recv - self.lastsrc <= SILENCE_NS:
            return
        m = (recv, recv - g)
        self.lastsrc = recv
        self.last = recv
        if not same:
            changed = self.src is not None
            self.src = src
            self.rejected += len(self.cand)
            self.cand = []
            self.open_segment(recv, [m], g, changed)
            self.marks += 1
            return
        cur = self.segs[-1]
        e = self.est(cur, recv)
        if abs(m[1] - e) <= t10.TOL_NS:
            self.rejected += len(self.cand)
            self.cand = []
            cur[1].append(m)
            self.marks += 1
            return
        if self.cand and abs(m[1] - min(d for _, d in self.cand)) > t10.TOL_NS:
            self.rejected += len(self.cand)
            self.cand = []
        self.cand.append(m)
        if len(self.cand) < t10.CONFIRM:
            return
        cand, self.cand = self.cand, []
        self.marks += len(cand)
        self.open_segment(recv, cand, g, False)


class EvSeries(t10.GapSeries):
    """Série de t10_expected.py qui garde l'événement (ligne de la capture) d'arrivée de chaque mesure."""

    def __init__(self, st):
        super().__init__(True)
        self.st, self.ev = st, []

    def add(self, t, v):
        super().add(t, v)
        self.ev.append(self.st["ev"])

    def ready(self, tau):
        """Événement où la recette dispose de la mesure qui suit tau (attente de la mesure suivante), -1 sinon."""
        i = bisect.bisect_left(self.t, tau)
        if i < len(self.t) and self.t[i] == tau:
            return self.ev[i]
        if 0 < i < len(self.t) and tau - self.t[i - 1] <= self.gap(i - 1):
            return self.ev[i]
        return -1


class Rx:
    def __init__(self, rid, name):
        self.id, self.name = rid, name
        self.fixes = []
        self.last_recv = 0
        self.recvs = []
        self.dr = None
        self.cog = self.sog = None
        self.vel_recv = 0
        self.ref = None
        self.cand = []
        self.last_pos = None
        self.moving = -1.0
        self.same = 0
        self.frozen = False
        self.lost = -1
        self.tod_seen = None
        self.tod_acc = False
        self.quality = None
        self.lag29 = None
        self.sk = [0, None, None]  # Signal K (T12) : dernière qualité reçue (code, satellites, HDOP)


accuracy = gnss.accuracy


def dist(lat0, lon0, lat1, lon1):
    n, e = gnss.offset(lat0, lon0, lat1, lon1)
    return math.sqrt(n * n + e * e)


def compute(rows, gateway="yd", cfg=None, sk_events=None):
    """Sondes (t_us depuis le début, z, lat, lon, état, fix, sondeur, profondeur, réception (s), estime 0 / 1 / 2,
    récepteur de la position) ; horloge ; compteurs. `sk_events` (T12, t12_expected.py) : messages d'une connexion
    Signal K « sk » [(réception (ns), message lu)] à la place des lignes de la capture ; règles : t12_expected.py."""
    cfg = SETTINGS if cfg is None else cfg
    vessel = c2.Vessel(cfg)
    use_heave = cfg.get("attitude", {}).get("heave", "auto") != "none"  # « ne pas corriger » (tvu, Q41 e)
    lat_conn, lat_snd = t10.latency(cfg)
    lc = lat_conn.get("n2k", 0)
    lg = lat_conn.get("gnss0183", 0)
    clock = Clock()
    cnt = {"system_time": 0, "clock_fallback": 0, "time_backwards": 0, "gnss_jumps": 0, "gnss_new_tracks": 0,
           "gnss_frozen": 0, "gnss_switches": 0, "hb_dr": 0, "weak_geometry": 0}
    rxs = {}
    track = []
    summary = {"fix_s": {}, "spans": [], "rx_open": False, "hb": {}}
    st = {"primary": None, "better": None, "since": 0, "ev": 0}
    switches = []
    series = {k: EvSeries(st) for k in ("heading", "roll", "pitch", "heave")}
    pending = []    # (instant, réception, z, bras de levier, profondeur, sondeur, t, indice de l'événement)

    if sk_events is None:
        events = [(t, "n2k", m) for t, *m in n2k.messages(rows, gateway)]
        events += [(t, o, b) for t, o, b in rows if o in ("sonde0183", "gnss0183")]
        events.sort(key=lambda e: e[0])
    else:
        events = [(t, "sk", m) for t, m in sk_events]
    ev_ns = (lambda t: t10.mono(t)) if sk_events is not None else (lambda t: t10.mono(c2.ns(t)))
    first_recv = ev_ns(events[0][0])
    lsk = lat_conn.get("sk", 0)
    skc = {"cache_until": None, "last": None, "gaps": [], "stall_from": None, "stall_at": None}
    skd = {}
    skt = {}  # instants des valeurs Signal K (recette 0.11) : par $source + chemin
    cnt["sk_cached"] = 0
    cnt["sk_stalls"] = cnt["sk_redated"] = cnt["sk_doubtful"] = 0
    cnt["signal_k"] = sk_events is not None

    def sk_stall(recv):
        """Arrêt du serveur (recette 0.11) : connexion active muette plus de SK_STALL_NS (tous les messages)."""
        if skc["last"] is not None:
            gap = recv - skc["last"]
            if gap > SK_STALL_NS:
                if len(skc["gaps"]) >= SK_BUSY:
                    g = sorted(skc["gaps"])
                    if g[(len(g) - 1) // 2] <= SK_STALL_NS // 5:
                        skc["stall_from"], skc["stall_at"] = skc["last"], recv
                        cnt["sk_stalls"] += 1
            else:
                skc["gaps"].append(gap)
                del skc["gaps"][:-SK_BUSY]
        skc["last"] = recv

    def sk_time(v, recv):
        """(instant, erreur de temps (s), douteuse) d'une valeur Signal K (DirectRecipe::skValueTime)."""
        k = skt.setdefault(v["source"] + "\x1f" + v["path"],
                           {"last_arr": None, "last_t": None, "gaps": [], "redating": False, "steps": 0})
        sf, sa = skc["stall_from"], skc["stall_at"]
        stall_len = sa - sf if sa is not None else 0
        after = sf is not None and k["last_arr"] is not None and k["last_arr"] <= sf
        burst = sa is not None and recv - sa <= stall_len
        t, err, doubt, redated = recv, 0.0, False, False
        g = sorted(k["gaps"])
        n = len(g)
        if burst and (after or k["redating"]):
            period = g[(n - 1) // 2] if n else 0
            spread = g[3 * n // 4] - g[n // 4] if n else 0
            if n >= 8 and 4 * spread <= period:
                cand = k["last_t"] + period
                if cand < recv - max(10000000, 3 * spread // 2) and recv - cand <= stall_len + period:
                    t, redated = cand, True
                    k["steps"] += 1
                    err = math.sqrt(float(k["steps"])) * float(spread) * 1e-9 / 1.349
                    cnt["sk_redated"] += 1
            else:
                doubt = True
        elif burst and n >= 8 and 4 * (g[3 * n // 4] - g[n // 4]) > g[(n - 1) // 2]:
            doubt = True
        if redated:
            k["redating"] = True
        else:
            k["redating"], k["steps"] = False, 0
        if k["last_arr"] is not None and not after and not redated and not burst:
            k["gaps"].append(recv - k["last_arr"])
            del k["gaps"][:-SK_CADENCE]
        k["last_arr"], k["last_t"] = recv, t
        return t, err, doubt

    def receiver(key):
        if key not in rxs:
            rxs[key] = Rx(len(rxs), "%s/%s" % key)
        return rxs[key]

    def silence(r):
        if len(r.recvs) < 2:
            return GNSS_SILENCE_MAX
        iv = sorted(r.recvs[k] - r.recvs[k - 1] for k in range(1, len(r.recvs)))
        m = iv[(len(iv) - 1) // 2]
        return max(GNSS_SILENCE_MIN, min(GNSS_SILENCE_MAX, m + m // 2))

    def valid_rx(r, now):
        if not r.fixes or r.frozen:
            return False
        return gnss.valid(r.fixes[-1]) and now - r.last_recv <= silence(r) and r.lost <= r.last_recv

    def switch(key, now):
        if key == st["primary"]:
            return
        d = clock.offset(now)
        utc = now - d if d is not None else START_NS + t10.PC_OFFSET_NS + now
        if st["primary"] is not None:
            cnt["gnss_switches"] += 1
        switches.append((utc, rxs[st["primary"]].name if st["primary"] is not None else "", rxs[key].name))
        st["primary"] = key
        st["better"] = None

    def select(now):
        best, brank, bid = None, 0, 0
        for k, r in rxs.items():
            if not valid_rx(r, now):
                continue
            rk = RANK.get(r.fixes[-1]["fix"], 0)
            if best is None or rk > brank or (rk == brank and r.id < bid):
                best, brank, bid = k, rk, r.id
        cur = rxs.get(st["primary"]) if st["primary"] is not None else None
        if cur is None:
            if best is not None:
                switch(best, now)
                return
            cands = [(r.id, k) for k, r in rxs.items() if r.fixes]
            if cands:
                switch(min(cands)[1], now)
            return
        if not valid_rx(cur, now):
            st["better"] = None
            if best is not None:
                switch(best, now)
            return
        if best is not None and best != st["primary"] and brank > RANK.get(cur.fixes[-1]["fix"], 0):
            if st["better"] != best:
                st["better"] = best
                st["since"] = now
            elif now - st["since"] >= BETTER_NS:
                switch(best, now)
        else:
            st["better"] = None

    def sync():
        if st["primary"] is None:
            return
        r = rxs[st["primary"]]
        end = track[-1]["t"] if track else None
        k = len(r.fixes)
        while k > 0 and (end is None or r.fixes[k - 1]["t"] > end):
            k -= 1
        for fx in r.fixes[k:]:
            fx["ins"] = st["ev"]
            appended(fx)
            track.append(fx)

    def appended(fx):
        """Résumé GNSS (recette 0.7, info et rejeu) : durée par code fix, estime annoncée par le récepteur suivi."""
        if track:
            p = track[-1]
            if p["t"] < fx["t"] <= p["t"] + MAX_GAP:
                summary["fix_s"][p["fix"]] = summary["fix_s"].get(p["fix"], 0) + (fx["t"] - p["t"]) / NS
        name = rx_name(fx["rx"])
        if fx["fix"] == 6:
            sp = summary["spans"]
            if summary["rx_open"] and sp and sp[-1][1] == name:
                sp[-1][3] = fx["t"]
            else:
                sp.append([False, name, fx["t"], fx["t"]])
                summary["rx_open"] = True
        else:
            summary["rx_open"] = False

    def rx_name(rid):
        for r in rxs.values():
            if r.id == rid:
                return r.name
        return ""

    def ref_speed(r, t):
        v = max(r.sog if r.sog is not None else -1.0, r.moving)
        for o in rxs.values():
            if o is not r and o.sog is not None and t - o.vel_recv <= MAX_GAP:
                v = max(v, o.sog)
        return v

    def accept(r, fx, recv):
        if r.same == 0 and r.fixes:
            a = r.fixes[-1]
            if a["t"] < fx["t"] and fx["t"] - a["t"] <= MAX_GAP:
                r.moving = dist(a["lat"], a["lon"], fx["lat"], fx["lon"]) / ((fx["t"] - a["t"]) * 1e-9)
            else:
                r.moving = -1.0
        fx["rx"] = r.id
        gnss.dr_chain(r.fixes[-1] if r.fixes else None, fx)
        r.fixes.append(fx)
        if fx["fix"] == 6:
            if r.dr is None:
                r.dr = fx["t"]
        else:
            r.dr = None
        fx["dr"] = r.dr if fx["fix"] == 6 else None
        r.last_recv = recv
        r.recvs.append(recv)
        while r.recvs and recv - r.recvs[0] > RATE_NS:
            r.recvs.pop(0)
        if gnss.valid(fx):
            r.ref = fx

    def add_position(r, fx, recv):
        same = False
        if r.last_pos is not None:
            same = dist(r.last_pos[0], r.last_pos[1], fx["lat"], fx["lon"]) < SAME_M and \
                ref_speed(r, fx["t"]) > FREEZE_SPEED
        r.last_pos = (fx["lat"], fx["lon"])
        if same:
            r.same += 1
            if r.same + 1 >= FREEZE_REPEATS:
                if not r.frozen:
                    r.frozen = True
                    cnt["gnss_frozen"] += 1
                select(recv)
                sync()
                return False
        else:
            r.same = 0
            r.frozen = False
        if gnss.valid(fx) and r.ref is not None and fx["t"] - r.ref["t"] <= MAX_GAP and r.sog is not None and \
                fx["t"] - r.vel_recv <= MAX_GAP:
            thr = max(JUMP_MIN, JUMP_FACTOR * accuracy(fx["fix"], fx.get("hdop")))

            def off(fr):
                d = r.sog * (fx["t"] - fr["t"]) * 1e-9
                c = math.radians(r.cog)
                la, lo = gnss.shift(fr["lat"], fr["lon"], d * math.cos(c), d * math.sin(c))
                return dist(la, lo, fx["lat"], fx["lon"])
            if off(r.ref) > thr:
                if r.cand and off(r.cand[-1]) > thr:
                    r.cand = []
                r.cand.append(fx)
                cnt["gnss_jumps"] += 1
                if len(r.cand) < JUMP_CONFIRM:
                    select(recv)
                    sync()
                    return False
                cnt["gnss_jumps"] -= len(r.cand)
                cnt["gnss_new_tracks"] += 1
                cand, r.cand = r.cand, []
                for x in cand:
                    accept(r, x, recv)
                select(recv)
                sync()
                return True
        r.cand = []
        accept(r, fx, recv)
        select(recv)
        sync()
        return True

    def course(r, cog, sog, recv):
        r.cog, r.sog, r.vel_recv = cog, sog, recv

    def attach(r, cog, sog, recv):
        course(r, cog, sog, recv)
        if not r.fixes:
            return
        fx = r.fixes[-1]
        if fx["cog"] is not None or recv - fx["t"] >= NS:
            return
        fx["cog"], fx["sog"], fx["cog_recv"], fx["cog_ev"] = cog, sog, recv, st["ev"]

    def measure(recv, g, lat, tod=False):
        d = clock.offset(recv) if g is not None else None
        if d is None:
            return recv - lat
        t = g
        if tod:
            now = recv - d
            t = (now // DAY_NS) * DAY_NS + g
            if t - now > DAY_NS // 2:
                t -= DAY_NS
            elif now - t > DAY_NS // 2:
                t += DAY_NS
        tau = t + d
        if abs(recv - lat - tau) > t10.TOL_NS:
            cnt["clock_fallback"] += 1
            return recv - lat
        return tau

    def add_series(s, tau, v):
        if s.t and tau < s.t[-1]:
            cnt["time_backwards"] += 1
            return
        s.add(tau, v)

    def fix_dict(tau, recv, lat, lon, fixc, **kw):
        d = {"t": tau, "recv": recv, "lat": lat, "lon": lon, "fix": fixc, "cog": None, "sog": None, "rmcV": False,
             "sats": None, "hdop": None, "tod": None, "gga": False, "cog_recv": 0, "cog_ev": -1}
        d.update(kw)
        return d

    def snapshot(fx):
        """État de la position avant une correction par la qualité de la même seconde (Signal K) : les sondes
        résolues avant la correction ont vu la position d'avant."""
        fx.setdefault("snap", []).append((st["ev"], {k: v for k, v in fx.items() if k != "snap"}))

    def sk_value(recv, v, t, ei, err=0.0, doubt=False, shift=0):
        src, sentence, path, val = v["source"], v["sentence"], v["path"], v["value"]
        key = ("sk", src)
        d = skd.setdefault(src, {"var": None, "cog": -1.0, "sog": -1.0, "cog_recv": -1, "sog_recv": -1,
                                 "first": -1, "quality": False, "ep_recv": -1, "ep_origin": "", "ep_nmea": False,
                                 "ep_acc": False})
        origin = ("PGN %d" % v["pgn"]) if v["pgn"] >= 0 else sentence
        num = isinstance(val, (int, float)) and not isinstance(val, bool)
        nmea = sentence != ""
        if path == "navigation.datetime":
            g = t12_time(val) if isinstance(val, str) else None
            if g is not None:
                clock.mark(key, recv, g + lsk)
            return
        if path in ("navigation.gnss.methodQuality", "navigation.gnss.satellites",
                    "navigation.gnss.horizontalDilution"):
            code = -1
            if path == "navigation.gnss.methodQuality":
                code = SK_QUALITY.get(val, -1) if isinstance(val, str) else -1
                if code < 0:
                    return
            elif not num:
                return
            r = receiver(key)
            if code >= 0:
                d["quality"] = True
                r.sk[0] = code
            elif path == "navigation.gnss.satellites":
                r.sk[1] = int(val)
            else:
                r.sk[2] = float(val)
            if d["ep_acc"] and recv - d["ep_recv"] < SK_MERGE_NS and \
                    (d["ep_nmea"] if nmea else origin == d["ep_origin"]) and r.fixes and \
                    r.fixes[-1]["recv"] == d["ep_recv"]:
                fx = r.fixes[-1]
                snapshot(fx)
                if code >= 0:
                    fx["fix"] = code
                elif path == "navigation.gnss.satellites":
                    fx["sats"] = r.sk[1]
                else:
                    fx["hdop"] = r.sk[2]
                gnss.dr_chain(r.fixes[-2] if len(r.fixes) > 1 else None, fx)
                if fx["fix"] == 6:
                    if r.dr is None:
                        r.dr = fx["t"]
                else:
                    r.dr = None
                fx["dr"] = r.dr if fx["fix"] == 6 else None
                if gnss.valid(fx):
                    r.ref = fx
                select(recv)
                sync()
            if code >= 0 and code not in gnss.VALID:
                r.lost = recv
                select(recv)
                sync()
            return
        if path == "navigation.position":
            if not isinstance(val, dict):
                return
            la, lo = val.get("latitude"), val.get("longitude")
            if not all(isinstance(x, (int, float)) and not isinstance(x, bool) for x in (la, lo)):
                return
            if d["first"] < 0:
                d["first"] = recv
            r = receiver(key)
            if nmea and d["ep_nmea"] and recv - d["ep_recv"] < SK_MERGE_NS and sentence != d["ep_origin"]:
                return
            code = r.sk[0]
            if not d["quality"]:
                if not nmea and recv - d["first"] < SK_QUALITY_WAIT_NS:
                    return
                code = 1
            d["ep_recv"], d["ep_origin"], d["ep_nmea"], d["ep_acc"] = recv, origin, nmea, False
            tau = recv - lsk
            if r.fixes and tau < r.fixes[-1]["t"]:
                cnt["time_backwards"] += 1
                return
            fx = fix_dict(tau, recv, float(la), float(lo), code, gga=True,
                          sats=r.sk[1] if d["quality"] else None, hdop=r.sk[2] if d["quality"] else None)
            d["ep_acc"] = add_position(r, fx, recv)
            return
        if path in ("navigation.courseOverGroundTrue", "navigation.speedOverGround"):
            if not num:
                return
            if path == "navigation.speedOverGround":
                d["sog"], d["sog_recv"] = float(val), recv
            else:
                d["cog"], d["cog_recv"] = math.fmod(float(val) * RAD_TO_DEG + 360.0, 360.0), recv
            if d["cog_recv"] >= 0 and d["sog_recv"] >= 0 and d["sog"] >= 0 and \
                    abs(d["cog_recv"] - d["sog_recv"]) < SK_MERGE_NS:
                r = rxs.get(key)
                if r is not None:
                    attach(r, d["cog"], d["sog"], recv)
                d["cog_recv"] = d["sog_recv"] = -1
            return
        if path == "navigation.magneticVariation":
            if num:
                d["var"] = float(val) * RAD_TO_DEG
            return
        if path == "environment.depth.belowTransducer":
            if not num:
                return
            if doubt:  # profondeurs reçues (DBT compris, comme DirectRecipe)
                cnt["sk_doubtful"] += 1
            if sentence == "DBT":  # DPT présent sur la même source (chemin DPT retenu)
                cnt["other_path"] = cnt.get("other_path", 0) + 1
                return
            imm, lever = vessel.sounder("sk", src)
            lat_s = lat_snd.get("sk/" + src, lat_snd.get("sk", 0))
            pending.append((recv - lat_s, recv, float(val) + imm, lever, float(val), src, t, ei, err, doubt, shift))
            return
        if path in ("navigation.headingTrue", "navigation.headingMagnetic"):
            if not num:
                return
            h = float(val) * RAD_TO_DEG
            if path == "navigation.headingMagnetic":
                if d["var"] is None:
                    return
                h += d["var"]
            add_series(series["heading"], recv - lsk, math.fmod(h + 720.0, 360.0))
            return
        if path == "navigation.attitude":
            if not isinstance(val, dict):
                return
            ro, pi = val.get("roll"), val.get("pitch")
            hr = isinstance(ro, (int, float)) and not isinstance(ro, bool)
            hp = isinstance(pi, (int, float)) and not isinstance(pi, bool)
            if not hr and not hp:
                return
            tau = recv - lsk
            if (series["roll"].t and tau < series["roll"].t[-1]) or (series["pitch"].t and tau < series["pitch"].t[-1]):
                cnt["time_backwards"] += 1
                return
            if hr:
                series["roll"].add(tau, float(ro) * RAD_TO_DEG)
            if hp:
                series["pitch"].add(tau, float(pi) * RAD_TO_DEG)
            return
        if path == "navigation.heave" and num:
            add_series(series["heave"], recv - lsk, float(val))

    ev_mono = []
    for ei, (t, o, m) in enumerate(events):
        st["ev"] = ei
        recv = ev_ns(t)
        ev_mono.append(recv)
        if o == "sk":
            kind, values = m
            sk_stall(recv)
            if kind == "hello":
                skc["cache_until"] = recv + SK_CACHE_NS
            elif kind == "delta":
                if skc["cache_until"] is not None and recv < skc["cache_until"]:
                    cnt["sk_cached"] += len(values)
                    continue
                for v in values:
                    tv, err, doubt = sk_time(v, recv)
                    # t : ns ; sondes : temps de la capture (s), redaté comme l'instant (vérité : ping retrouvé)
                    sk_value(tv, v, (t - (recv - tv)) * 1e-9, ei, err, doubt, recv - tv)
            continue
        if o == "sonde0183":
            if not c2.checksum_ok(m):
                continue
            addr, f = c2.fields(m)
            if addr[2:] == "DPT":
                d = float(f[0])
                imm, lever = vessel.sounder("sonde0183", addr[:2])
                pending.append((recv - lat_snd.get("sonde0183/SD", 0), recv, d + imm, lever, d, "SD", t, ei, 0.0,
                                False, 0))
            continue
        if o == "gnss0183":
            if not c2.checksum_ok(m):
                continue
            g = mnc.gnss_utc_ns(m)
            addr, f = c2.fields(m)
            if g is not None:
                clock.mark(("gnss0183", addr[:2]), recv, g + lg)
            kind = addr[2:]
            if kind not in ("RMC", "GGA") or len(addr) != 5:
                continue
            if kind == "RMC":
                if len(f) < 6:
                    continue
                lat, lon = c2.angle(f[1 + 1], f[3], 2), c2.angle(f[4], f[5], 3)
            else:
                if len(f) < 6:
                    continue
                lat, lon = c2.angle(f[1], f[2], 2), c2.angle(f[3], f[4], 3)
            if lat is None or lon is None:
                continue
            tod = mnc.hms_ns(f[0])
            cogv = sogv = None
            if kind == "RMC":
                ok = f[1] == "A"
                mode = c2.MODE.get(f[11], -1) if len(f) > 11 else -1
                fixc = mode if mode >= 0 else (1 if ok else 0)
                sg = c2.num(f[6]) if len(f) > 6 else None
                cg = c2.num(f[7]) if len(f) > 7 else None
                if sg is not None and sg >= 0:
                    sogv = sg * c2.KN
                if cg is not None and 0 <= cg <= 360:
                    cogv = 0.0 if cg >= 360 else cg
                extra = {"rmcV": not ok}
            else:
                if len(f[5]) != 1 or not f[5].isdigit() or int(f[5]) > 8:
                    continue
                fixc = int(f[5])
                hd = c2.num(f[7]) if len(f) > 7 else None
                extra = {"gga": True, "sats": int(f[6]) if len(f) > 6 and f[6].isdigit() else None,
                         "hdop": hd if hd is not None and hd >= 0 else None}
            r = receiver(("gnss0183", addr[:2]))
            if tod is not None and r.tod_seen == tod:  # même seconde : fusion
                if not r.tod_acc or not r.fixes:
                    if kind == "RMC" and cogv is not None and sogv is not None:
                        course(r, cogv, sogv, recv)
                    continue
                fx = r.fixes[-1]
                if kind == "GGA":
                    # HDOP de GGA fusionné après RMC : seulement pour les sondes résolues ensuite (thu, recette 0.7)
                    fx.update(fix=fixc, gga=True, sats=extra["sats"], hdop=extra["hdop"], hdop_ev=ei,
                              hdop_before=fx["hdop"])
                else:
                    if not fx["gga"]:
                        fx["fix"] = fixc
                    fx["rmcV"] = extra["rmcV"]
                    if cogv is not None and sogv is not None:
                        fx.update(cog=cogv, sog=sogv, cog_recv=recv, cog_ev=ei)
                        course(r, cogv, sogv, recv)
                if fx["fix"] == 6:
                    if r.dr is None:
                        r.dr = fx["t"]
                else:
                    r.dr = None
                fx["dr"] = r.dr if fx["fix"] == 6 else None
                gnss.dr_chain(r.fixes[-2] if len(r.fixes) > 1 else None, fx)
                if gnss.valid(fx):
                    r.ref = fx
                select(recv)
                sync()
                continue
            tau = measure(recv, tod, lg, True)
            if r.fixes and tau < r.fixes[-1]["t"]:
                cnt["time_backwards"] += 1
                continue
            fx = fix_dict(tau, recv, lat, lon, fixc, tod=tod, **extra)
            if kind == "RMC" and cogv is not None and sogv is not None:
                fx.update(cog=cogv, sog=sogv, cog_recv=recv, cog_ev=ei)
            r.tod_seen = tod
            r.tod_acc = add_position(r, fx, recv)
            if kind == "RMC" and cogv is not None and sogv is not None:
                course(r, cogv, sogv, recv)
            continue
        pgn, _, src, _, data = m
        v = n2k.decode(pgn, data)
        if v is None:
            continue
        key = ("n2k", str(src))
        if pgn in (126992, 129029) and v.get("utc_ns") is not None:
            clock.mark(key, recv, v["utc_ns"] + lc)
        if pgn == 129029:
            r = receiver(key)
            r.quality = (v["method"], v["sats"], v["hdop"])
            tau = measure(recv, v["utc_ns"], lc)
            r.lag29 = recv - tau
            if v["lat"] is None or v["lon"] is None:
                if v["method"] not in gnss.VALID:
                    r.lost = recv
                    select(recv)
                    sync()
                continue
            if r.fixes and tau < r.fixes[-1]["t"]:
                cnt["time_backwards"] += 1
                continue
            add_position(r, fix_dict(tau, recv, v["lat"], v["lon"], v["method"], gga=True, sats=v["sats"],
                                     hdop=v["hdop"]), recv)
        elif pgn == 129025:
            r = rxs.get(key)
            if r is None or r.quality is None:
                continue
            tau = recv - (r.lag29 if r.lag29 is not None else lc)
            if r.fixes and tau < r.fixes[-1]["t"]:
                cnt["time_backwards"] += 1
                continue
            add_position(r, fix_dict(tau, recv, v["lat"], v["lon"], r.quality[0], gga=True, sats=r.quality[1],
                                     hdop=r.quality[2]), recv)
        elif pgn == 129026:
            r = rxs.get(key)
            if r is not None:
                attach(r, v["cog"], v["sog"], recv)
        elif pgn == 128267 and src == 35:
            imm, lever = vessel.sounder("n2k", "35")
            pending.append((recv - lat_snd.get("n2k/35", 0), recv, v["depth"] + imm, lever, v["depth"], "35", t, ei,
                            0.0, False, 0))
        elif pgn == 127250:
            add_series(series["heading"], recv - lc, v["heading"])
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
            add_series(series["heave"], recv - lc, v["heave"])

    n_ev = len(events)
    times = [x["t"] for x in track]
    ins = [x["ins"] for x in track]

    def known_at(fx, ev):
        """Position telle qu'elle était à l'événement `ev` (corrections Signal K de la même seconde, T12)."""
        for e, old in fx.get("snap", ()):
            if e > ev:
                return old
        return fx

    def state(fx, tau):
        if fx["fix"] in (0, 7):
            s = 2
        elif fx["fix"] == 6:
            s = 2 if tau - fx["dr"] > t10.DR_MAX_NS else 1
        else:
            s = 0
        if fx["rmcV"]:
            s = max(s, 1)
        return s

    def utc_of(tau, recv):
        d = clock.offset(recv - 1)
        if d is not None:
            return tau - d, False
        if recv - first_recv < t10.CLOCK_START_NS:
            fs = clock.first()
            if fs is not None and fs[0] <= recv + t10.POS_WAIT_NS:
                return tau - fs[1], False
        return START_NS + t10.PC_OFFSET_NS + tau, True

    res = []
    last_t = {}
    refused = 0
    for tau, recv, z, lever, dep, key, t_rx, ip, terr, late, shift in pending:
        j = bisect.bisect_left(times, tau)
        ins_f2 = ins[j] if j < len(track) else n_ev + 1
        # attente dépassée (n_ev : fin) ; sonde Signal K redatée : comptée depuis sa réception (recette 0.11)
        estar = bisect.bisect_left(ev_mono, tau + shift + t10.POS_WAIT_NS, lo=ip)
        rr = max(ip, min(ins_f2, estar))
        r_recv = ev_mono[rr] if rr < n_ev else None
        if ins_f2 <= rr:
            f2 = track[j]
            end = j
        else:
            f2 = None
            end = bisect.bisect_right(ins, rr)  # piste au moment de la résolution (toutes avant la sonde)
        f1 = track[end - 1] if end > 0 else None
        if f2 is not None and f2["t"] == tau:
            f1 = f2
        solved = max(recv, f2["recv"] if f2 is not None else tau + t10.POS_WAIT_NS)

        # résolution effective : la recette attend aussi la mesure de cap, d'assiette et de pilonnement qui suit
        r_eff = max([rr] + [series[k].ready(tau) for k in ("heading", "roll", "pitch") + (("heave",) if use_heave
                                                                                           else ())])

        def asof(fx):
            fx = known_at(fx, r_eff)
            if fx["cog_ev"] <= rr:
                return fx
            return dict(fx, cog=None, sog=None)
        view = [asof(x) for x in track[max(0, end - 200):end]]
        base = max(0, end - 200)

        def cog(fx):
            return fx["cog"] is not None and fx["cog_recv"] <= solved and fx["cog_ev"] <= rr
        if f1 is not None:
            f1 = known_at(f1, r_eff)
        if f2 is not None:
            f2 = known_at(f2, r_eff)
        w, doubtful, hb = 0.0, False, None
        if f1 and f2:
            if f2["t"] - f1["t"] <= MAX_GAP:
                a, b = f1, f2
                w = 0.0 if f2["t"] == f1["t"] else (tau - f1["t"]) / (f2["t"] - f1["t"])
            elif (hb := gnss.dead_reckon(view, len(view), tau, NS)) is None:
                a = b = f1 if tau - f1["t"] <= f2["t"] - tau else f2
                doubtful = True
        elif f1:
            hb = gnss.dead_reckon(view, len(view), tau, NS)
            if hb is None:
                if tau - f1["t"] > MAX_GAP:
                    continue
                a = b = f1
                doubtful = True
        elif f2:
            if f2["t"] - tau > MAX_GAP:
                continue
            a = b = f2
            doubtful = True
        else:
            continue
        weak = False
        if hb is not None:
            a = b = known_at(track[base + hb[2]], r_eff)
            lat, lon = hb[0], hb[1]
            weak = gnss.weak(a)
            q = max(state(a, tau), gnss.dr_state(a, tau, t10.DR_MAX_NS), 1 if weak or late else 0)
            fixc, dr = 6, 2
        else:
            lat = a["lat"] + w * (b["lat"] - a["lat"])
            lon = a["lon"] + w * (b["lon"] - a["lon"])
            sa, sb = state(a, tau), state(b, tau)
            weak = gnss.weak(a) or gnss.weak(b)
            q = max(sa, sb, 1 if doubtful or weak or late else 0)
            fixc = b["fix"] if sb > sa else a["fix"]
            dr = 1 if 6 in (a["fix"], b["fix"]) else 0
        ox, oy, oz = lever
        hdg = series["heading"].interp(tau, True)
        if hdg is None and cog(a) and cog(b) and min(a["sog"], b["sog"]) >= c2.COG_MIN_MS:
            hdg = (a["cog"] + w * ((b["cog"] - a["cog"] + 180.0) % 360.0 - 180.0)) % 360.0
        if hdg is None:
            hl = series["heading"].last(tau)
            hdg = hl[1] if hl is not None and tau - hl[0] <= c2.HOLD_NS else None
            pts = track[:end] + ([f2] if f2 is not None and f2["t"] == tau else [])
            for fx in reversed(pts):
                if fx["t"] > tau:
                    continue
                if cog(fx) and fx["sog"] >= c2.COG_MIN_MS:
                    if (hl is None or fx["t"] > hl[0]) and tau - fx["t"] <= c2.HOLD_NS:
                        hdg = fx["cog"]
                    break
        roll, pitch = series["roll"].interp(tau, False), series["pitch"].interp(tau, False)
        heave = series["heave"].interp(tau, False) if use_heave else None
        rr_, p = math.radians(roll or 0.0), math.radians(pitch or 0.0)
        x = math.cos(p) * ox + math.sin(p) * math.sin(rr_) * oy + math.sin(p) * math.cos(rr_) * oz
        y = math.cos(rr_) * oy - math.sin(rr_) * oz
        dz = -math.sin(p) * ox + math.cos(p) * math.sin(rr_) * oy + math.cos(p) * math.cos(rr_) * oz
        if roll is not None or pitch is not None:
            z += dz - oz
        if heave is not None:
            z -= heave
        if hdg is not None:
            h = math.radians(hdg)
            lat, lon = c2.shift(lat, lon, math.cos(h) * x - math.sin(h) * y, math.sin(h) * x + math.cos(h) * y)
        def known(fx):  # position telle qu'elle est à la résolution (HDOP fusionné plus tard : pas encore)
            return dict(fx, hdop=fx["hdop_before"]) if fx.get("hdop_ev", -1) > r_eff else fx
        thu = gnss.sounding_thu(known(a), known(b), hb, doubtful, math.hypot(x, y), hdg is not None, sec=NS,
                                time_err=terr)
        tvu = tvu_rules.sounding_tvu(z, True, heave is not None, roll is not None or pitch is not None, lever)
        if hb is not None:
            cnt["hb_dr"] += 1
            # période d'estime de HydroBridge : de sa position de départ à la dernière sonde placée
            if a["t"] in summary["hb"]:
                sp = summary["spans"][summary["hb"][a["t"]]]
                sp[3] = max(sp[3], tau)
            else:
                summary["hb"][a["t"]] = len(summary["spans"])
                summary["spans"].append([True, rx_name(a["rx"]), a["t"], tau])
                summary["rx_open"] = False
        if weak:
            cnt["weak_geometry"] += 1
        utc, system = utc_of(tau, recv)
        t_us = utc // 1000
        if key in last_t and t_us < last_t[key]:
            refused += 1
            continue
        last_t[key] = t_us
        if system:
            cnt["system_time"] += 1
        res.append((t_us - START_NS // 1000, c2.f32(z), lat, lon, q, fixc, key, dep, t_rx, dr, a["rx"], hdg is None,
                    thu, tvu))
    res.sort(key=lambda s: (s[6], s[0]))
    cnt["refused"] = refused
    cnt["switches"] = switches

    def utc_at(t):
        d = clock.offset(t)
        return t - d if d is not None else START_NS + t10.PC_OFFSET_NS + t
    cnt["fix_s"] = summary["fix_s"]
    cnt["dr_spans"] = sorted(((hbx, name, utc_at(t0), utc_at(t1)) for hbx, name, t0, t1 in summary["spans"]),
                             key=lambda x: x[2])
    cnt["receivers"] = {r.id: r.name for r in rxs.values()}
    return res, clock, cnt


def expected_text(res, clock, cnt) -> str:
    lines = ["# OpenBathy - sondes attendues de la recette « direct » 0.9 (données SIMULÉES), tools/t11_expected.py",
             "# capture tests/hydrobridge/data/%s ; flux PGN 128267 (n2k/35) et DPT (sonde0183/SD) ;"
             " horloge du PC +%.1f s, %d ppm" % (os.path.basename(CAPTURE), t10.PC_OFFSET_NS / 1e9, t10.PC_DRIFT_PPM),
             "# reglages\t" + json.dumps(SETTINGS, separators=(",", ":")),
             "# horloge\trepères %d, écartés %d, sauts %s ; sondes à l'heure du PC %d, mesures datées par leur réception"
             " %d, écartées %d, refusées (ordre) %d" % (
                 clock.marks, clock.rejected, ",".join("%+.4f s" % (j / 1e9) for _, j in clock.jumps),
                 cnt["system_time"], cnt["clock_fallback"], cnt["time_backwards"], cnt["refused"]),
             "# gnss\tpositions écartées (saut) %d, nouvelles traces %d, positions figées %d, changements de récepteur"
             " %d, sondes à l'estime de HydroBridge %d, géométrie faible %d" % (
                 cnt["gnss_jumps"], cnt["gnss_new_tracks"], cnt["gnss_frozen"], cnt["gnss_switches"], cnt["hb_dr"],
                 cnt["weak_geometry"])]
    for utc, a, b in cnt["switches"]:
        lines.append("# changement\t%s\t%s → %s" % (t10.us_text((utc - START_NS) // 1000), a or "-", b))
    lines.append("# sans_cap\t%d" % sum(1 for s in res if s[11]))
    lines.append("# t_s\tz_m\tlat\tlon\tq\tfix\tsondeur\testime\tthu_m\ttvu_m")
    for t, z, lat, lon, q, fx, key, _, _, dr, _, _, thu, tvu in res:
        lines.append("%s\t%.4f\t%.9f\t%.9f\t%d\t%d\t%s\t%d\t%s\t%s" % (t10.us_text(t), z, lat, lon, q, fx, key, dr,
                                                                  gnss.thu_text(thu), tvu_rules.tvu_text(tvu)))
    return "\n".join(lines) + "\n"


def compare_counters(path, clock, cnt) -> int:
    got, jumps, sw, fixs, drs = {}, [], [], {}, []
    with open(path, encoding="utf-8") as f:
        for line in f:
            c = line.rstrip("\n").split("\t")
            if c[0] == "jump":
                jumps.append((int(c[1]), int(c[2])))
            elif c[0] == "switch":
                sw.append((int(c[1]), c[2], c[3]))
            elif c[0] == "fix_s":
                fixs[int(c[1])] = float(c[2])
            elif c[0] == "dr":
                drs.append((c[1] == "1", c[2], int(c[3]), int(c[4])))
            elif len(c) == 2:
                got[c[0]] = int(c[1])
    want = {"gnss": 1, "marks": clock.marks, "rejected": clock.rejected, "system_time": cnt["system_time"],
            "clock_fallback": cnt["clock_fallback"], "time_backwards": cnt["time_backwards"],
            "jumps": len(clock.jumps), "gnss_jumps": cnt["gnss_jumps"], "gnss_new_tracks": cnt["gnss_new_tracks"],
            "gnss_frozen": cnt["gnss_frozen"], "gnss_switches": cnt["gnss_switches"], "hb_dr": cnt["hb_dr"],
            "weak_geometry": cnt["weak_geometry"]}
    if cnt.get("signal_k"):  # recette 0.11 : arrêts du serveur Signal K
        want.update({"sk_stalls": cnt["sk_stalls"], "sk_redated": cnt["sk_redated"], "sk_doubtful": cnt["sk_doubtful"]})
    bad = [k for k, v in want.items() if got.get(k) != v]
    if jumps != [(g - START_NS, s) for g, s in clock.jumps]:
        bad.append("jump")
    wsw = [(u - START_NS, a, b) for u, a, b in cnt["switches"]]
    if sw != wsw:
        bad.append("switch")
    # résumé GNSS (info, rejeu) : durée par code fix à 1 ms près, périodes d'estime à 1 ms près (conversion en UTC)
    if sorted(fixs) != sorted(cnt["fix_s"]) or any(abs(fixs[k] - cnt["fix_s"][k]) > 1e-3 for k in fixs):
        bad.append("fix_s")
    wdr = [(h, n, u0 - START_NS, u1 - START_NS) for h, n, u0, u1 in cnt["dr_spans"]]
    if len(drs) != len(wdr) or any(x[:2] != y[:2] or abs(x[2] - y[2]) > 1000000 or abs(x[3] - y[3]) > 1000000
                                   for x, y in zip(drs, wdr)):
        bad.append("dr")
    print("durée par code fix (s) : C++ %s ; attendu %s" % (
        {k: round(v, 3) for k, v in sorted(fixs.items())}, {k: round(v, 3) for k, v in sorted(cnt["fix_s"].items())}))
    print("périodes d'estime : C++ %s ; attendu %s" % (
        [("HB" if h else "rx", n, round(u0 / 1e9, 3), round(u1 / 1e9, 3)) for h, n, u0, u1 in drs],
        [("HB" if h else "rx", n, round(u0 / 1e9, 3), round(u1 / 1e9, 3)) for h, n, u0, u1 in wdr]))
    print("compteurs : C++ %s ; attendu %s" % ({k: got.get(k) for k in want}, want))
    print("changements de récepteur : C++ %s ; attendu %s" % (sw, wsw))
    if bad:
        print("DIFFÉRENT : " + ", ".join(bad))
        return 1
    print("horloge, compteurs GNSS, changements de récepteur et résumé GNSS identiques")
    return 0


def load_faults(path):
    out = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            c = line.rstrip("\n").split(";")
            out.append({"t": float(c[2]), "kind": c[3], "device": c[4], "output": c[5],
                        "end": float(c[8]) if c[8] else None})
    return out


def no_fix_periods(faults, setd):
    """Périodes où aucun récepteur n'a de fix (défauts du récepteur ou de sa sortie), et le genre : « hb » si aucun
    récepteur ne donne de position (estime de HydroBridge), « rx » sinon (estime d'un récepteur)."""
    out_of = {}
    for d in setd["devices"]:
        for c in d["connections"]:
            if c.get("output"):
                out_of[c["output"]] = d["id"]
    gnss_dev = ["hs75", "gps19x"]
    per = {d: [] for d in gnss_dev}
    for f in faults:
        dev = f["device"] or out_of.get(f["output"])
        if dev in per and f["kind"] in ("device_off", "output_off", "gnss_loss", "gnss_dr") and f["end"]:
            per[dev].append((f["t"], f["end"], "rx" if f["kind"] == "gnss_dr" else "off"))
    out = []
    for a0, a1, ka in per["hs75"]:
        for b0, b1, kb in per["gps19x"]:
            lo, hi = max(a0, b0), min(a1, b1)
            if lo < hi:
                out.append((lo, hi, "rx" if "rx" in (ka, kb) else "hb"))
    return sorted(out)


def truth_compare(rows, truth_path, faults_path, case=None) -> int:
    """`case` (T12, t12_expected.py) : set, calcul des sondes (réglages → résultat de compute), réglages, sondeur de
    la recette → sondeur de t10.sounder_lags, préfixe des récepteurs du HS75, nom ; facultatif : « excluded » (heure
    du ping → raison de laisser la sonde hors des seuils, ou None), « dr_allowed » (défauts → périodes où des sondes
    à l'estime du récepteur sont attendues hors des périodes sans fix)."""
    case = case or {"set": SET, "compute": lambda cfg: compute(rows, cfg=cfg), "settings": SETTINGS,
                    "lag_key": lambda k: k, "hs75": "n2k/", "name": "t11"}
    setd = json.load(open(case["set"], encoding="utf-8"))
    lags0 = t10.sounder_lags(setd)

    class Lags:  # sondeur de la recette → latence vraie du DST810
        def __getitem__(self, k):
            return lags0[case["lag_key"](k)]
    lags = Lags()
    settings = case["settings"]
    res, clock, cnt = case["compute"](settings)
    faults = load_faults(faults_path)
    periods = no_fix_periods(faults, setd)
    pings = [p for p in c2.load_truth(truth_path) if not p["outlier"]]
    pings.sort(key=lambda p: float(p["t_sim"]))
    tp = [float(p["t_sim"]) for p in pings]

    def ping_of(recv_s, dep, lag):
        i = bisect.bisect_right(tp, recv_s)
        best = None
        for k in range(i - 1, -1, -1):
            if recv_s - tp[k] >= 1.0:
                break
            if abs(round(float(pings[k]["measured_m"]), 2) - dep) <= 0.006 and abs(tp[k] - (recv_s - lag)) <= 0.1:
                if best is None or abs(tp[k] - (recv_s - lag)) < abs(tp[best] - (recv_s - lag)):
                    best = k
        return best

    names = cnt["receivers"]
    groups = {"hs75": [], "hs75_float": [], "gps19x": [], "dr_rx": [], "dr_hb": []}
    end_s = max(r[8] for r in res) - EDGE_AFTER  # fin de la capture : GNSS muet après la dernière position
    bad_edges, missing, big = [], [], []
    n = 0
    over = {g: [0, 0] for g in groups}  # sondes de thu connue, dont l'erreur dépasse thu
    excluded = {}  # raison → erreurs horizontales
    for t_us, z, lat, lon, q, fx, key, dep, t_rx, dr, rx, _, thu, tvu in res:
        k = ping_of(t_rx, dep, lags[key])
        if k is None:
            continue
        n += 1
        p = pings[k]
        tm = tp[k]
        e = math.hypot(*c2.north_east(float(p["transducer_lat"]), float(p["transducer_lon"]), lat, lon))
        why = case["excluded"](tm) if "excluded" in case else None
        if why is not None:
            excluded.setdefault(why, []).append(e)
            continue
        g = "dr_hb" if dr == 2 else "dr_rx" if dr == 1 else (
            ("hs75_float" if fx == 5 else "hs75") if names[rx].startswith(case["hs75"]) else "gps19x")
        groups[g].append(e)
        if thu is not None:
            over[g][0] += 1
            over[g][1] += e > thu
        inside = [pd for pd in periods if pd[0] - EDGE_BEFORE <= tm <= pd[1] + EDGE_AFTER]
        core = [pd for pd in periods if pd[0] + EDGE_BEFORE <= tm <= pd[1] - EDGE_BEFORE]
        allowed = [pd for pd in case.get("dr_allowed", lambda f: [])(faults) if pd[0] <= tm <= pd[1]]
        if dr and not inside and not allowed and tm < end_s:
            bad_edges.append((round(tm, 3), dr))
        if dr and inside and ("hb" if dr == 2 else "rx") != inside[0][2] and not core == []:
            bad_edges.append((round(tm, 3), dr, inside[0][2]))
        if core and not dr:
            missing.append(round(tm, 3))
        if q == 0 and e > THRESHOLDS["good_max"]:
            big.append((round(tm, 3), round(e, 2)))
    rms = lambda a: math.sqrt(sum(x * x for x in a) / len(a)) if a else 0.0  # noqa: E731
    print("vérité %s : %d sondes comparées à leur ping ; périodes sans fix %s" % (
        case["name"], n, ", ".join("%g–%g s (%s)" % pd for pd in periods)))
    ok = True
    for g, (lim_rms, lim_max) in ((k, THRESHOLDS[k]) for k in ("hs75", "hs75_float", "gps19x", "dr_rx", "dr_hb")):
        a = groups[g]
        good = bool(a) and rms(a) <= lim_rms and max(a) <= lim_max
        ok = ok and good
        print("  %-7s %4d sondes : horizontal %.3f / %.3f m [moyenne quadratique / max ; seuils %.2f / %.2f] %s" % (
            g, len(a), rms(a), max(a) if a else 0.0, lim_rms, lim_max, "" if good else "HORS SEUIL"))
        frac = over[g][1] / max(1, over[g][0])
        thu_ok = over[g][0] > 0 and frac <= THU_OVER_MAX
        if g in THU_CHECKED:
            ok = ok and thu_ok
        print("          thu connue %d, erreur au-delà de thu %d (%.1f %%) [au plus %.0f %% ; %s] %s" % (
            over[g][0], over[g][1], 100.0 * frac, 100 * THU_OVER_MAX,
            "contrôlé" if g in THU_CHECKED else "mesuré seulement",
            "" if thu_ok else ("HORS SEUIL" if g in THU_CHECKED else "au-delà")))
    for why, errs in sorted(excluded.items()):
        print("  hors seuils (%s) : %d sondes, horizontal %.3f / %.3f m [moyenne quadratique / max ; mesuré "
              "seulement]" % (why, len(errs), rms(errs), max(errs)))
    print("  sondes à l'estime hors des périodes sans fix : %s" % (bad_edges or "aucune"))
    print("  sondes sans estime au cœur d'une période sans fix : %s" % (missing or "aucune"))
    print("  sondes d'état bon à plus de %.0f m : %s" % (THRESHOLDS["good_max"], big or "aucune"))
    print("  positions écartées (saut) %d, positions figées %d, changements de récepteur %d" % (
        cnt["gnss_jumps"], cnt["gnss_frozen"], cnt["gnss_switches"]))
    ok = ok and not bad_edges and not missing and not big and cnt["gnss_jumps"] == 1 and cnt["gnss_frozen"] == 1
    # tvu (recette 0.9) : pilonnement appliqué, puis réglage « ne pas corriger »
    for label, cfg in (("pilonnement appliqué", settings),
                       ("pilonnement non corrigé", dict(settings, attitude={"heave": "none"}))):
        rv = res if cfg is settings else case["compute"](cfg)[0]
        vert = {}
        for t_us, z, lat, lon, q, fx, key, dep, t_rx, dr, rx, _, thu, tvu in rv:
            k = ping_of(t_rx, dep, lags[key])
            if k is None or tvu is None:
                continue
            e = float(z) - float(pings[k]["seabed_below_surface_m"])
            v = vert.setdefault(key, [[], 0, []])
            v[0].append(abs(e))
            v[1] += abs(e) > tvu
            v[2].append(tvu)
        for key in sorted(vert):
            errs, nover, tvus = vert[key]
            errs_s, tv = sorted(errs), sorted(tvus)
            frac = nover / len(errs)
            good = frac <= TVU_OVER_MAX
            ok = ok and good
            print("  tvu %s, sondeur %s : %d sondes, erreur verticale médiane %.3f m, p95 %.3f m, max %.3f m ; tvu "
                  "%.3f à %.3f m ; au-delà de tvu %d (%.1f %%) [au plus %.0f %%] %s" % (
                      label, key, len(errs), errs_s[len(errs_s) // 2], errs_s[int(0.95 * (len(errs_s) - 1))],
                      errs_s[-1], tv[0], tv[-1], nover, 100.0 * frac, 100 * TVU_OVER_MAX,
                      "" if good else "HORS SEUIL"))
    print("vérité : %s" % ("conforme" if ok else "NON CONFORME"))
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--verite", default=None)
    ap.add_argument("--defauts", default=None)
    ap.add_argument("--compteurs", default=None)
    a = ap.parse_args()
    rows = c2.load(CAPTURE)
    if a.verite:
        return truth_compare(rows, a.verite, a.defauts or os.path.join(DATA, "hydrosim_defauts_t11.tsv"))
    res, clock, cnt = compute(rows)
    if a.compteurs:
        return compare_counters(a.compteurs, clock, cnt)
    for g in n2k.GATEWAYS[1:]:
        if compute(rows, g)[0] != res:
            print("passerelle %s : sondes différentes" % g)
            return 1
    text = expected_text(res, clock, cnt)
    print("%d sondes ; %d repères, %d écartés, sauts %s ; écartées (saut) %d, figées %d, changements %d, estime de "
          "HydroBridge %d" % (len(res), clock.marks, clock.rejected,
                              [(round((g - START_NS) / 1e9, 3), s / 1e9) for g, s in clock.jumps], cnt["gnss_jumps"],
                              cnt["gnss_frozen"], cnt["gnss_switches"], cnt["hb_dr"]))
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
