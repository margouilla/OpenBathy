#!/bin/bash
# OpenBathy - BathyView pour l'OpenCPN Flatpak de Flathub : compilation, essais, paquet (GitHub Actions)
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
#
# D'après le travail de serjkrog (sea4friends) pour PersonalDepth_pi :
# https://github.com/sea4friends/PersonalDepth_pi, branche ci-ubuntu-flatpak (GPL v2+).
#
# Usage : tools/ci/build-flatpak.sh <version d'exécution> [pré-version]   (ex. 25.08 dev.210)
# Compilation dans le bac à sable de l'application installée (flatpak run --devel) : wxWidgets d'OpenCPN (/app),
# compilateur du SDK de sa version d'exécution. Si Flathub change de version d'exécution, le script s'arrête : le
# paquet ne change pas de cible sans qu'on le décide. Architecture : celle de la machine (x86_64 ou aarch64).
# OpenCPN déjà installé pour tout le système (--system, essais locaux) : utilisé tel quel, rien n'est installé ; sinon
# (CI) : installation pour l'utilisateur (--user).
# OB_OUT : dossier de build-flatpak/, build-flatpak.log et dist/ (par défaut : le dépôt). En local, le mettre dans le
# système de fichiers Linux (tools/essais-wsl.sh flatpak).
set -euo pipefail
runtime=${1:?"usage : build-flatpak.sh <version d'exécution> [pré-version]"}
pre=${2:-}
app=org.opencpn.OpenCPN
cd "$(dirname "$0")/../.."
out=${OB_OUT:-$PWD}

if [ ! -e /.flatpak-info ]; then  # hors du bac à sable : préparation
  if ! command -v flatpak > /dev/null; then
    sudo apt-get update -q
    sudo apt-get install -y -q flatpak
  fi
  scope=--user
  if flatpak info --system "$app" > /dev/null 2>&1; then
    scope=--system
  else
    flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
    flatpak install --user -y --noninteractive flathub "$app"
  fi
  sdk=$(flatpak info $scope --show-sdk "$app")  # org.freedesktop.Sdk/<architecture>/<version>
  if [ "${sdk##*/}" != "$runtime" ]; then
    echo "OpenCPN de Flathub : version d'exécution ${sdk##*/}, et non $runtime." >&2
    echo "Vérifier la compilation, puis changer « runtime » (tâche flatpak de build.yml) et tools/ci/check_packages.py." >&2
    exit 1
  fi
  if [ $scope = --user ]; then
    flatpak install --user -y --noninteractive flathub "$sdk"
  elif ! flatpak info --system "$sdk" > /dev/null 2>&1; then
    echo "SDK absent. L'installer (root) : flatpak install --system flathub $sdk" >&2
    exit 1
  fi
  flatpak info $scope "$app"
  mkdir -p "$out"
  # réseau : CMake télécharge opencpn-libs
  exec flatpak run $scope --devel --share=network --filesystem="$PWD" --filesystem="$out" --env=OB_OUT="$out" \
    --command=bash "$app" "$PWD/tools/ci/build-flatpak.sh" "$runtime" "$pre"
fi

arch=$(uname -m)
echo "wxWidgets $(/app/bin/wx-config --version), $(g++ --version | head -1), flatpak $arch $runtime"
# sans CMAKE_SKIP_RPATH, la bibliothèque du paquet garderait un RPATH /app/lib
cmake -S . -B "$out/build-flatpak" -DCMAKE_BUILD_TYPE=Release -DOPENBATHY_REQUIRE_PYTHON=ON \
  -DOPENBATHY_HYDROBRIDGE=OFF -DOPENBATHY_BATHYVIEW=ON -DPD_WITH_GDAL=OFF \
  -DPD_TARGET="flatpak-$arch" -DPD_TARGET_VERSION="$runtime" -DPD_TARGET_ARCH="$arch" -DPD_PRE="$pre" -DPD_DIST_DIR="$out/dist" \
  -DwxWidgets_CONFIG_EXECUTABLE=/app/bin/wx-config -DCMAKE_SKIP_RPATH=ON
cmake --build "$out/build-flatpak" -j"$(nproc)" 2>&1 | tee "$out/build-flatpak.log"
# même règle que build-linux.sh : 0 avertissement hors /_deps/ (API d'OpenCPN téléchargée)
if grep -E "warning:" "$out/build-flatpak.log" | grep -vE "/_deps/"; then
  echo "avertissements de compilation"; exit 1
fi
(cd "$out/build-flatpak" && ctest --output-on-failure)
cmake --build "$out/build-flatpak" --target pd-package
# paquet qui vient d'être fait : cible, contenu, architecture, ni RPATH ni RUNPATH
tgz=$(ls -t "$out"/dist/BathyView-*_flatpak-"$arch-$runtime-$arch".tar.gz | head -1)
python3 -I -B tools/ci/check_packages.py --only "flatpak-$arch" "$runtime" "$arch" "$tgz"
