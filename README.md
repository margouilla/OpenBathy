# OpenBathy

## Français

Chaîne libre de bathymétrie pour instruments non professionnels (plaisance, pêche, recherche à faible coût),
de l'instrument jusqu'à la carte dans [OpenCPN](https://opencpn.org).

| Produit | Dossier | Rôle | État |
|---|---|---|---|
| HydroBridge | [`apps/hydrobridge/`](apps/hydrobridge/) | application autonome (PC ou Raspberry Pi, 64 bits) : acquisition, traitement en direct et en post-traitement | en cours d'essai, pas encore de version publique |
| BathyView *(nom provisoire)* | [`plugins/bathyview/`](plugins/bathyview/) | plugin OpenCPN : base bathymétrique (imports, grilles, fusion des sources) et affichage | en cours, à partir de PersonalDepth |
| bibliothèques | [`libs/`](libs/) | code commun C++17 sans wxWidgets | en cours |

BathyView est en cours d'essai par quelques testeurs ; il n'y a pas encore de version publique
([mode d'emploi](plugins/bathyview/docs/guide-utilisateur.md)).
Architecture et organisation : [`docs/architecture.md`](docs/architecture.md) (en français).

## English

A free bathymetry toolchain for non-professional instruments (leisure boating, fishing, low-cost research), from
the instrument to the chart in [OpenCPN](https://opencpn.org): **HydroBridge** (standalone acquisition and
processing application, 64-bit), **BathyView** (provisional name; the OpenCPN plugin that builds the bathymetric
database and displays it) and shared C++17 libraries. Early development: BathyView is being tried by a few
testers; there is no public release yet ([user guide](plugins/bathyview/docs/user-guide.md)). Design documents are in French
([`docs/`](docs/)).

## Compilation / Build

- Windows : `powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview` (32 bits, comme OpenCPN 5.14 ;
  `-Arch x64` pour OpenCPN 5.15 et suivants) ou
  `-Cible hydrobridge` (64 bits)
- Linux / macOS : `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release ; cmake --build build ; ctest --test-dir build`

## Licence / License

GPL v2 ou ultérieure / GPL v2 or later — [`LICENSE`](LICENSE). Code tiers / third-party code: [`deps/`](deps/README.md).

© 2026 Marcaurelio Franzetti (margouilla)
