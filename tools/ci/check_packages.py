#!/usr/bin/env python3
# OpenBathy - contrôle des paquets de BathyView produits par la CI
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""Contrôle des paquets BathyView-*.tar.gz d'un dossier (sous-dossiers compris).

Pour chaque paquet : metadata.xml (cible, version, architecture) parmi les cibles attendues, nom du fichier conforme,
une seule bibliothèque, au bon endroit et du bon type de machine ; Linux et Flatpak : ni RPATH ni RUNPATH.
Pour l'ensemble : deux paquets n'ont ni le même nom ni la même cible ; toutes les cibles attendues sont là.
Usage : check_packages.py <dossier>                                      (tous les paquets de la CI)
        check_packages.py --only <cible> <version> <architecture> <paquet>    (un seul)
"""
import argparse, os, re, struct, sys, tarfile
import xml.etree.ElementTree as ET

# (cible, version, architecture) de metadata.xml : (fin du nom du fichier, machine de la bibliothèque)
EXPECTED = {
    ("debian-x86_64", "12", "x86_64"): ("debian-x86_64-12-x86_64", "x86_64"),
    ("debian-x86_64", "13", "x86_64"): ("debian-x86_64-13-x86_64", "x86_64"),
    ("debian-arm64", "12", "arm64"): ("debian-arm64-12-arm64", "aarch64"),
    ("debian-arm64", "13", "arm64"): ("debian-arm64-13-arm64", "aarch64"),
    ("debian-armhf", "12", "armhf"): ("debian-armhf-12-armhf", "arm"),
    ("debian-armhf", "13", "armhf"): ("debian-armhf-13-armhf", "arm"),
    ("ubuntu-x86_64", "24.04", "x86_64"): ("ubuntu-x86_64-24.04-x86_64", "x86_64"),
    ("ubuntu-arm64", "24.04", "arm64"): ("ubuntu-arm64-24.04-arm64", "aarch64"),
    ("ubuntu-x86_64", "26.04", "x86_64"): ("ubuntu-x86_64-26.04-x86_64", "x86_64"),
    ("ubuntu-arm64", "26.04", "arm64"): ("ubuntu-arm64-26.04-arm64", "aarch64"),
    ("flatpak-x86_64", "25.08", "x86_64"): ("flatpak-x86_64-25.08-x86_64", "x86_64"),
    ("flatpak-aarch64", "25.08", "aarch64"): ("flatpak-aarch64-25.08-aarch64", "aarch64"),
    ("darwin-wx32", "10", "arm64;x86_64"): ("darwin-wx32-10-universal", "macho"),
    # OpenCPN 5.14 pour Windows est en 32 bits, mais annonce x86_64 ; 5.15 et suivants : 64 bits, cible msvc-64
    ("msvc-wx32", "10", "x86_64"): ("msvc-wx32-10", "pe32"),
    ("msvc-64", "10", "x86_64"): ("msvc-64-10", "pe32+"),
}
PE_KINDS = {(0x14C, 0x10B): "pe32", (0x8664, 0x20B): "pe32+"}  # (machine, en-tête facultatif) : x86, x64
ELF_MACHINES = {62: "x86_64", 183: "aarch64", 40: "arm"}
DT_RPATH, DT_RUNPATH, PT_DYNAMIC = 15, 29, 2


def lib_path(target):
    if target.startswith("msvc"):
        return "plugins/BathyView_pi.dll"
    if target.startswith("darwin"):
        return "OpenCPN.app/Contents/PlugIns/libBathyView_pi.dylib"
    if target.startswith("flatpak"):
        return "lib/opencpn/libBathyView_pi.so"
    return "usr/lib/opencpn/libBathyView_pi.so"


def inspect(data):
    """(machine, RPATH ou RUNPATH présent) d'une bibliothèque."""
    if data[:4] == b"\x7fELF":
        if data[5] != 1:
            return "ELF gros-boutiste", False
        is64 = data[4] == 2
        machine = ELF_MACHINES.get(struct.unpack_from("<H", data, 18)[0], "ELF inconnu")
        phoff = struct.unpack_from("<Q" if is64 else "<I", data, 32 if is64 else 28)[0]
        phentsize, phnum = struct.unpack_from("<HH", data, 54 if is64 else 42)
        dynamic = False
        for i in range(phnum):
            p = phoff + i * phentsize
            if struct.unpack_from("<I", data, p)[0] != PT_DYNAMIC:
                continue
            dynamic = True
            off = struct.unpack_from("<Q" if is64 else "<I", data, p + (8 if is64 else 4))[0]
            size = struct.unpack_from("<Q" if is64 else "<I", data, p + (32 if is64 else 16))[0]
            step = 16 if is64 else 8
            for q in range(off, off + size, step):
                tag = struct.unpack_from("<q" if is64 else "<i", data, q)[0]
                if tag == 0:
                    break
                if tag in (DT_RPATH, DT_RUNPATH):
                    return machine, True
        return (machine if dynamic else machine + " sans section dynamique"), False
    if data[:4] == b"\xca\xfe\xba\xbe":
        return "macho", False
    if data[:2] == b"MZ":
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        kind = struct.unpack_from("<H", data, pe + 4)[0], struct.unpack_from("<H", data, pe + 24)[0]
        return PE_KINDS.get(kind, "PE inconnu (machine %#x, en-tête %#x)" % kind), False
    return "format inconnu", False


