# bathycore

## Français

Code **partagé** de la chaîne libre de bathymétrie pour [OpenCPN](https://opencpn.org) :
acquisition (HydroBridge_pi, en développement) → traitement → base → affichage
([PersonalDepth_pi](https://github.com/margouilla/PersonalDepth_pi)). C++17, sans wxWidgets, bibliothèques
statiques testées seules sur Windows 32 bits, Linux (x86_64, i686, arm64, armhf) et macOS.

| Partie | Contenu | État | Propriétaire |
|---|---|---|---|
| `bathycore::util` | ouverture de fichiers : chemins UTF-8 sous Windows, positions 64 bits | v0.1.0 | Général |
| `bathycore::model` | sonde ; journal de session `.hbj` (contrat C2) | v0.1.0 | HydroBridge |
| `c3`, `vref`, `tide`, `geo` | base `.pdb` / `.pdi`, références verticales, marée, projections | à venir | PersonalDepth |
| `sonar` | journaux d'écran, mosaïque latérale | à venir | HydroBridge |

Utilisation depuis un module : sous-module git épinglé sur une étiquette, puis
```cmake
add_subdirectory(extern/bathycore)
target_link_libraries(mon_plugin PRIVATE bathycore::model)
```
`tools/hbj.py` (Python ≥ 3.10, bibliothèque standard) lit, écrit et vide les `.hbj` en CSV.

## English

**Shared code** of the free bathymetry toolchain for [OpenCPN](https://opencpn.org): acquisition
(HydroBridge_pi) → processing → database → display (PersonalDepth_pi). C++17, no wxWidgets, static libraries
tested on their own on 32-bit Windows, Linux (x86_64, i686, arm64, armhf) and macOS.

- `bathycore::util`: file opening (UTF-8 paths on Windows, 64-bit offsets).
- `bathycore::model`: soundings and the `.hbj` session log (contract C2).
- More parts (database, vertical references, tide, projections, sonar logs) will follow.

Use from a module: git submodule pinned on a tag, then `add_subdirectory(extern/bathycore)` and link
`bathycore::model`. `tools/hbj.py` (Python ≥ 3.10, standard library) reads, writes and dumps `.hbj` files.
Design documents are in French ([`docs/`](docs/LISEZMOI.md)).

## Compilation / Build

- Windows (Visual Studio 2026, 32 bits comme OpenCPN) : `powershell -ExecutionPolicy Bypass -File build.ps1`
- Linux / macOS : `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release ; cmake --build build ; ctest --test-dir build`

## Licence / License

GPL v2 ou ultérieure / GPL v2 or later — voir / see [`LICENSE`](LICENSE).
Données de test simulées (HydroSim) / simulated test data only.

© 2026 Marcaurelio Franzetti (margouilla)
