#!/bin/bash
# OpenBathy - outil `mcap` (github.com/foxglove/mcap, licence MIT) pour l'essai hydrobridge_raw (mcap doctor, info)
# Usage : tools/ci/get-mcap.sh <linux-amd64|linux-arm64|macos-arm64|windows-amd64.exe> <dossier>
# Version figée, empreintes SHA-256 contrôlées (celles publiées avec la version) ; affiche le chemin de l'outil.
# L'outil sert seulement aux essais de la CI : il n'est ni copié dans le dépôt ni livré.
set -euo pipefail
version=0.4.0
plat=$1 dir=$2
case "$plat" in
  linux-amd64)       sum=3ace13bc8f0273c69742f25695f7f2df84aed57ddd7c36d5f9a59561dc719fb1 ;;
  linux-arm64)       sum=94fd84e40ed1593205caf9b9ccee863181256a2fe1ad051ee55d31b4d1b4aca7 ;;
  macos-arm64)       sum=faeba0492d3d038de8d5db6360a548ffa38952acfaf5505911e43e7dc9ccabe2 ;;
  windows-amd64.exe) sum=f4f983755fdbc08d7eddc2493ed2b29dc68abd6b411bf3bab6c89d3804d946de ;;
  *) echo "plateforme inconnue : $plat" >&2; exit 2 ;;
esac
mkdir -p "$dir"
out="$dir/mcap-$plat"
curl -fsSL -o "$out" "https://github.com/foxglove/mcap/releases/download/releases%2Fmcap-cli%2Fv$version/mcap-$plat"
# empreinte lue sur l'entrée standard : sous Windows, sha256sum préfixe « \ » quand le chemin contient « \ »
if command -v sha256sum > /dev/null; then got=$(sha256sum < "$out" | cut -d' ' -f1); else got=$(shasum -a 256 < "$out" | cut -d' ' -f1); fi
if [ "$got" != "$sum" ]; then
  echo "empreinte fausse pour mcap-$plat : $got (attendu $sum)" >&2
  exit 1
fi
chmod +x "$out"
echo "$out"