def check(path, errors):
    """Contrôle un paquet ; rend sa cible (ou None)."""
    name = os.path.basename(path)[:-len(".tar.gz")]

    def bad(msg):
        errors.append("%s : %s" % (name, msg))

    with tarfile.open(path, "r:gz") as tar:
        files = {m.name: m for m in tar.getmembers() if m.isfile()}
        if any(not f.startswith(name + "/") for f in files):
            bad("fichiers hors du dossier %s/" % name)
        if name + "/metadata.xml" not in files:
            bad("metadata.xml manquant")
            return None
        root = ET.fromstring(tar.extractfile(files[name + "/metadata.xml"]).read())
        text = lambda tag: (root.findtext(tag) or "").strip()
        key = (text("target"), text("target-version"), text("target-arch"))
        libs = [f for f in files if re.search(r"\.(so|dylib|dll)$", f)]
        machine, rpath = "?", False
        if key not in EXPECTED:
            bad("cible inattendue : %s / %s / %s" % key)
        else:
            suffix, want = EXPECTED[key]
            if name != "BathyView-%s_%s" % (text("version"), suffix):
                bad("nom non conforme à metadata.xml (version %s, attendu …_%s)" % (text("version"), suffix))
            if libs != ["%s/%s" % (name, lib_path(key[0]))]:
                bad("bibliothèque attendue %s, trouvé %s" % (lib_path(key[0]), libs))
            else:
                machine, rpath = inspect(tar.extractfile(files[libs[0]]).read())
                if machine != want:
                    bad("bibliothèque %s, attendu %s" % (machine, want))
                if rpath:
                    bad("RPATH ou RUNPATH dans la bibliothèque")
        print("%-52s %s / %s / %s, %s" % ((name,) + key + (machine,)))
        return key


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", nargs=3, metavar=("CIBLE", "VERSION", "ARCH"))
    ap.add_argument("chemin")
    a = ap.parse_args()
    if os.path.isfile(a.chemin):
        paths = [a.chemin]
    else:
        paths = sorted(os.path.join(d, f) for d, _, fs in os.walk(a.chemin) for f in fs
                       if f.startswith("BathyView-") and f.endswith(".tar.gz"))
    errors, names, keys = [], set(), set()
    for p in paths:
        base = os.path.basename(p)
        if base in names:
            errors.append("deux paquets du même nom : " + base)
        names.add(base)
        key = check(p, errors)
        if key and key in keys:
            errors.append("deux paquets pour la même cible : %s / %s / %s" % key)
        keys.add(key)
    wanted = {tuple(a.only)} if a.only else set(EXPECTED)
    for k in sorted(wanted - keys):
        errors.append("paquet manquant : %s / %s / %s" % k)
    if a.only and len(paths) != 1:
        errors.append("un seul paquet attendu, %d trouvé(s)" % len(paths))
    for e in errors:
        print("ERREUR " + e)
    print("%d paquet(s), %d erreur(s)" % (len(paths), len(errors)))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
