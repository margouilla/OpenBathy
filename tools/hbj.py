#!/usr/bin/env python3
# bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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
"""Journal de session .hbj (contrat C2 v0.13, § 6) — implémentation Python de référence.

Écrite d'après le contrat seul, indépendamment du code C++ de bathycore/model, pour servir de
lecture croisée. Python >= 3.10, bibliothèque standard seule.

Commandes :
  hbj.py dump <fichier.hbj> [--csv sortie.csv]        entête sur stderr, sondes en CSV
  hbj.py compare <fichier.hbj> <attendu.csv>          code 0 si les sondes sont identiques au bit près
  hbj.py check <fichier.hbj>                          liste les reculs de t dans un flux (G5) ; code 1 s'il y en a
  hbj.py write <entree.csv> <sortie.hbj> [--mask N] [--simulated] [--datum] [--json TEXTE] [--uuid HEX]
  hbj.py from-truth <truth_depth.csv> <sortie.hbj>    vérité terrain HydroSim -> .hbj (données simulées)

CSV des sondes : une ligne par sonde, colonnes CSV_FIELDS ; valeur absente = champ vide.
Les flottants sont écrits par repr() : relus, ils redonnent exactement la même valeur.
"""

from __future__ import annotations

import argparse
import csv
import math
import struct
import sys
import uuid as uuidlib
from dataclasses import dataclass, field

MAGIC = b"HBJ1"
VERSION = 1
FIXED_HEADER = 40          # octets avant le bloc JSON
BASE_RECORD = 36           # enregistrement sans extension
EXT_RECORD = 52            # avec les attributs de fond
THU_RECORD = 56            # avec thu (contrat C2 v0.13)

# masque des champs présents (§ 6.3)
M_TVU, M_FIX, M_BI, M_E1, M_E2, M_FKHZ, M_CHAN, M_THU = (1 << i for i in range(8))
M_EXTENSION = M_BI | M_E1 | M_E2 | M_FKHZ | M_CHAN
M_KNOWN = 0xFF
M_KNOWN_V012 = 0x7F        # champs connus jusqu'au contrat v0.12 (sans thu)

# qualité (§ 6.4)
VALID, DOUBTFUL, REJECTED, INTERPOLATED = 0, 1, 2, 3

CSV_FIELDS_V012 = ["t_us", "lat", "lon", "z", "tvu", "state", "simulated", "dr", "replay", "edited",
                   "stream", "fix", "bi", "e1", "e2", "f_khz", "chan"]
CSV_FIELDS = CSV_FIELDS_V012 + ["thu"]   # colonne thu facultative à la lecture (CSV d'avant v0.13)


class HbjError(Exception):
    """Fichier refusé (message en français, destiné à l'utilisateur)."""


@dataclass
class Sounding:
    t_us: int
    lat: float
    lon: float
    z: float
    tvu: float | None = None
    state: int = VALID
    simulated: bool = False
    dr: bool = False
    replay: bool = False
    edited: bool = False
    stream: int = 0
    fix: int | None = None
    bi: float | None = None
    e1: float | None = None
    e2: float | None = None
    f_khz: int | None = None
    chan: int | None = None
    thu: float | None = None


@dataclass
class Header:
    version: int = VERSION
    record_size: int = BASE_RECORD
    header_size: int = 0
    mask: int = 0
    simulated: bool = False
    zref_datum: bool = False
    session: bytes = bytes(16)
    json_text: str = ""
    reserved: int = 0
    extra: dict = field(default_factory=dict)


def dataclasses_replace(s: "Sounding", **kw) -> "Sounding":
    """Copie d'une sonde avec des champs changés."""
    import dataclasses
    return dataclasses.replace(s, **kw)


def f32(x: float) -> float:
    """Valeur exacte d'un float32 (arrondi comme à l'écriture)."""
    return struct.unpack("<f", struct.pack("<f", x))[0]


