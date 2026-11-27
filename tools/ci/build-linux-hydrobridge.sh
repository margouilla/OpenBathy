#!/bin/bash
# HydroBridge_pi - compilation et essais Linux dans un conteneur Debian (GitHub Actions)
# Usage : tools/ci/build-linux.sh [essais 0/1/light]
#   light : essais allégés (émulation qemu, ex. armhf)
set -euo pipefail
tests=${1:-1}
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
apt-get install -y -q --no-install-recommends build-essential cmake ca-certificates
cmake -S . -B build-ci -DCMAKE_BUILD_TYPE=Release
cmake --build build-ci -j"$(nproc)"
if [ "$tests" = 1 ]; then
  (cd build-ci && ctest --output-on-failure)
elif [ "$tests" = light ]; then
  (cd build-ci && HB_TEST_LIGHT=1 ctest --output-on-failure)
fi
