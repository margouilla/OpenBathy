#!/usr/bin/env python3
# bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Archives d'essai de bathycore::util (tests/libs/data/archives/) : contenu SIMULÉ, reproductible.
#  - .zip : Python (zipfile), toujours régénérables ;
#  - .7z : outil 7zr de 7-Zip (même version que deps/lzma-26.06), donné par --7zr ; sans lui, les .7z
#    existants sont gardés et leur contenu est seulement vérifié.
# attendu.txt : « nom taille sha256 » de chaque fichier attendu après extraction.
# Usage : python tools/make_archives.py [--7zr chemin] [--check]
import argparse, hashlib, io, os, shutil, subprocess, sys, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "tests", "libs", "data", "archives")
FIXED_TIME = (2026, 11, 27, 12, 0, 0)

def lcg_bytes(n, seed):
    x, b = seed, bytearray(n)
    for i in range(n):
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        b[i] = x >> 16 & 0xFF
    return bytes(b)

def contents():
    t = "".join("sonde simulée %d ; 48.%04d N ; 4.%04d W ; z = %d.%02d m\n" % (i, i * 7 % 10000, i * 13 % 10000, i % 40, i % 100)
                for i in range(1000)).encode("utf-8")
    return {
        "LISEZMOI.txt": "Données SIMULÉES pour les essais de bathycore (aucune mesure réelle).\n".encode("utf-8"),
        "sondes.txt": t,
        "sous/dossier/données été.txt": ("accentué ж 🌊 simulé\n" * 200).encode("utf-8"),
        "grille.bin": lcg_bytes(15000, 1) + bytes(10000),
        "vide.txt": b"",
    }

def write_zips(c):
    def mk(name, comp, extra=None):
        with zipfile.ZipFile(os.path.join(OUT, name), "w", comp) as z:
            d = zipfile.ZipInfo("vide/", FIXED_TIME); d.external_attr = 0o40755 << 16
            z.writestr(d, b"")
            for k in sorted(c):
                z.writestr(zipfile.ZipInfo(k, FIXED_TIME), c[k], compress_type=comp)
            if extra: extra(z)
    mk("simule_deflate.zip", zipfile.ZIP_DEFLATED)
    mk("simule_stocke.zip", zipfile.ZIP_STORED)
    def evil(z):
        for n in ("../dehors.txt", "/absolu.txt", "C:/lecteur.txt", "a/../../b.txt"):
            z.writestr(zipfile.ZipInfo(n, FIXED_TIME), b"ne doit jamais etre ecrit")
    mk("simule_noms_dangereux.zip", zipfile.ZIP_DEFLATED, evil)

def write_7z(c, exe):
    tmp = tempfile.mkdtemp()
    try:
        for k, v in c.items():
            p = os.path.join(tmp, *k.split("/")); os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(v)
        os.makedirs(os.path.join(tmp, "vide"), exist_ok=True)
        for name, opts in (("simule_lzma2.7z", ["-m0=LZMA2"]), ("simule_lzma_bcj.7z", ["-m0=LZMA", "-mf=BCJ"]),
                           ("simule_copie.7z", ["-m0=Copy"]), ("simule_delta.7z", ["-mf=Delta:4", "-ms=off"])):
            out = os.path.abspath(os.path.join(OUT, name))
            if os.path.exists(out): os.remove(out)
            subprocess.run([exe, "a", "-bd", "-bso0", "-mtm=off", "-mtc=off", "-mta=off"] + opts + [out, "."],
                           cwd=tmp, check=True)
    finally:
        shutil.rmtree(tmp)

def expected(c):
    return "".join("%s %d %s\n" % (k, len(v), hashlib.sha256(v).hexdigest()) for k, v in sorted(c.items()))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--7zr", dest="sz"); ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    c = contents()
    att = os.path.join(OUT, "attendu.txt")
    if a.check:
        ok = open(att, encoding="utf-8").read() == expected(c)
        print("attendu.txt :", "à jour" if ok else "DIFFÉRENT"); return 0 if ok else 1
    os.makedirs(OUT, exist_ok=True)
    write_zips(c)
    if a.sz: write_7z(c, a.sz)
    open(att, "w", encoding="utf-8", newline="\n").write(expected(c))
    print("archives écrites dans", os.path.normpath(OUT))
    return 0

if __name__ == "__main__":
    sys.exit(main())
