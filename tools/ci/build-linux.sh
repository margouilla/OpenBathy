#!/bin/bash
# OpenBathy - compilation et essais Linux dans un conteneur Debian ou Ubuntu (GitHub Actions)
# Usage : tools/ci/build-linux.sh <hydrobridge 0/1> <bathyview 0/1> <essais 1/light> <gros 0/1> \
#                                 [cible tversion tarch pré-version]   (paquets)
#   essais light : essais allégés (émulation qemu, armhf)
#   gros = 1     : essais « fichier > 4 Gio » en plus (plateformes 32 bits)
set -euo pipefail
hb=$1 bv=$2 tests=$3 gros=$4 target=${5:-} tversion=${6:-} tarch=${7:-} pre=${8:-}
export DEBIAN_FRONTEND=noninteractive
pkgs="build-essential cmake ca-certificates python3"
if [ "$bv" = 1 ]; then pkgs="$pkgs git pkg-config libwxgtk3.2-dev libgl-dev"; fi
apt-get update -q
# shellcheck disable=SC2086
apt-get install -y -q --no-install-recommends $pkgs
uname -m
opts=(-DCMAKE_BUILD_TYPE=Release -DOPENBATHY_REQUIRE_PYTHON=ON
      -DOPENBATHY_HYDROBRIDGE="$( [ "$hb" = 1 ] && echo ON || echo OFF )"
      -DOPENBATHY_BATHYVIEW="$( [ "$bv" = 1 ] && echo ON || echo OFF )")
if [ "$bv" = 1 ]; then
  opts+=(-DPD_WITH_GDAL=OFF -DPD_TARGET="$target" -DPD_TARGET_VERSION="$tversion" -DPD_TARGET_ARCH="$tarch"
         -DPD_PRE="$pre")
fi
if [ "$hb" = 1 ]; then opts+=(-DHB_PRE="$pre"); fi
cmake -S . -B build-ci "${opts[@]}"
cmake --build build-ci -j"$(nproc)" 2>&1 | tee build-ci.log
# 0 avertissement dans notre code (architecture § 4), BathyView compris ; le code tiers (deps/) est compilé
# sans avertissements ; /_deps/ : API d'OpenCPN téléchargée (opencpn-libs), pas notre code
if grep -E "warning:" build-ci.log | grep -vE "/_deps/"; then
  echo "avertissements de compilation"; exit 1
fi
if [ "$tests" = light ]; then
  (cd build-ci && PD_TEST_LIGHT=1 HB_TEST_LIGHT=1 ctest --output-on-failure)
else
  (cd build-ci && ctest --output-on-failure)
fi
if [ "$gros" = 1 ]; then
  ./build-ci/bin/test_util --gros --dir build-ci/tmp_gros
fi
if [ "$bv" = 1 ]; then
  cmake --build build-ci --target pd-package
  ls -l dist
fi
if [ "$hb" = 1 ]; then
  # dépôt monté dans le conteneur, d'un autre propriétaire : sans cela, git refuse de donner le commit de SOURCE.txt
  if command -v git > /dev/null; then git config --global --add safe.directory "$PWD"; fi
  cmake --build build-ci --target hb-package
  tar xzOf dist/HydroBridge-*.tar.gz --wildcards '*/SOURCE.txt' | grep -E 'commit [0-9a-f]{40}'
fi
