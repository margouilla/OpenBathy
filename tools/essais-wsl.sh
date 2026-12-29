#!/bin/bash
# OpenBathy - compilation et essais locaux sous WSL (Debian 12 et 13, Ubuntu 26.04, Flatpak), comme la CI Linux
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Usage (depuis Windows, voir docs/essais-locaux.md) :
#   wsl -d Debian12 -- bash tools/essais-wsl.sh gcc
#   wsl -d Debian   -- bash tools/essais-wsl.sh clang san
#   wsl -d Ubuntu2604 -- bash tools/essais-wsl.sh gcc
#   wsl -d Debian   -- bash tools/essais-wsl.sh flatpak
# Arguments : <gcc|clang> [san] [-- options de ctest], ou : flatpak [version d'exécution]
#   san : AddressSanitizer + UndefinedBehaviorSanitizer (OPENBATHY_SANITIZE), type RelWithDebInfo
#   flatpak : BathyView dans le bac à sable de l'OpenCPN de Flathub (tools/ci/build-flatpak.sh), dossier ~/ob-flatpak
# Dossier de compilation : ~/ob-<système>-<compilateur>[-san], <système> : deb12, deb13, ubuntu26.04 (système de fichiers
# Linux : bien plus rapide que /mnt/d) ; sources : le dépôt où se trouve ce script. Journal : <dossier>/build.log.
# Sans san et sans option de ctest : paquet de BathyView dans <dossier>/dist (jamais dans dist/ du dépôt), contrôlé.
set -euo pipefail
cc=${1:-gcc}
san=0
shift || true
if [ "${1:-}" = san ]; then san=1; shift; fi
if [ "${1:-}" = -- ]; then shift; fi
src=$(cd "$(dirname "$0")/.." && pwd)
if [ "$cc" = flatpak ]; then
  OB_OUT=~/ob-flatpak exec bash "$src/tools/ci/build-flatpak.sh" "${1:-25.08}" local
fi
# /etc/debian_version ne convient pas à Ubuntu (« forky/sid ») ; debNN : noms des dossiers déjà en place
. /etc/os-release
case $ID in
  debian) sys=deb${VERSION_ID%%.*} ;;
  *) sys=$ID$VERSION_ID ;;
esac
case $cc in
  gcc) export CC=gcc CXX=g++ ;;
  clang) export CC=clang CXX=clang++ ;;
  *) echo "compilateur inconnu : $cc (gcc ou clang)"; exit 2 ;;
esac
dir=~/ob-$sys-$cc
opts=(-DOPENBATHY_HYDROBRIDGE=ON -DOPENBATHY_BATHYVIEW=ON -DPD_WITH_GDAL=OFF -DPD_PRE=local -DPD_DIST_DIR="$dir/dist")
if [ $san = 1 ]; then
  dir=$dir-san
  opts+=(-DPD_DIST_DIR="$dir/dist" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOPENBATHY_SANITIZE=ON)
  # fuites comprises ; une erreur arrête l'essai ; piles lisibles ; code tiers : tools/sanitize/ubsan.supp
  export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1}
  export UBSAN_OPTIONS=${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1:suppressions=$src/tools/sanitize/ubsan.supp}
else
  opts+=(-DCMAKE_BUILD_TYPE=Release)
fi
echo "$PRETTY_NAME, $($CXX --version | head -1), dossier $dir"
cmake -S "$src" -B "$dir" "${opts[@]}" > "$dir.cfg.log" 2>&1 || { tail -30 "$dir.cfg.log"; exit 1; }
cmake --build "$dir" -j"$(nproc)" > "$dir/build.log" 2>&1 || { grep -E "error|Error" "$dir/build.log" | head -30; exit 1; }
# même règle que la CI (tools/ci/build-linux.sh) : 0 avertissement hors /_deps/ (API d'OpenCPN téléchargée)
if grep -E "warning:" "$dir/build.log" | grep -vE "/_deps/"; then
  echo "avertissements de compilation"; exit 1
fi
echo "compilation : 0 avertissement"
(cd "$dir" && ctest --output-on-failure "$@")
if [ $san = 0 ] && [ $# = 0 ]; then
  cmake --build "$dir" --target pd-package > "$dir/package.log" 2>&1 || { tail -20 "$dir/package.log"; exit 1; }
  val() { sed -n "s/^$1:[A-Z]*=//p" "$dir/CMakeCache.txt"; }
  t=$(val PD_TARGET) v=$(val PD_TARGET_VERSION) a=$(val PD_TARGET_ARCH)
  python3 -I -B "$src/tools/ci/check_packages.py" --only "$t" "$v" "$a" "$dir/dist/"BathyView-*"_$t-$v-$a.tar.gz"
fi
