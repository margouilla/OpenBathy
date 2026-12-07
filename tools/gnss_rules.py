#!/usr/bin/env python3
# OpenBathy - outils : règles GNSS des recettes « direct » 0.6 et 0.7, calcul indépendant pour les essais de HydroBridge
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
"""Règles GNSS de la recette « direct » 0.6 (consigne T11, A-VALIDER Q39), écrites sans regarder le code C++ et
partagées par les calculs indépendants (c2_expected.py, n2k_expected.py, t10_expected.py, t11_expected.py).

Piste : positions (dicts « t », « lat », « lon », « fix », « cog », « sog », facultatifs « rmcV », « sats »,
« hdop ») dans l'ordre du temps ; temps dans l'unité de l'appelant (s ou ns), seuils donnés dans la même unité.

- position valide : code fix 1 à 5 ou 8, statut RMC non « V » ;
- géométrie faible : position valide de HDOP > 5 ou de moins de 4 satellites (connus) ⇒ sonde au moins douteuse ;
- estime de HydroBridge à l'instant t (sonde sans position suivante après l'attente, ou entre deux positions
  espacées de plus de 3 s) : depuis la dernière position valide de la piste avant t, si la position qui la suit
  avant t (estime du récepteur, fix perdu) en est à moins de 3 s, et si t en est à au plus 60 s ; route et vitesse
  fond de cette position, sinon de la dernière position qui en a, à au plus 3 s avant elle ; sinon cap et vitesse
  surface (séries fournies par l'appelant) ; état « douteux », « rejeté » au-delà de dr_max après la position de
  départ, fix 6.

Recette 0.7 (consigne T11b, A-VALIDER Q39 e) : incertitude horizontale `thu` (m, 95 %, S-44) de chaque sonde :
- position de code 1 à 5 ou 8 : précision du fix (autonome 5 m, DGNSS 2 m, précis 1 m, RTK fixe 0,10 m — 0,05 en
  0.7 —, RTK flottant 0,5 m, simulateur comme autonome ; × HDOP s'il dépasse 1, sauf RTK) ;
- estime du récepteur (code 6) : précision de la dernière position valide du récepteur avant l'estime + k × longueur
  du chemin parcouru depuis elle (positions acceptées du récepteur) ; sans position valide avant : inconnue ;
- autres codes (0, 7) : inconnue ;
- sonde interpolée : la plus grande des deux positions (inconnue si l'une l'est) ; estime de HydroBridge : celle de
  la position de départ + k × distance de l'estime ; position la plus proche ou dernière position (« douteux » faute
  de position encadrante) : inconnue ;
- plus le bras de levier horizontal (décalage tourné par l'assiette) × 1° quand il est appliqué avec un cap, ou sa
  longueur entière quand il ne l'est pas (sans cap).
"""

import math

VALID = (1, 2, 3, 4, 5, 8)
HDOP_MAX = 5.0
SATS_MIN = 4
K = 0.05                     # gnss.k par défaut
HEADING_ERR = math.radians(1.0)
TIME_ERR = 0.02  # s, recette 0.8 (A-VALIDER Q40 a) : thu += vitesse × erreur de l'instant de la sonde


def valid(fx):
    return fx["fix"] in VALID and not fx.get("rmcV", False)


def weak(fx):
    """Géométrie faible (A-VALIDER Q39 d) : HDOP > 5 ou moins de 4 satellites, position valide seulement."""
    if fx["fix"] not in VALID:
        return False
    h, s = fx.get("hdop"), fx.get("sats")
    return (h is not None and h > HDOP_MAX) or (s is not None and 0 <= s < SATS_MIN)


def accuracy(fix, hdop):
    """Précision horizontale d'un fix (m, 95 %, A-VALIDER Q39 e)."""
    a = {4: 0.10, 5: 0.5, 3: 1.0, 2: 2.0}.get(fix, 5.0)  # RTK fixe 0,10 m depuis la recette 0.8 (Q40 a)
    if fix in (4, 5):
        return a
    return a * hdop if hdop is not None and hdop > 1 else a


def dr_chain(prev, fx):
    """Estime du récepteur : précision de départ (« dr_base ») et chemin parcouru (« dr_dist ») d'une position de code
    6, d'après la position acceptée qui la précède chez le même récepteur (prev, None s'il n'y en a pas)."""
    fx["dr_base"], fx["dr_dist"] = None, 0.0
    if fx["fix"] != 6 or prev is None:
        return
    n, e = offset(prev["lat"], prev["lon"], fx["lat"], fx["lon"])
    d = math.sqrt(n * n + e * e)
    if prev["fix"] == 6:
        if prev.get("dr_base") is not None:
            fx["dr_base"], fx["dr_dist"] = prev["dr_base"], prev["dr_dist"] + d
    elif valid(prev):
        fx["dr_base"], fx["dr_dist"] = accuracy(prev["fix"], prev.get("hdop")), d


