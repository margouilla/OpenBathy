#!/usr/bin/env python3
# OpenBathy - outils : incertitude verticale tvu (recette « direct » 0.9), calcul indépendant pour les essais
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
"""Incertitude verticale `tvu` de la recette « direct » 0.9 (A-VALIDER Q41), écrite d'après le contrat C2 § 2 bis,
sans regarder le code C++ de HydroBridge.

tvu (m, 95 %, profondeur sous la surface, marée exclue) = 1,96 × √(a² + (b × profondeur)² + immersion² + pilonnement²)
- a, b, immersion : réglages du sondeur (« sounders[].tvu »), sinon ceux de la section « tvu » (0,10 m, 0,005,
  0,05 m) ;
- pilonnement : 0,05 m s'il est appliqué à la sonde, 0,25 m (forfait) sinon ;
- plus, si l'assiette n'est pas appliquée : bras de levier horizontal du sondeur (avant, tribord) × sin 5° ;
- inconnue si l'immersion l'est (profondeur donnée sous le transducteur).
"""
import math

DEFAULT = {"a_m": 0.10, "b": 0.005, "draft_m": 0.05}
HEAVE_M = 0.05
HEAVE_MISSING_M = 0.25
ATTITUDE_MISSING_DEG = 5.0


def params(settings, key):
    """Réglages d'un sondeur d'après le registre des essais (dict « hydrobridge.json ») : section « tvu », puis
    « sounders[].tvu » de la clé (valeurs absentes : celles de la section)."""
    settings = settings or {}
    p = dict(DEFAULT)
    top = settings.get("tvu", {})
    for k in DEFAULT:
        if k in top:
            p[k] = top[k]
    p["heave_m"] = top.get("heave_m", HEAVE_M)
    p["heave_missing_m"] = top.get("heave_missing_m", HEAVE_MISSING_M)
    for s in settings.get("sounders", []):
        if s.get("key") == key and "tvu" in s:
            for k in DEFAULT:
                if k in s["tvu"]:
                    p[k] = s["tvu"][k]
    return p


def sounding_tvu(depth, draft_known, heave_applied, attitude_applied, lever, p=None):
    """tvu d'une sonde (m) ou None : depth = profondeur sous la surface (m) ; lever = décalage (avant, tribord, bas)
    du sondeur par rapport au GNSS ; p = params(…) (défaut : valeurs par défaut)."""
    if not draft_known:
        return None
    p = p or params(None, None)
    h = p["heave_m"] if heave_applied else p["heave_missing_m"]
    u = 1.96 * math.sqrt(p["a_m"] ** 2 + (p["b"] * depth) ** 2 + p["draft_m"] ** 2 + h * h)
    if not attitude_applied:
        u += math.hypot(lever[0], lever[1]) * math.sin(math.radians(ATTITUDE_MISSING_DEG))
    return u


def tvu_text(u):
    """tvu écrite dans les fichiers attendus : « - » si inconnue."""
    return "-" if u is None else "%.4f" % u
