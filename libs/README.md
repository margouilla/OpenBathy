# libs — bibliothèques communes d'OpenBathy

Code commun à HydroBridge et BathyView : C++17, **sans wxWidgets**, bibliothèques statiques aux symboles cachés,
essayées seules (`tests/libs/`) sur toutes les plateformes de la CI. Repris de `bathycore` (historique conservé ;
étiquettes `bathycore/v0.1.0`, `bathycore/v0.1.1`).

| Cible | Dossier | Contenu |
|---|---|---|
| `bathycore::util` | `util/` | ouverture de fichiers (chemins UTF-8, positions 64 bits), nombres indépendants de la locale, JSON, SHA-256, zlib, archives zip / 7z (miniz et SDK LZMA de `deps/`), traduction des messages |
| `bathycore::model` | `model/` | sonde ; journal de session `.hbj` (contrat C2) |

À venir (architecture § 4) : `c3`, `vref`, `tide`, `geo`, `sonar`, `process`.

Outils (`tools/`, Python ≥ 3.10, bibliothèque standard) : `hbj.py` (lit, écrit, vide les `.hbj`),
`make_refdata.py` et `make_archives.py` (données d'essai simulées), `cross_check.py` (lecture croisée C++ ↔
Python), `check_deps.py` (empreintes de `deps/`), `check_exports.py` (aucun symbole exporté).

Documents : [`../docs/libs/`](../docs/libs/LISEZMOI.md) ; journal : [`CHANGELOG.md`](CHANGELOG.md).
