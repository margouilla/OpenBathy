#!/usr/bin/env python3
# OpenBathy - outils : contrôle de la table de traduction de HydroBridge
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""Contrôle de apps/hydrobridge/src/app/LangEn.inc et LangRu.inc (consigne T05a, A-VALIDER Q25, Q45 b).

Toute chaîne passée à Tr("…") ou à Msg("…") (io/Message.h : texte traduit à l'affichage) dans apps/hydrobridge/src
et libs/sonar (journaux sonar et recalage, affichés par la commande sonar, T14c), libs/geo (GeoTIFF de la mosaïque, T14d),
libs/c2 (contacts exportés, T19h),
tout motif de perte de source (constantes de
`namespace reason` de io/Transport.h, kSilence de io/Connection.cpp, affichés traduits) et tout texte de la page web
(apps/hydrobridge/web : T('…') ou T('…', 'contexte') du JavaScript, data-t="…" [data-c="contexte"] du HTML ; clé
« contexte|texte » dans la table) doit avoir sa traduction anglaise et russe ; aucune entrée inutile ; mêmes {0}, {1}… des
deux côtés ; pas d'entrée en double.

Usage : check_lang.py [--root <dépôt>] [--missing]   (--missing : écrit les entrées manquantes, à compléter)
Code de sortie 0 si tout va bien, 1 sinon.
"""
import argparse
import pathlib
import re
import sys

LIT = r'"((?:[^"\\]|\\.)*)"'
# Tr("…") ou Msg("…", …) ; littéraux voisins réunis : Msg("a" "b")
TR = re.compile(r'\b(?:Tr|Msg)\(\s*((?:' + LIT + r'\s*)+)[,)]')
PIECE = re.compile(LIT)
REASON = re.compile(r'constexpr const char\* k\w+ = ' + LIT + ';')
ENTRY = re.compile(r'^\s*\{\s*' + LIT + r'\s*,\s*' + LIT + r'\s*\},\s*$')
PH = re.compile(r'\{(\d+)\}')
# T('…') ou T("…"), contexte facultatif : T('Début', 'carte')
JS_T = re.compile(r"""\bT\(\s*(['"])((?:(?!\1)[^\\]|\\.)*)\1\s*(?:,\s*(['"])([^'"]*)\3\s*)?\)""")
HTML_T = re.compile(r'data-t="([^"]*)"(\s+data-c="([^"]*)")?')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=str(pathlib.Path(__file__).resolve().parent.parent))
    ap.add_argument('--missing', action='store_true')
    a = ap.parse_args()
    root = pathlib.Path(a.root)
    src = root / 'apps' / 'hydrobridge' / 'src'
    used = {}
    files = sorted(src.rglob('*'))
    for lib in ('sonar', 'geo', 'c2'):
        files += sorted((root / 'libs' / lib).rglob('*'))
    for p in files:
        if p.suffix not in ('.cpp', '.h'):
            continue
        # lignes de commentaire écartées (exemples « Tr("…") » dans les explications)
        text = '\n'.join(l for l in p.read_text(encoding='utf-8').splitlines() if not l.lstrip().startswith('//'))
        for m in TR.finditer(text):
            fr = ''.join(x.group(1) for x in PIECE.finditer(m.group(1)))
            used.setdefault(fr, str(p.relative_to(root)))
        if p.name == 'Transport.h' or p.name == 'Connection.cpp':
            for m in REASON.finditer(text):
                used.setdefault(m.group(1), str(p.relative_to(root)))
    web = root / 'apps' / 'hydrobridge' / 'web'
    for p in sorted(web.glob('*.js')):
        text = '\n'.join(l for l in p.read_text(encoding='utf-8').splitlines() if not l.lstrip().startswith('//'))
        for m in JS_T.finditer(text):
            fr, ctx = m.group(2), m.group(4)
            used.setdefault((ctx + '|' if ctx else '') + fr, str(p.relative_to(root)))
    for p in sorted(web.glob('*.html')):
        for m in HTML_T.finditer(p.read_text(encoding='utf-8')):
            fr = m.group(1).replace('&amp;', '&')
            ctx = m.group(3)
            used.setdefault((ctx + '|' if ctx else '') + fr, str(p.relative_to(root)))
    errors = []
    total = 0
    for name in ('LangEn.inc', 'LangRu.inc'):  # anglais (Q25), russe (Q45 b)
        inc = src / 'app' / name
        table = {}
        for n, line in enumerate(inc.read_text(encoding='utf-8').splitlines(), 1):
            s = line.strip()
            if not s or s.startswith('//'):
                continue
            m = ENTRY.match(line)
            if not m:
                errors.append(f'{name}:{n} : ligne illisible')
                continue
            fr, tr = m.group(1), m.group(2)
            if fr in table:
                errors.append(f'{name}:{n} : entrée en double « {fr} »')
            table[fr] = tr
            if sorted(PH.findall(fr)) != sorted(PH.findall(tr)):
                errors.append(f'{name}:{n} : {{n}} différents dans « {fr} » / « {tr} »')
            if not tr:
                errors.append(f'{name}:{n} : traduction vide pour « {fr} »')
        missing = [k for k in used if k not in table]
        for k in missing:
            errors.append(f'{name} : sans traduction ({used[k]}) : « {k} »')
        for k in table:
            if k not in used:
                errors.append(f'{name} : entrée inutile : « {k} »')
        if a.missing and missing:
            print(f'// {name}')
            for k in missing:
                print('    {"%s", ""},' % k)
        total += len(table)
    if a.missing:
        return 0
    for e in errors:
        print(e)
    print(f'{len(used)} textes, {total} traductions (anglais et russe), {len(errors)} erreur(s)')
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
