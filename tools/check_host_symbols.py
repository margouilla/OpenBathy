#!/usr/bin/env python3
# OpenBathy - outils : symboles qu'un plugin OpenCPN demande à l'hôte (essai bathyview_symbols, T15)
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""Contrôle des symboles indéfinis de la bibliothèque du plugin (Linux : ELF ; macOS : Mach-O, universel compris).

Un symbole indéfini que l'hôte ne fournit pas empêche le chargement du plugin (« Symbol not found » dans
opencpn.log). Chaque symbole indéfini est rangé :
  - lié à une bibliothèque : versionné sous Linux (glibc, libstdc++, wxWidgets des distributions : WXU_3.2) ou, si
    wxWidgets n'est pas versionné (OpenCPN de Flathub), défini par une des libwx_* que charge le module (ldd),
    « from <bibliothèque> » sous macOS ; OpenGL (non versionné sous Linux) ; ou faible (n'empêche rien) ;
  - demandé à l'hôte (OpenCPN) : non versionné sous Linux, « dynamically looked up » sous macOS.
Échecs (catégories) :
  wx-debug       wxWidgets en mode débogage (wxTheAssertHandler, wxOnAssert, wxTrap, wxTrapInAssert,
                 wxSetDefaultAssertHandler) : OpenCPN pour macOS livre un wxWidgets compilé sans (wxDEBUG_LEVEL=0) ;
  typeinfo-hote  information de type (typeinfo, vtable, VTT) d'une classe d'OpenCPN autre que opencpn_plugin_* :
                 dynamic_cast vers une classe de l'hôte (ex. HostApi121, absente d'OpenCPN 5.12) ;
  hors-api       symbole demandé à l'hôte qui n'est pas déclaré par l'en-tête ocpn_plugin.h de l'API visée ;
  api-annoncee   <api-version> de metadata.xml différente de l'API réellement exigée : la plus haute, sur les
                 symboles demandés à l'hôte, des plus basses API (en-têtes api-NN voisins) qui les déclarent.
