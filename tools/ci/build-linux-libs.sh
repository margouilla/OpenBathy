#!/bin/bash
# bathycore - compilation et essais Linux dans un conteneur Debian (GitHub Actions)
# Usage : tools/ci/build-linux.sh [gros 0/1]
#   gros = 1 : essai « fichier > 4 Gio » de util en plus (plateformes 32 bits)
set -euo pipefail
gros=${1:-0}
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
apt-get install -y -q --no-install-recommends build-essential cmake ca-certificates python3
uname -m
cmake -S . -B build-ci -DCMAKE_BUILD_TYPE=Release -DBATHYCORE_REQUIRE_PYTHON=ON
cmake --build build-ci -j"$(nproc)" 2>&1 | tee build-ci.log
if grep -qiE "warning:" build-ci.log; then echo "avertissements de compilation"; exit 1; fi
(cd build-ci && ctest --output-on-failure)
if [ "$gros" = 1 ]; then
  ./build-ci/test_util --gros --dir build-ci/tmp_gros
fi
