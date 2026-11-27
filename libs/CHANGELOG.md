# Journal des modifications / Changelog

## Non publié

### 2026-11-27 — T02 de HydroBridge : amorce du dépôt (`util`, `model`), futur `v0.1.0`

Applique l'architecture générale v0.8 (§ 8.1, D9, D10, D12, G1–G3) et le contrat C2 v0.4 (§ 2, § 6).

- **`bathycore::util`** (`bathycore_util`) : `OpenUtf8`, `Seek64`, `Tell64`, repris à l'identique de
  `HydroBridge_pi/src/io/FileOpen` (seul l'espace de noms change). Essais : chemin accentué `Données été` ;
  `--gros` : fichier de 4 Gio + 64 Mio, repères relus autour de 2 et de 4 Gio.
- **`bathycore::model`** (`bathycore_model`, dépend de `util`) : `Sounding`, `HbjHeader`, `HbjWriter`
  (création, entête vidé tout de suite, `append` par lots contrôlés avant écriture, `flush`, `close`),
  `HbjReader` (contrôles de signature, version G3, tailles ; lecture par indice et par lots ; `refresh()` pour un
  journal en cours d'écriture). Codage octet par octet en petit-boutien. `fix` absent : 255 dans `Sounding`
  (0 dans le fichier) ; entête de taille non multiple de 8 refusé.
- **`tools/hbj.py`** : implémentation Python indépendante, écrite d'après le contrat (`dump`, `compare`, `write`,
  `from-truth`). `tools/make_refdata.py` : fichiers de référence reproductibles (`--check`).
  `tools/cross_check.py` : lecture croisée C++ ↔ Python (essai `cross_python`).
- **Données de référence** (`tests/data/`, simulées) : vérité terrain HydroSim (300 lignes), `ref_36`, `ref_52`,
  cas limites (tronqué, 60 octets, masque partiel, 32 octets et version 2 refusés). Le C++ écrit **les mêmes
  octets** que `hbj.py` pour le même contenu.
- CMake (cibles et alias, essais seulement en projet principal, `BATHYCORE_REQUIRE_PYTHON`), `build.ps1`,
  CI sur 6 plateformes (Windows x86 VS 2022 avec la `msvcp140.dll` d'OpenCPN 5.14 à empreinte contrôlée,
  Debian 12 x86_64 / i686 / arm64 / armhf, macOS universel ; fichier > 4 Gio sur i686 et Windows x86).

Résultats locaux : Windows 32 bits (MSVC 19.51, `msvcp140.dll` d'OpenCPN) et Linux x86_64 (WSL, GCC 12.2,
Python 3.14) : 0 erreur, **0 avertissement**, essais `util`, `model`, `cross_python` et `--gros` réussis.

Questions ouvertes :
- (« OpenCPN/HydroBridge ») `fix` absent : la valeur 255 de `Sounding` est une convention de l'API ; le
  contrat pourrait la mentionner.
- (« OpenCPN/HydroBridge ») le contrat (§ 6.1) ne dit pas si un `.hbj` peut contenir des sondes en ordre de
  temps non croissant (la vérité terrain HydroSim mêle deux sondeurs : `t_us` non monotone) ; rien n'est
  contrôlé aujourd'hui.