Usage : check_host_symbols.py <module> --api-dir <dossier api-NN> [--metadata metadata.xml]
                              [--expect catégorie …]   (essai de l'essai : réussit si exactement ces échecs)
"""
import argparse, glob, os, re, subprocess, sys

DEBUG_WX = {"wxTheAssertHandler", "wxOnAssert", "wxTrap", "wxTrapInAssert", "wxSetDefaultAssertHandler"}
TYPE_PREFIXES = ("typeinfo name for ", "typeinfo for ", "vtable for ", "VTT for ")
# classes dont l'information de type vient d'une bibliothèque, ou de l'hôte à bon droit (classe de base du plugin)
TYPE_OK = re.compile(r"^(wx|std::|__cxxabiv1::|__gnu_cxx::|opencpn_plugin\b|opencpn_plugin_\d+\b)")
GL = re.compile(r"^(gl|glX|glu|glew)[A-Z]")
CATEGORIES = ("wx-debug", "typeinfo-hote", "hors-api", "api-annoncee")


def run(cmd, data=None):
    try:
        r = subprocess.run(cmd, input=data, capture_output=True, text=True)
    except OSError as e:
        raise SystemExit("outil introuvable : %s (%s)" % (cmd[0], e))
    if r.returncode:
        raise SystemExit("%s a échoué : %s" % (" ".join(cmd), r.stderr.strip()))
    return r.stdout


def wx_symbols(path):
    """Symboles définis par les bibliothèques libwx_* que charge le module."""
    libs = re.findall(r"^\s*libwx_\S+ => (/\S+)", run(["ldd", path]), re.M)
    if not libs:
        raise SystemExit("wxWidgets non versionné, et aucune libwx_* trouvée par ldd : " + path)
    out = set()
    for lib in libs:
        for line in run(["readelf", "-W", "--dyn-syms", lib]).splitlines():
            f = line.split()
            if len(f) >= 8 and f[0].endswith(":") and f[6] != "UND":
                out.add(f[7].split("@")[0])
    return out


def undefined_elf(path):
    """[(nom décoré, lié à une bibliothèque)] ; symboles faibles écartés."""
    out = []
    wx_versioned = False
    for line in run(["readelf", "-W", "--dyn-syms", path]).splitlines():
        f = line.split()
        if len(f) < 8 or f[6] != "UND" or not f[0].endswith(":"):
            continue
        if f[4] == "WEAK":
            continue
        name = f[7]
        if "@" in name:
            out.append((name.split("@")[0], True))
            wx_versioned = wx_versioned or name.split("@")[-1].startswith("WX")
        else:
            out.append((name, bool(GL.match(name))))
    if not wx_versioned:
        wx = wx_symbols(path)
        out = [(n, lib or n in wx) for n, lib in out]
    return out


MACHO = re.compile(r"\(undefined\)\s+(weak\s+)?external\s+(\S+)(?:\s+\((?:from\s+(\S+)|(dynamically looked up))\))?")


def undefined_macho(path):
    """Union des architectures d'un binaire universel ; symboles faibles écartés."""
    out = set()
    for line in run(["nm", "-m", "-u", "-arch", "all", path]).splitlines():
        if "(undefined)" not in line:
            continue
        m = MACHO.search(line)
        if not m:
            raise SystemExit("ligne de nm -m non comprise : " + line.strip())
        if m.group(1):
            continue
        name = m.group(2)
        if name.startswith("_"):
            name = name[1:]  # préfixe « _ » de Mach-O
        out.add((name, m.group(3) not in (None, "executable")))  # « from executable » : l'hôte lui-même
    return sorted(out)


def demangle(names):
    if not names:
        return []
    res = run(["c++filt", "-n"], "\n".join(names) + "\n").splitlines()
    if len(res) != len(names):
        raise SystemExit("c++filt : réponse inattendue")
    return res


def qualified(dem):
    """Nom qualifié sans les paramètres : « A::f(int) const » -> « A::f »."""
    depth = 0
    for i, c in enumerate(dem):
        if c == "<":
            depth += 1
        elif c == ">":
            depth -= 1
        elif c == "(" and depth == 0 and i > 0:
            return dem[:i]
    return dem


def header_ids(path):
    text = open(path, encoding="utf-8", errors="replace").read()
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    ver = re.search(r"#define\s+API_VERSION_MAJOR\s+(\d+).*?#define\s+API_VERSION_MINOR\s+(\d+)", text, re.S)
    if not ver:
        raise SystemExit("API_VERSION_MAJOR / MINOR absents de " + path)
    return (int(ver.group(1)), int(ver.group(2))), set(re.findall(r"[A-Za-z_]\w*", text))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("module")
    ap.add_argument("--api-dir", required=True, help="dossier de l'API visée (ocpn_plugin.h), ex. opencpn-libs/api-21")
    ap.add_argument("--metadata", help="metadata.xml du paquet (contrôle de <api-version>)")
    ap.add_argument("--expect", action="append", default=[], choices=CATEGORIES)
    a = ap.parse_args()

    target_ver, target_ids = header_ids(os.path.join(a.api_dir, "ocpn_plugin.h"))
    headers = {}
    for h in glob.glob(os.path.join(os.path.dirname(os.path.abspath(a.api_dir)), "api-*", "ocpn_plugin.h")):
        v, ids = header_ids(h)
        headers[v] = ids
    headers[target_ver] = target_ids

    with open(a.module, "rb") as f:
        magic = f.read(4)
    if magic == b"\x7fELF":
        syms = undefined_elf(a.module)
    elif magic in (b"\xca\xfe\xba\xbe", b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe"):
        syms = undefined_macho(a.module)
    else:
        raise SystemExit("ni ELF ni Mach-O : " + a.module)
    if not syms:
        raise SystemExit("aucun symbole indéfini lu : lecture à revoir")
    dems = demangle([n for n, _ in syms])

    bad = {c: [] for c in CATEGORIES}
    host = 0
    required, required_by = (0, 0), ""
    for (name, from_lib), dem in zip(syms, dems):
        q = qualified(dem)
        if q.split("::")[-1] in DEBUG_WX:
            bad["wx-debug"].append(dem)
            continue
        if from_lib:
            continue
        host += 1
        cls = next((q[len(p):] for p in TYPE_PREFIXES if q.startswith(p)), None)
        if cls is not None:
            if not TYPE_OK.match(cls):
                bad["typeinfo-hote"].append(dem)
                continue
            q = cls
        toks = set(re.findall(r"[A-Za-z_]\w*", q)) - {"operator"}
        if not toks <= target_ids:
            bad["hors-api"].append(dem)
            continue
        lowest = min(v for v, ids in headers.items() if toks <= ids)
        if lowest > required:
            required, required_by = lowest, dem
    req = "%d.%d" % required
    print("symboles indéfinis : %d, dont %d demandés à l'hôte ; API visée %d.%d ; API exigée %s (%s)"
          % (len(syms), host, target_ver[0], target_ver[1], req, required_by))

    if a.metadata:
        m = re.search(r"<api-version>\s*([0-9.]+)\s*</api-version>", open(a.metadata, encoding="utf-8").read())
        declared = m.group(1) if m else "(absente)"
        print("metadata.xml : <api-version>%s</api-version>" % declared)
        if declared != req:
            bad["api-annoncee"].append("<api-version>%s</api-version> au lieu de %s" % (declared, req))

    labels = {"wx-debug": "wxWidgets en mode débogage (absent du wxWidgets d'OpenCPN pour macOS)",
              "typeinfo-hote": "information de type d'une classe d'OpenCPN (dynamic_cast vers une classe de l'hôte ?)",
              "hors-api": "symbole demandé à l'hôte hors de l'API %d.%d" % target_ver,
              "api-annoncee": "API annoncée différente de l'API exigée"}
    for c in CATEGORIES:
        for d in bad[c]:
            print("[%s] %s : %s" % (c, labels[c], d))
    found = {c for c in CATEGORIES if bad[c]}
    if a.expect:
        ok = found == set(a.expect)
        print("échecs attendus %s, trouvés %s : %s" % (sorted(a.expect), sorted(found), "conforme" if ok else "ÉCHEC"))
        return 0 if ok else 1
    print("symboles de l'hôte : %s" % ("conformes" if not found else "ÉCHEC"))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
