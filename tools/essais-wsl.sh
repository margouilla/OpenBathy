#!/bin/bash
# OpenBathy - compilation et essais locaux sous WSL (Debian 12 et Debian 13), comme la CI Linux
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Usage (depuis Windows, voir docs/essais-locaux.md) :
#   wsl -d Debian12 -- bash tools/essais-wsl.sh gcc
#   wsl -d Debian   -- bash tools/essais-wsl.sh clang san
# Arguments : <gcc|clang> [san] [-- options de ctest]
#   san : AddressSanitizer + UndefinedBehaviorSanitizer (OPENBATHY_SANITIZE), type RelWithDebInfo
# Dossier de compilation : ~/ob-<debian>-<compilateur>[-san] (système de fichiers Linux : bien plus rapide que /mnt/d) ;
# sources : le dépôt où se trouve ce script. Journal : <dossier>/build.log.
set -euo pipefail
cc=${1:-gcc}
san=0
shift || true
if [ "${1:-}" = san ]; then san=1; shift; fi
if [ "${1:-}" = -- ]; then shift; fi
src=$(cd "$(dirname "$0")/.." && pwd)
deb=$(cut -d. -f1 /etc/debian_version)
case $cc in
  gcc) export CC=gcc CXX=g++ ;;
  clang) export CC=clang CXX=clang++ ;;
  *) echo "compilateur inconnu : $cc (gcc ou clang)"; exit 2 ;;
esac
dir=~/ob-deb$deb-$cc
opts=(-DOPENBATHY_HYDROBRIDGE=ON -DOPENBATHY_BATHYVIEW=ON -DPD_WITH_GDAL=OFF)
if [ $san = 1 ]; then
  dir=$dir-san
  opts+=(-DCMAKE_BUILD_TYPE=RelWithDebInfo -DOPENBATHY_SANITIZE=ON)
  # fuites comprises ; une erreur arrête l'essai ; piles lisibles ; code tiers : tools/sanitize/ubsan.supp
  export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1}
  export UBSAN_OPTIONS=${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1:suppressions=$src/tools/sanitize/ubsan.supp}
else
  opts+=(-DCMAKE_BUILD_TYPE=Release)
fi
echo "Debian $(cat /etc/debian_version), $($CXX --version | head -1), dossier $dir"
cmake -S "$src" -B "$dir" "${opts[@]}" > "$dir.cfg.log" 2>&1 || { tail -30 "$dir.cfg.log"; exit 1; }
cmake --build "$dir" -j"$(nproc)" > "$dir/build.log" 2>&1 || { grep -E "error|Error" "$dir/build.log" | head -30; exit 1; }
# même règle que la CI (tools/ci/build-linux.sh) : 0 avertissement hors /_deps/ (API d'OpenCPN téléchargée)
if grep -E "warning:" "$dir/build.log" | grep -vE "/_deps/"; then
  echo "avertissements de compilation"; exit 1
fi
echo "compilation : 0 avertissement"
cd "$dir" && ctest --output-on-failure "$@"