def _absent_f(x: float | None) -> float:
    return math.nan if x is None else x


# ---------------------------------------------------------------- écriture

def encode_header(h: Header) -> bytes:
    js = h.json_text.encode("utf-8")
    size = h.header_size or (FIXED_HEADER + len(js) + 7) // 8 * 8
    flags = (1 if h.simulated else 0) | (2 if h.zref_datum else 0)
    out = MAGIC + struct.pack("<HHIIHH", h.version, h.record_size, size, h.mask, flags, h.reserved)
    out += h.session + struct.pack("<I", len(js)) + js
    if len(out) > size:
        raise ValueError("taille d'entête trop petite pour le bloc JSON")
    return out + bytes(size - len(out))


def encode_record(s: Sounding, mask: int, record_size: int, fill: int = 0) -> bytes:
    if not 0 <= s.stream <= 4095:
        raise ValueError(f"flux {s.stream} hors de 0..4095")
    fix = 0
    if mask & M_FIX:
        if s.fix is None or not 0 <= s.fix <= 15:
            raise ValueError(f"code fix {s.fix} hors de 0..15")
        fix = s.fix
    q = (s.state & 3) | (4 if s.simulated else 0) | (8 if s.dr else 0) \
        | (16 if s.replay else 0) | (32 if s.edited else 0)
    tvu = _absent_f(s.tvu) if mask & M_TVU else math.nan
    rec = struct.pack("<qddffHH", s.t_us, s.lat, s.lon, s.z, tvu, q, (s.stream & 0xFFF) | (fix << 12))
    if record_size >= EXT_RECORD:
        bi = _absent_f(s.bi) if mask & M_BI else math.nan
        e1 = _absent_f(s.e1) if mask & M_E1 else math.nan
        e2 = _absent_f(s.e2) if mask & M_E2 else math.nan
        fk = (s.f_khz or 0) if mask & M_FKHZ else 0
        ch = (255 if s.chan is None else s.chan) if mask & M_CHAN else 255
        rec += struct.pack("<fffHBB", bi, e1, e2, fk, ch, 0)
    if record_size >= THU_RECORD and mask & M_THU:   # sans le bit : octets de remplissage (fichier d'avant thu)
        rec += struct.pack("<f", _absent_f(s.thu))
    if record_size < len(rec):           # seulement pour fabriquer des fichiers invalides
        return rec[:record_size]
    return rec + bytes([fill]) * (record_size - len(rec))


def order_message(stream: int, index: int, t: int, prev: int) -> str:
    """Motif d'un refus d'ordre (G5) ; même texte que l'écrivain C++."""
    return (f"flux {stream} : sonde {index} du lot à t = {t} µs, antérieure à la précédente "
            f"du même flux (t = {prev} µs)")


class Writer:
    """Écriture par lots (§ 6.5) : dans un même flux, t croissant ou égal (G5), contrôlé dans le lot et par
    rapport à la dernière sonde écrite du flux ; un lot refusé n'écrit rien (ValueError)."""

    def __init__(self, path: str, h: Header, fill: int = 0):
        if h.record_size == 0:
            h.record_size = THU_RECORD if h.mask & M_THU else EXT_RECORD if h.mask & M_EXTENSION else BASE_RECORD
        self.h, self.fill = h, fill
        self.last: dict[int, int] = {}
        self.fh = open(path, "wb")
        self.fh.write(encode_header(h))

    def last_time(self, stream: int) -> int | None:
        return self.last.get(stream)

    def append(self, soundings: list[Sounding]) -> None:
        seen: dict[int, int] = {}
        for i, s in enumerate(soundings):
            prev = seen.get(s.stream, self.last.get(s.stream))
            if prev is not None and s.t_us < prev:
                raise ValueError(order_message(s.stream, i, s.t_us, prev))
            seen[s.stream] = s.t_us
        data = b"".join(encode_record(s, self.h.mask, self.h.record_size, self.fill) for s in soundings)
        self.fh.write(data)
        self.last.update(seen)

    def close(self) -> None:
        self.fh.close()