def fix_thu(fx, k=K):
    """thu d'une position (m) ou None."""
    if fx["fix"] in VALID:
        return accuracy(fx["fix"], fx.get("hdop"))
    if fx["fix"] == 6 and fx.get("dr_base") is not None:
        return fx["dr_base"] + k * fx["dr_dist"]
    return None


def sounding_thu(a, b, hb, nearest, lever_h, heading_applied, k=K, sec=1.0, rate=1.0, time_err=0.0):
    """thu d'une sonde : positions a et b qui l'encadrent, ou estime de HydroBridge hb (tuple de dead_reckon, a = sa
    position de départ) ; nearest : position la plus proche faute de position encadrante ; lever_h : bras de levier
    horizontal (m) ; sec : unités de temps par seconde ; rate : accélération d'un rejeu cadencé (la recette compte la
    vitesse entre deux positions en temps réel) ; time_err : erreur de temps ajoutée (s, redatage Signal K, recette
    0.11)."""
    if nearest:
        return None
    if hb is not None:
        base = fix_thu(a, k)
        u = None if base is None else base + k * hb[5]
        speed = hb[4]
    else:
        ta, tb = fix_thu(a, k), fix_thu(b, k)
        u = None if ta is None or tb is None else max(ta, tb)
        if b["t"] > a["t"]:
            n, e = offset(a["lat"], a["lon"], b["lat"], b["lon"])
            speed = math.sqrt(n * n + e * e) / ((b["t"] - a["t"]) / sec) * rate
        else:
            speed = a["sog"] if a.get("sog") is not None else 0.0
    if u is None:
        return None
    u += max(0.0, speed) * (TIME_ERR + time_err)
    if lever_h > 0:
        u += lever_h * HEADING_ERR if heading_applied else lever_h
    return u


def thu_text(u):
    """thu écrite dans les fichiers attendus : « - » si inconnue."""
    return "-" if u is None else "%.4f" % u


def shift(lat, lon, n, e):
    """Déplacement nord / est (m) sur l'ellipsoïde WGS84 (rayons de courbure au point)."""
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


def offset(lat0, lon0, lat1, lon1):
    """Écart (nord, est) en m de (lat1, lon1) par rapport à (lat0, lon0), mêmes rayons que shift."""
    a, e2 = 6378137.0, 6.69437999014e-3
    phi = math.radians(lat0)
    w = 1 - e2 * math.sin(phi) ** 2
    m = a * (1 - e2) / w ** 1.5
    nn = a / math.sqrt(w)
    dlon = lon1 - lon0
    if dlon > 180:
        dlon -= 360
    if dlon < -180:
        dlon += 360
    return math.radians(lat1 - lat0) * m, math.radians(dlon) * nn * math.cos(phi)


def dead_reckon(track, end, t, sec, heading_stw=None, rate=1.0):
    """Estime de HydroBridge : (lat, lon, indice de départ, route, vitesse, distance en m) ou None.
    end : nombre de positions de la piste antérieures à t ; sec : unités de temps par seconde (1 ou 10⁹) ;
    heading_stw(t0) : (cap, vitesse surface) à l'instant t0 ou None (facultatif) ; rate : accélération d'un rejeu
    cadencé (essai hydrobridge_ws : temps simulé = temps réel × rate, la recette compte la distance en temps réel)."""
    k = end
    while k > 0 and not valid(track[k - 1]):
        k -= 1
    if k == 0:
        return None
    v = track[k - 1]
    if k < end and track[k]["t"] - v["t"] >= 3 * sec:
        return None
    if t - v["t"] > 60 * sec:
        return None
    cog = sog = None
    if v["cog"] is not None and v["sog"] is not None:
        cog, sog = v["cog"], v["sog"]
    else:
        for j in range(k - 2, -1, -1):
            x = track[j]
            if v["t"] - x["t"] > 3 * sec:
                break
            if x["cog"] is not None and x["sog"] is not None:
                cog, sog = x["cog"], x["sog"]
                break
    if sog is None and heading_stw is not None:
        hs = heading_stw(v["t"])
        if hs is not None:
            cog, sog = hs
    if sog is None:
        return None
    d = sog * (t - v["t"]) / sec / rate
    c = math.radians(cog)
    lat, lon = shift(v["lat"], v["lon"], d * math.cos(c), d * math.sin(c))
    return lat, lon, k - 1, cog, sog, d


def dr_state(start, t, dr_max):
    return 2 if t - start["t"] > dr_max else 1
