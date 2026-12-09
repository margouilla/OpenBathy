#!/usr/bin/env python3
# OpenBathy - outils : contrôle d'un exécutable ou d'une bibliothèque macOS avant de l'envoyer (T15)
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""Contrôle d'un binaire Mach-O fait par la CI macOS, pour qu'il se lance sur le Mac d'un utilisateur :
  - architectures : celles demandées (--archs arm64,x86_64) sont toutes présentes ;
  - macOS minimum (LC_BUILD_VERSION / LC_VERSION_MIN_MACOSX) de chaque architecture <= --min-macos ;
  - dépendances (otool -L) : bibliothèques du système (/usr/lib, /System/Library) seulement, ou commençant par un
    préfixe --allow (ex. @executable_path/../Frameworks/libwx_ pour le wxWidgets livré dans OpenCPN.app) ;
    jamais /usr/local, /opt/homebrew, un chemin de la machine de compilation ou @rpath ;
  - signature : valide (codesign --verify --strict) ; sur Apple Silicon, un binaire arm64 non signé est tué au
    lancement ; une signature ad hoc suffit (pas de compte développeur) ;
  - --run « arg » : lance le binaire avec cet argument (architecture de la machine) et exige le code 0.
Usage : check_macos_binary.py <binaire> --archs arm64,x86_64 [--min-macos 11.0] [--allow préfixe …] [--run=--version]
"""
import argparse, re, subprocess, sys


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def version_tuple(s):
    return tuple(int(x) for x in s.split("."))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("binary")
    ap.add_argument("--archs", required=True)
    ap.add_argument("--min-macos", help="macOS minimum le plus récent admis (sans : non contrôlé)")
    ap.add_argument("--allow", action="append", default=[])
    ap.add_argument("--run")
    a = ap.parse_args()
    errors = []

    rc, out = run(["lipo", "-archs", a.binary])
    have = set(out.split()) if rc == 0 else set()
    want = set(x for x in a.archs.replace(";", ",").split(",") if x)
    print("architectures :", " ".join(sorted(have)) or out.strip())
    if not want <= have:
        errors.append("architectures manquantes : " + " ".join(sorted(want - have)))

    for arch in sorted(have & want):
        rc, out = run(["otool", "-arch", arch, "-l", a.binary])
        mins = re.findall(r"(?:minos|version)\s+(\d+(?:\.\d+)+)\s*\n\s*sdk", out)
        if not mins:
            errors.append("%s : macOS minimum introuvable (otool -l)" % arch)
            continue
        print("%s : macOS minimum %s" % (arch, mins[0]))
        if a.min_macos and version_tuple(mins[0]) > version_tuple(a.min_macos):
            errors.append("%s : macOS minimum %s > %s" % (arch, mins[0], a.min_macos))
        rc, out = run(["otool", "-arch", arch, "-D", a.binary])
        own = {l.strip() for l in out.splitlines()[1:] if l.strip()}  # nom d'installation d'une bibliothèque
        rc, out = run(["otool", "-arch", arch, "-L", a.binary])
        for line in out.splitlines()[1:]:
            lib = line.strip().split(" (compatibility")[0].strip()
            if not lib or lib.endswith(":") or lib in own:
                continue
            if lib.startswith(("/usr/lib/", "/System/Library/")) or any(lib.startswith(p) for p in a.allow):
                continue
            errors.append("%s : dépendance hors du système : %s" % (arch, lib))

    rc, out = run(["codesign", "--verify", "--strict", "--verbose=2", a.binary])
    print("signature :", out.strip().replace("\n", " | "))
    if rc:
        errors.append("signature absente ou invalide")
    rc, out = run(["codesign", "-d", "--verbose=2", a.binary])
    sig = re.search(r"Signature=(\S+)", out)
    print("type de signature :", sig.group(1) if sig else "?")

    if a.run:
        rc, out = run([a.binary, a.run])
        print("lancement (%s) : code %d : %s" % (a.run, rc, out.strip()[:200]))
        if rc:
            errors.append("le binaire ne se lance pas")

    for e in errors:
        print("ÉCHEC :", e)
    print("binaire macOS : %s" % ("conforme" if not errors else "ÉCHEC"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
