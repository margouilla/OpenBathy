#!/usr/bin/env python3
# bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Contrôle de deps/ (D13) : chaque fichier du code tiers a l'empreinte SHA-256 notée dans deps/README.md, et
# aucun fichier n'est en plus ou en moins. Usage : python tools/check_deps.py
import hashlib, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "deps")

def main():
    text = open(os.path.join(ROOT, "README.md"), encoding="utf-8").read()
    noted = dict((p, h) for h, p in re.findall(r"^([0-9a-f]{64})  (\S.*)$", text, re.M))
    found = {}
    for r, _, fs in os.walk(ROOT):
        for f in fs:
            rel = os.path.relpath(os.path.join(r, f), ROOT).replace(os.sep, "/")
            if rel != "README.md":
                found[rel] = hashlib.sha256(open(os.path.join(r, f), "rb").read()).hexdigest()
    bad = 0
    for p in sorted(set(noted) | set(found)):
        if p not in found: print("absent :", p); bad += 1
        elif p not in noted: print("non noté dans README.md :", p); bad += 1
        elif noted[p] != found[p]: print("empreinte différente (fichier modifié ?) :", p); bad += 1
    print("deps/ : %d fichiers, %s" % (len(found), "conformes" if not bad else "%d écart(s)" % bad))
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
