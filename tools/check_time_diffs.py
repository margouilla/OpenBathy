#!/usr/bin/env python3
# OpenBathy - BathyView
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Essai « bathyview_time_diffs » : aucun délai de BathyView n'est compté par wxLongLong::ToLong(). Sous Windows, long
# a 32 bits : l'horloge en ms depuis 1970 (wxGetLocalTimeMillis) n'y tient pas, et un écart compté depuis l'instant 0
# (« jamais essayé ») change de signe tous les 24,9 jours ; le 2026-12-18, il était négatif et le direct n'était plus
# jamais rangé (première mise en grille et première imagerie toujours remises). Délais : SinceMs / pd::ElapsedMs.
# Usage : python tools/check_time_diffs.py <dossier des sources de BathyView>
import pathlib, re, sys

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "plugins/bathyview/src")
bad = []
for f in sorted(root.rglob("*")):
    if f.suffix not in (".cpp", ".h", ".inc"):
        continue
    for n, line in enumerate(f.read_text(encoding="utf-8").splitlines(), 1):
        code = line.split("//", 1)[0]
        # ).ToLong() : valeur d'une expression wxLongLong (écart de temps) ; GetSeconds().ToLong() (secondes) admis
        for m in re.finditer(r"\)\s*\.\s*ToLong\s*\(\s*\)", code):
            if not re.search(r"GetSeconds\s*\(\s*\)\s*$", code[: m.start() + 1]):
                bad.append(f"{f}:{n}: {line.strip()}")
if bad:
    print("Écart de temps tronqué à 32 bits par ToLong() (utiliser SinceMs / pd::ElapsedMs) :")
    print("\n".join(bad))
    sys.exit(1)
print("Aucun écart de temps tronqué par ToLong()")