def write_hbj(path: str, soundings: list[Sounding], h: Header, fill: int = 0) -> None:
    w = Writer(path, h, fill)
    try:
        w.append(soundings)
    finally:
        w.close()


def order_violations(soundings: list[Sounding]) -> list[str]:
    """Reculs de t dans un même flux (G5), pour un fichier existant ; la lecture ne les refuse pas."""
    last: dict[int, int] = {}
    out = []
    for i, s in enumerate(soundings):
        prev = last.get(s.stream)
        if prev is not None and s.t_us < prev:
            out.append(f"flux {s.stream} : sonde {i} à t = {s.t_us} µs, antérieure à la précédente "
                       f"du même flux (t = {prev} µs)")
        last[s.stream] = s.t_us
    return out


# ---------------------------------------------------------------- lecture

def decode_header(data: bytes, file_size: int) -> Header:
    if len(data) < FIXED_HEADER or data[:4] != MAGIC:
        raise HbjError("signature HBJ1 absente : ce n'est pas un journal .hbj")
    version, rsize, hsize, mask, flags, reserved = struct.unpack_from("<HHIIHH", data, 4)
    if version != VERSION:
        raise HbjError(f"version de format {version} inconnue (seule la version {VERSION} est lue)")
    if rsize < BASE_RECORD:
        raise HbjError(f"taille d'enregistrement {rsize} trop petite (au moins {BASE_RECORD})")
    (jlen,) = struct.unpack_from("<I", data, 36)
    if hsize % 8 or hsize < FIXED_HEADER + jlen or hsize > file_size:
        raise HbjError(f"taille d'entête {hsize} incohérente")
    js = data[FIXED_HEADER:FIXED_HEADER + jlen].decode("utf-8")
    return Header(version, rsize, hsize, mask, bool(flags & 1), bool(flags & 2), bytes(data[20:36]), js, reserved)


def decode_record(b: bytes, h: Header) -> Sounding:
    t, lat, lon, z, tvu, q, sw = struct.unpack_from("<qddffHH", b, 0)
    m = h.mask

    def opt(v: float, bit: int) -> float | None:
        return None if not (m & bit) or math.isnan(v) else v

    s = Sounding(t, lat, lon, z, opt(tvu, M_TVU), q & 3, bool(q & 4), bool(q & 8), bool(q & 16),
                 bool(q & 32), sw & 0xFFF, (sw >> 12) if m & M_FIX else None)
    if h.record_size >= EXT_RECORD:
        bi, e1, e2, fk, ch, _ = struct.unpack_from("<fffHBB", b, 36)
        s.bi, s.e1, s.e2 = opt(bi, M_BI), opt(e1, M_E1), opt(e2, M_E2)
        s.f_khz = fk if (m & M_FKHZ) and fk != 0 else None
        s.chan = ch if (m & M_CHAN) and ch != 255 else None
    if h.record_size >= THU_RECORD:     # octets au-delà de 56 : inconnus, ignorés
        (thu,) = struct.unpack_from("<f", b, 52)
        s.thu = opt(thu, M_THU)
    return s


def read_hbj(path: str) -> tuple[Header, list[Sounding]]:
    with open(path, "rb") as fh:
        data = fh.read()
    h = decode_header(data, len(data))
    n = (len(data) - h.header_size) // h.record_size      # dernier enregistrement incomplet ignoré
    out = []
    for i in range(n):
        off = h.header_size + i * h.record_size
        out.append(decode_record(data[off:off + h.record_size], h))
    return h, out


# ---------------------------------------------------------------- CSV

def _fmt(v) -> str:
    if v is None:
        return ""
    if isinstance(v, bool):
        return "1" if v else "0"
    if isinstance(v, float):
        return repr(v)
    return str(v)


