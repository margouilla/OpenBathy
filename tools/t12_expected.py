#!/usr/bin/env python3
# OpenBathy - outils : lecture d'un serveur Signal K, calcul indépendant pour les essais de HydroBridge (T12)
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
"""Calcule, indépendamment du code C++ de HydroBridge, les sondes que la recette « direct » 0.11 doit produire à
partir des messages reçus d'un vrai serveur Signal K (signalk-server) alimenté par HydroSim : lignes « sk » de
tests/hydrobridge/data/hydrosim_signalk_t12.tsv (données SIMULÉES ; consigne T12, A-VALIDER Q42). Les autres lignes
de la capture (ce que HydroSim a envoyé au serveur) ne sont pas lues par HydroBridge.

Capture (set_t12.json = set_t11.json, sorties vers le serveur) : HS75 (adresse 10) et DST810 (adresse 35) en
NMEA 2000 (passerelle YD), DST810 aussi en NMEA 0183 (sonde0183 : DPT et DBT), Garmin GPS 19x en NMEA 0183
(gnss0183 : RMC et GGA) ; défauts de T11. Le serveur les publie sous les sources `n2k.c0789100e82c18d6` (HS75),
`n2k.c078880010efade2` (DST810), `sonde0183.SD`, `gnss0183.GP`.

Règles de la recette 0.10 (écrites d'après A-VALIDER Q42) et 0.11 (arrêts du serveur, A-VALIDER Q44 a : règles
dans DirectRecipe.h et t11_expected.sk_time) ; le reste : t11_expected.py (récepteurs, contrôles des
positions, choix du récepteur, estime, sondes, horloge) :
- message « hello » (à chaque connexion) : les valeurs reçues moins de 1 s après sont celles du cache du serveur,
  écartées ; delta : valeurs du navire (contexte absent, « vessels.self » ou celui du hello), dans l'ordre ;
- chaque `$source` est un appareil : récepteur GNSS et sondeur « sk/<$source> » ; instant de chaque mesure :
  réception − latence de la connexion (le `timestamp` du serveur n'est jamais lu), sondes : réception − latence du
  sondeur ; `navigation.datetime` : repère d'horloge (+ latence de la connexion, comme NMEA 2000) ;
- qualité (`methodQuality` → code fix de C2 § 2 bis, satellites, HDOP) : la dernière reçue de la source ; code non
  valable : fix perdu annoncé (comme un 129029 sans position) ;
- le serveur envoie la qualité d'un message après sa position (129029, GGA) : chaque position ouvre une « seconde »
  de 0,3 s ; une qualité reçue dans cette seconde corrige la position retenue si elle vient du même PGN ou, venue
  de NMEA 0183 (`source.sentence`), de n'importe quelle phrase (les sondes résolues avant la correction ont vu la
  position d'avant) ; une position d'une autre phrase NMEA 0183 dans la seconde (GGA après RMC) est écartée ; avant
  toute qualité : NMEA 0183, code 1 ; sinon (129025 avant tout 129029), position écartée jusqu'à 3 s après la
  première, puis code 1 ;
- route et vitesse fond : rattachées à la dernière position de la source (comme 129026) quand les deux sont reçues
  à moins de 0,3 s l'une de l'autre ;
- profondeur sous le transducteur : DPT retenue, DBT de la même source écartée ; NMEA 2000 : chemin unique ;
- cap vrai (rad → °), assiette (roulis, tangage), pilonnement : séries de t11_expected.py.

  t12_expected.py                  écrit tests/hydrobridge/data/hydrosim_c2_attendu_t12.tsv
  t12_expected.py --check          vérifie qu'il est reproduit (ctest hydrobridge_t12_attendu)
  t12_expected.py --compteurs F    compare l'horloge, les compteurs GNSS et les changements de récepteur écrits par
                                   l'essai C++ (--compteurs)
  t12_expected.py --verite V --defauts D
                                   comparaison à la vérité de HydroSim et aux défauts injectés (seuils de T11)
"""

from __future__ import annotations

import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I : le dossier du script n'est pas dans le chemin
import c2_expected as c2  # noqa: E402
import gnss_rules as gnss  # noqa: E402
import n2k_expected as n2k  # noqa: E402
import t10_expected as t10  # noqa: E402
import t11_expected as t11  # noqa: E402
import tvu_rules  # noqa: E402

