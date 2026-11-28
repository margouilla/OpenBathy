# HydroBridge

*Nom provisoire / provisional name.*

## Français

**Application autonome** (service + page web locale + ligne de commande ; PC ou Raspberry Pi, 64 bits)
d'**acquisition** des instruments du bord (GNSS, compas, centrale d'attitude, sondeur, sonar…) et de
**traitement** en direct et en post-traitement. Elle envoie ses sondes à BathyView (plugin OpenCPN) par le
réseau local et la navigation à OpenCPN (UDP). Voir [`../../docs/architecture.md`](../../docs/architecture.md).

**État : conception.** Le dossier contient la couche fichier du brut d'acquisition (MCAP, chemins UTF-8,
fichiers > 4 Go) et ses essais (`tests/hydrobridge/`). Repris de `HydroBridge_pi` (historique conservé).

- Documents de conception : [`../../docs/hydrobridge/`](../../docs/hydrobridge/LISEZMOI.md)
- Compilation : `build.ps1 -Cible hydrobridge` à la racine (Windows x64), ou CMake à la racine (Linux, macOS)

## English

**Standalone application** (service + local web page + command line; PC or Raspberry Pi, 64-bit) that
**acquires** onboard instruments and **processes** them live and afterwards; it sends soundings to BathyView
over the local network. **Status: design stage** — the folder holds the raw-data file layer (MCAP) and its tests.
Design documents are in French.

## Licence / License

GPL v2 ou ultérieure / GPL v2 or later — [`../../LICENSE`](../../LICENSE) ; code tiers / third-party code:
[`../../deps/`](../../deps/README.md).

© 2026 Marcaurelio Franzetti (margouilla)