def soundings_to_csv(soundings: list[Sounding], out, fields: list[str] = CSV_FIELDS) -> None:
    w = csv.writer(out, lineterminator="\n")
    w.writerow(fields)
    for s in soundings:
        w.writerow([_fmt(getattr(s, k)) for k in fields])


def soundings_from_csv(path: str) -> list[Sounding]:
    ints = {"t_us", "state", "stream", "fix", "f_khz", "chan"}
    bools = {"simulated", "dr", "replay", "edited"}
    out = []
    with open(path, newline="", encoding="utf-8") as fh:
        for row in csv.DictReader(fh):
            kw = {}
            for k in CSV_FIELDS:
                v = row.get(k) or ""
                if v == "":
                    kw[k] = None
                elif k in ints:
                    kw[k] = int(v)
                elif k in bools:
                    kw[k] = v == "1"
                else:
                    kw[k] = float(v)
            for k in bools:
                kw[k] = bool(kw[k])
            kw["state"] = kw["state"] or 0
            kw["stream"] = kw["stream"] or 0
            out.append(Sounding(**kw))
    return out


def same(a: Sounding, b: Sounding) -> bool:
    """Égalité au bit près ; les flottants 32 bits sont comparés après arrondi float32."""
    single = {"z", "tvu", "bi", "e1", "e2", "thu"}
    for k in CSV_FIELDS:
        x, y = getattr(a, k), getattr(b, k)
        if k in single and x is not None and y is not None:
            x, y = f32(x), f32(y)
        if x != y:
            return False
    return True


# ---------------------------------------------------------------- vérité terrain HydroSim

TRUTH_JSON_KEYS = ("hb_version", "proto", "datum", "recipe", "hydrosim_session", "created_us", "streams")


def from_truth(path: str) -> tuple[list[Sounding], list[str]]:
    """truth_depth.csv -> sondes : z = fond sous la surface (zref surface), outlier -> douteux, simulé.
    Un flux par sondeur, numéroté dans l'ordre d'apparition ; ni tvu ni fix (absents de la vérité).
    Export de post-traitement : sondes triées par t (tri stable), donc chaque flux croissant (G5)."""
    devices: list[str] = []
    out = []
    with open(path, newline="", encoding="utf-8") as fh:
        for row in csv.DictReader(fh):
            dev = row["device"]
            if dev not in devices:
                devices.append(dev)
            out.append(Sounding(t_us=int(row["t_us"]), lat=float(row["footprint_lat"]),
                                lon=float(row["footprint_lon"]), z=float(row["seabed_below_surface_m"]),
                                state=DOUBTFUL if row["outlier"] else VALID, simulated=True,
                                stream=devices.index(dev)))
    out.sort(key=lambda s: s.t_us)
    return out, devices


def truth_json(devices: list[str], session: str, created_us: int, streams_extra: dict | None = None) -> str:
    import json
    streams = []
    for i, d in enumerate(devices):
        s = {"id": i, "sensor": d, "zref": "surface"}
        s.update((streams_extra or {}).get(d, {}))
        streams.append(s)
    doc = {"hb_version": "bathycore-hbj.py/0.1.0", "proto": "1.2", "datum": None, "recipe": None,
           "hydrosim_session": session, "created_us": created_us, "streams": streams}
    return json.dumps(doc, ensure_ascii=False, separators=(",", ":"))


# ---------------------------------------------------------------- ligne de commande

def utf8_console() -> None:
    """Sorties en UTF-8 quelle que soit la page de code de la console (Windows)."""
    for s in (sys.stdout, sys.stderr):
        if hasattr(s, "reconfigure"):
            s.reconfigure(encoding="utf-8", errors="replace")


