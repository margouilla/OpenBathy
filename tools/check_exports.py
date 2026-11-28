#!/usr/bin/env python3
# bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Essai « exports » (D13, § 8.1) : un plugin qui embarque bathycore n'exporte aucun symbole de bathycore ni du
# code tiers de deps/ (miniz, SDK LZMA). Lit la table d'export du module :
#  - Windows : en-têtes PE lus directement (aucun outil) ; seuls les noms --allow sont acceptés ;
#  - Linux : nm -D --defined-only ; macOS : nm -gU.
# Usage : python tools/check_exports.py <module> --allow nom [--allow nom…] [--forbid motif…]
#   --forbid : motif (expression régulière) de noms interdits en plus (ex. espaces de noms du plugin, pour que
#              deux plugins qui partagent du code puissent être chargés ensemble)
#   --forbidden-only : sous Windows, les autres noms exportés sont admis (API d'OpenCPN, classes DECL_EXP)
import argparse, re, struct, subprocess, sys

# noms du code tiers (miniz, SDK LZMA) et de bathycore (C++ : « 9bathycore » dans le nom décoré)
FORBIDDEN = re.compile(r"(^_?(mz_|tinfl_|tdefl_|Sz|Lzma|Lzma2|Crc|Bcj2|Delta_|z7_|Z7_|x86_Convert|Bra|Cpu|"
                       r"compress|uncompress|crc32|adler32|inflate|deflate))|bathycore")
# symboles de l'éditeur de liens, sans rapport avec le code
LINKER = {"_init", "_fini", "_edata", "_end", "__bss_start", "_DYNAMIC", "_GLOBAL_OFFSET_TABLE_"}

def pe_exports(path):
    d = open(path, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0": raise SystemExit("pas un module PE : " + path)
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", d, opt)[0]
    ddir = opt + (96 if magic == 0x10B else 112)
    erva, esz = struct.unpack_from("<II", d, ddir)
    if erva == 0: return []
    secs = []
    for i in range(nsec):
        o = opt + optsz + 40 * i
        vsz, va, rawsz, raw = struct.unpack_from("<IIII", d, o + 8)
        secs.append((va, max(vsz, rawsz), raw))
    def off(rva):
        for va, sz, raw in secs:
            if va <= rva < va + sz: return raw + rva - va
        raise SystemExit("adresse hors sections")
    e = off(erva)
    nnames, names_rva = struct.unpack_from("<I", d, e + 24)[0], struct.unpack_from("<I", d, e + 32)[0]
    out = []
    for i in range(nnames):
        p = off(struct.unpack_from("<I", d, off(names_rva) + 4 * i)[0])
        out.append(d[p:d.index(b"\0", p)].decode("ascii", "replace"))
    return out

def nm_exports(path):
    if sys.platform == "darwin":
        cmd = ["nm", "-gU", path]
    else:
        cmd = ["nm", "-D", "--defined-only", path]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode: raise SystemExit("nm a échoué : " + r.stderr.strip())
    out = []
    for line in r.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 2:
            name = parts[-1]
            if sys.platform == "darwin" and name.startswith("_"): name = name[1:]
            out.append(name)
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("module"); ap.add_argument("--allow", action="append", default=[])
    ap.add_argument("--forbid", action="append", default=[])
    ap.add_argument("--forbidden-only", action="store_true",
                    help="Windows : ne refuser que les noms interdits (un DLL exporte aussi l'API d'OpenCPN)")
    a = ap.parse_args()
    extra = re.compile("|".join(a.forbid)) if a.forbid else None
    windows = a.module.lower().endswith(".dll")
    names = pe_exports(a.module) if windows else nm_exports(a.module)
    bad = [n for n in names if (FORBIDDEN.search(n) or (extra and extra.search(n))) and n not in a.allow]
    if windows and not a.forbidden_only: bad += [n for n in names if n not in a.allow and n not in bad]
    missing = [n for n in a.allow if n not in names]
    others = [n for n in names if n not in a.allow and n not in bad and n not in LINKER]
    for n in bad: print("exporté à tort :", n)
    for n in missing: print("absent de la table d'export :", n)
    if others: print("autres symboles exportés (code du plugin lui-même, non contrôlés) :", len(others))
    print("exports : %d symboles, %s" % (len(names), "conformes" if not bad and not missing else "ÉCHEC"))
    return 1 if bad or missing else 0

if __name__ == "__main__":
    sys.exit(main())