DATA = c2.DATA
CAPTURE = os.path.join(DATA, "hydrosim_signalk_t12.tsv")
OUT = os.path.join(DATA, "hydrosim_c2_attendu_t12.tsv")
SET = os.path.join(DATA, "set_t12.json")
START_NS = t10.START_NS
HS75 = "n2k.c0789100e82c18d6"
DST810 = "n2k.c078880010efade2"

# Réglages (fragment de hydrobridge.json relu par l'essai C++) : une connexion Signal K (latence 0,05 s : celle de
# la dorsale NMEA 2000 de T11, le serveur ajoute quelques ms), sondeurs de T11 sous leurs sources Signal K ; session
# simulée (le serveur ne relaie pas la marque $PHBSIM ni le PGN 126996 simulé)
SETTINGS = {
    "simulation": True,
    "connections": [{"name": "sk", "kind": "signalk", "address": "127.0.0.1", "port": 3000, "latency_s": 0.05}],
    "sounders": [{"key": "sk/" + DST810, "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8], "latency_s": 0.05},
                 {"key": "sk/sonde0183.SD", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8],
                  "latency_s": 0.2}]}


def read_message(text, self_ctx):
    """(genre, valeurs, contexte du navire) d'un message : « hello », « delta » (valeurs du navire), « other »,
    « unreadable » ; valeur : {source, sentence, path, value}."""
    try:
        j = json.loads(text)
    except ValueError:
        return "unreadable", [], self_ctx
    if not isinstance(j, dict):
        return "unreadable", [], self_ctx
    if "updates" not in j:
        if "self" in j and "version" in j:
            return "hello", [], j["self"] if isinstance(j["self"], str) else ""
        return "other", [], self_ctx
    if "context" in j:
        c = j["context"] if isinstance(j["context"], str) else ""
        if c != "vessels.self" and c != self_ctx and not (self_ctx == "" and c.startswith("vessels.")):
            return "other", [], self_ctx
    values = []
    for u in j["updates"] if isinstance(j["updates"], list) else []:
        if not isinstance(u, dict):
            continue
        so = u.get("source") if isinstance(u.get("source"), dict) else {}
        src = u.get("$source") if isinstance(u.get("$source"), str) else ""
        if not src and so:
            src = so.get("label", "") if isinstance(so.get("label"), str) else ""
            sub = so.get("src", so.get("talker", ""))
            if isinstance(sub, str) and sub:
                src += "." + sub
        sentence = so.get("sentence", "") if isinstance(so.get("sentence"), str) else ""
        pgn = so["pgn"] if isinstance(so.get("pgn"), int) and not isinstance(so.get("pgn"), bool) else -1
        for v in u.get("values", []) if isinstance(u.get("values"), list) else []:
            if isinstance(v, dict) and isinstance(v.get("path"), str) and v["path"]:
                values.append({"source": src, "sentence": sentence, "pgn": pgn, "path": v["path"],
                               "value": v.get("value")})
    return "delta", values, self_ctx


def sk_events(rows):
    """Messages de la connexion Signal K : [(réception (ns, temps simulé), (genre, valeurs))]."""
    out, self_ctx = [], ""
    for t, o, b in rows:
        if o != "sk":
            continue
        kind, values, self_ctx = read_message(b.decode("utf-8"), self_ctx)
        out.append((int(round(t * 1e6)) * 1000, (kind, values)))
    return out


# Comparaison à la vérité : seuils de T11 (t11_expected.THRESHOLDS), sauf pour les sondes
# - du début de la lecture (ping avant START_EDGE_S) : 1 s de valeurs du cache du serveur écartées, premières
#   positions ;
# Ces sondes sont comptées et leurs erreurs affichées, sans seuil.
# Arrêts du serveur (position 129025 du HS75 reçue plus de STALL_S après son écriture par HydroSim ; capture : 0,3 à
# 0,65 s toutes les 60 s, à 18, 78, 138 et 198 s, sinon 11 ms en médiane ; ils viennent de signalk-server,
# tools/hydrosim_retard.py) : affichés seulement. Recette 0.10 : les sondes voisines, datées à la réception, étaient
# hors seuils (jusqu'à 1,5 m) ; recette 0.11 (redatage, A-VALIDER Q44 a) : elles sont dans les seuils ordinaires.
# Sondes à l'estime du récepteur attendues aussi dans les 1,3 s (t11_expected.EDGE_AFTER) qui suivent le début de
# l'estime du HS75 (60 s) : le serveur envoie la position du 129029 avant sa qualité ; la position, d'abord de la
# qualité précédente, entre dans la piste, puis sa qualité (estime) la corrige et fait passer au Garmin.
START_EDGE_S = 2.0
STALL_S = 0.1