def main(argv: list[str] | None = None) -> int:
    utf8_console()
    p = argparse.ArgumentParser(description="journal de session .hbj (contrat C2 v0.13, § 6)")
    sub = p.add_subparsers(dest="cmd", required=True)
    d = sub.add_parser("dump")
    d.add_argument("hbj")
    d.add_argument("--csv")
    c = sub.add_parser("compare")
    c.add_argument("hbj")
    c.add_argument("csv")
    w = sub.add_parser("write")
    w.add_argument("csv")
    w.add_argument("hbj")
    w.add_argument("--mask", type=lambda s: int(s, 0), default=0)
    w.add_argument("--simulated", action="store_true")
    w.add_argument("--datum", action="store_true")
    w.add_argument("--json", default="{}")
    w.add_argument("--uuid", default="00" * 16)
    w.add_argument("--lot", type=int, default=0, help="taille des lots (0 : un seul lot)")
    k = sub.add_parser("check")
    k.add_argument("hbj")
    t = sub.add_parser("from-truth")
    t.add_argument("truth")
    t.add_argument("hbj")
    t.add_argument("--session", default="")
    t.add_argument("--uuid", default=None)
    a = p.parse_args(argv)

    try:
        if a.cmd == "dump":
            h, ss = read_hbj(a.hbj)
            print(f"version {h.version}, enregistrement {h.record_size} o, entête {h.header_size} o, "
                  f"masque 0x{h.mask:x}, simulé {int(h.simulated)}, zref datum {int(h.zref_datum)}, "
                  f"session {uuidlib.UUID(bytes=h.session)}, {len(ss)} sondes", file=sys.stderr)
            print(f"JSON : {h.json_text}", file=sys.stderr)
            if a.csv:
                with open(a.csv, "w", newline="", encoding="utf-8") as fh:
                    soundings_to_csv(ss, fh)
            else:
                soundings_to_csv(ss, sys.stdout)
        elif a.cmd == "compare":
            _, got = read_hbj(a.hbj)
            want = soundings_from_csv(a.csv)
            if len(got) != len(want):
                print(f"ÉCHEC : {len(got)} sondes lues, {len(want)} attendues", file=sys.stderr)
                return 1
            for i, (x, y) in enumerate(zip(got, want)):
                if not same(x, y):
                    print(f"ÉCHEC : sonde {i} différente\n  lue     {x}\n  attendue {y}", file=sys.stderr)
                    return 1
            print(f"{a.hbj} : {len(got)} sondes identiques")
        elif a.cmd == "check":
            _, ss = read_hbj(a.hbj)
            bad = order_violations(ss)
            for line in bad:
                print(line)
            print(f"{a.hbj} : {len(ss)} sondes, {len(bad)} recul(s) de t dans un flux")
            return 1 if bad else 0
        elif a.cmd == "write":
            ss = soundings_from_csv(a.csv)
            wr = Writer(a.hbj, Header(mask=a.mask, record_size=0, simulated=a.simulated,
                                      zref_datum=a.datum, session=bytes.fromhex(a.uuid), json_text=a.json))
            try:
                step = a.lot or max(len(ss), 1)
                for k in range(0, len(ss), step):
                    wr.append(ss[k:k + step])
            finally:
                wr.close()
        elif a.cmd == "from-truth":
            ss, devs = from_truth(a.truth)
            sess = bytes.fromhex(a.uuid) if a.uuid else bytes(16)
            write_hbj(a.hbj, ss, Header(record_size=0, simulated=True, session=sess,
                                        json_text=truth_json(devs, a.session, ss[0].t_us if ss else 0)))
            print(f"{len(ss)} sondes écrites dans {a.hbj}")
    except HbjError as e:
        print(f"refusé : {e}", file=sys.stderr)
        return 3
    except ValueError as e:  # écriture refusée (flux, fix, ordre G5) : rien n'a été écrit après l'entête
        print(f"écriture refusée : {e}", file=sys.stderr)
        return 4
    return 0


if __name__ == "__main__":
    sys.exit(main())
