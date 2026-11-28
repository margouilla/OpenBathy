# HydroBridge_pi

*Nom provisoire / provisional name.*

## Français

Plugin [OpenCPN](https://opencpn.org) d'**acquisition** des instruments du bord (GNSS, compas, centrale
d'attitude, sondeur, sonar…) et de **traitement en direct**, avec service autonome et panneau échogramme.
Module de la chaîne libre de bathymétrie : acquisition → traitement → base → affichage
(avec [PersonalDepth_pi](https://github.com/margouilla/PersonalDepth_pi)).

**État : conception.** Aucun code métier ni plugin pour l'instant ; le dépôt contient la couche fichier du
brut d'acquisition (MCAP, chemins UTF-8, fichiers > 4 Go) et ses essais.

- Documents de conception : [`docs/`](docs/LISEZMOI.md)
- Compilation sous Windows (Visual Studio 2026, 32 bits comme OpenCPN) :
  `powershell -ExecutionPolicy Bypass -File build.ps1`
- Linux / macOS : `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release ; cmake --build build ; ctest --test-dir build`

## English

[OpenCPN](https://opencpn.org) plugin for **acquiring** onboard instruments (GNSS, compass, attitude
sensor, echosounder, sonar…) and **processing them live**, with a standalone service and an echogram panel.
Part of a free bathymetry toolchain: acquisition → processing → database → display
(together with [PersonalDepth_pi](https://github.com/margouilla/PersonalDepth_pi)).

**Status: design stage.** No plugin or processing code yet; the repository holds the raw-data file layer
(MCAP, UTF-8 paths, files > 4 GB) and its tests.

- Design documents (in French): [`docs/`](docs/LISEZMOI.md)
- Windows build (Visual Studio 2026, 32-bit like OpenCPN):
  `powershell -ExecutionPolicy Bypass -File build.ps1`
- Linux / macOS: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release ; cmake --build build ; ctest --test-dir build`

## Licence / License

GPL v2 ou ultérieure / GPL v2 or later — voir / see [`LICENSE`](LICENSE).
Dépendances / dependencies: [`deps/THIRD_PARTY.md`](deps/THIRD_PARTY.md).

© 2026 Marcaurelio Franzetti (margouilla)