def stalls(rows):
    """Arrêts mesurés [(début, fin)] (s) : écriture → réception des positions 129025 du HS75 retardées."""
    written, seen = {}, set()
    for t, pgn, _, src, _, data in n2k.messages(rows, "yd"):
        if pgn != 129025:
            continue
        v = n2k.decode(pgn, data)
        k = (round(v["lat"], 7), round(v["lon"], 7))
        if k in written:
            seen.add(k)  # position répétée (position figée) : écriture non identifiable
        written.setdefault(k, t)
    out = []
    for t, o, b in rows:
        if o != "sk" or t < 0:
            continue
        for u in json.loads(b.decode("utf-8")).get("updates", []):
            if u.get("$source") != HS75 or u.get("source", {}).get("pgn") != 129025:
                continue
            p = u["values"][0]["value"]
            k = (round(p["latitude"], 7), round(p["longitude"], 7))
            if k in written and k not in seen and STALL_S < t - written[k] < 2.0:
                out.append((written[k], t))
    merged = []
    for a, b in sorted(out):
        if merged and a <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], b))
        else:
            merged.append((a, b))
    return merged


def compute(rows, cfg=None):
    return t11.compute(rows, cfg=SETTINGS if cfg is None else cfg, sk_events=sk_events(rows))


def expected_text(res, clock, cnt) -> str:
    lines = ["# OpenBathy - sondes attendues de la recette « direct » 0.11 (données SIMULÉES), tools/t12_expected.py",
             "# capture tests/hydrobridge/data/%s (lignes sk : serveur Signal K) ; sondeurs sk/%s et sk/sonde0183.SD ;"
             " horloge du PC +%.1f s, %d ppm" % (os.path.basename(CAPTURE), DST810, t10.PC_OFFSET_NS / 1e9,
                                                 t10.PC_DRIFT_PPM),
             "# reglages\t" + json.dumps(SETTINGS, separators=(",", ":")),
             "# horloge\trepères %d, écartés %d, sauts %s ; sondes à l'heure du PC %d, mesures datées par leur réception"
             " %d, écartées %d, refusées (ordre) %d ; valeurs du cache du serveur écartées %d ; arrêts du serveur %d, valeurs redatées %d,"
             " profondeurs douteuses %d" % (
                 clock.marks, clock.rejected, ",".join("%+.4f s" % (j / 1e9) for _, j in clock.jumps),
                 cnt["system_time"], cnt["clock_fallback"], cnt["time_backwards"], cnt["refused"], cnt["sk_cached"],
                 cnt["sk_stalls"], cnt["sk_redated"], cnt["sk_doubtful"]),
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


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--verite", default=None)
    ap.add_argument("--defauts", default=None)
    ap.add_argument("--compteurs", default=None)
    a = ap.parse_args()
    rows = c2.load(CAPTURE)
    if a.verite:
        st = stalls(rows)
        print("arrêts mesurés : %s" % ", ".join("%.2f–%.2f s" % s for s in st))

        def excluded(tm):
            if tm < START_EDGE_S:
                return "début de la lecture"
            return None
        case = {"set": SET, "compute": lambda cfg: compute(rows, cfg), "settings": SETTINGS,
                "lag_key": lambda k: "35" if k == DST810 else "SD", "hs75": "sk/" + HS75, "name": "t12",
                "excluded": excluded,
                "dr_allowed": lambda faults: [(f["t"], f["t"] + t11.EDGE_AFTER) for f in faults
                                              if f["kind"] == "gnss_dr" and f["device"] == "hs75"]}
        return t11.truth_compare(rows, a.verite, a.defauts or os.path.join(DATA, "hydrosim_defauts_t12.tsv"), case)
    res, clock, cnt = compute(rows)
    if a.compteurs:
        return t11.compare_counters(a.compteurs, clock, cnt)
    text = expected_text(res, clock, cnt)
    print("%d sondes ; %d repères, %d écartés, sauts %s ; écartées (saut) %d, figées %d, changements %d, estime de "
          "HydroBridge %d ; cache du serveur %d valeurs" % (
              len(res), clock.marks, clock.rejected,
              [(round((g - START_NS) / 1e9, 3), s / 1e9) for g, s in clock.jumps], cnt["gnss_jumps"],
              cnt["gnss_frozen"], cnt["gnss_switches"], cnt["hb_dr"], cnt["sk_cached"]))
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
