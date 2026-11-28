# HydroBridge_pi — consignes pour Claude Code

Plugin OpenCPN (nom provisoire) d'**acquisition** des instruments du bord (GNSS, compas, centrale d'attitude,
sondeur, sonar…) et de **traitement en direct**, avec service autonome et panneau échogramme. Module de la
chaîne libre de bathymétrie « OpenCPN » (acquisition → traitement → base → affichage). Licence GPL v2+,
auteur Marcaurelio Franzetti (margouilla). Rien n'est publié sur GitHub sans accord explicite.

## Lire d'abord

1. `docs/OpenCPN-architecture-generale.md` — architecture commune à tous les modules (contrats C1, C2, C3,
   niveaux L0–L4, conventions, code partagé `bathycore`, journal des décisions D1…). **Document de référence.**
2. `docs/HydroBridge_pi-conception-v0.3.md` — conception du module, étapes V0–V3.
3. `docs/HydroBridge_pi-modele-donnees-contrat-v0.4.md` — contrat C2 (sondes, messages `HYDROBRIDGE_*_V1`,
   journal `.hbj`), dont HydroBridge est propriétaire.
4. `docs/HydroBridge_pi-fichiers-acquisition-traitement-v0.2.md` — brut C1 (MCAP), base de temps, projet de
   traitement.
5. La tâche en cours : `docs/taches/Tnn-*.md`.

Si la tâche contredit un de ces documents, s'arrêter et le signaler.

## Ce que tu ne décides pas seul

- **Contrats, conventions communes, découpage en plugins, code partagé** : ne pas les modifier. Si la tâche
  semble l'exiger, s'arrêter, décrire le besoin et proposer un texte à porter dans la discussion
  « OpenCPN/Général » (claude.ai, Projet « OPENcpn »).
- **Choix de conception du module** (nouveau format, nouvelle dépendance, changement d'étape) : proposer, ne pas
  appliquer ; la décision se prend dans la discussion « OpenCPN/HydroBridge ».
- **Dépendances** : seulement libres et compatibles GPL v2+, en-têtes / sources figés dans `deps/` avec leur
  licence et leur version ; aucune autre sans accord.
- **Git** : ne pas committer ni pousser sans qu'on te le demande ; ne jamais réécrire l'historique ; ne jamais
  créer de dépôt GitHub. Messages de commit en français.
- Ne jamais supprimer ni déplacer un fichier hors du dépôt sans accord.

## Conventions (architecture § 7)

- C++17, cœur **sans wxWidgets** (bibliothèques testées seules) ; le plugin n'est qu'une enveloppe.
- Unités SI dans le cœur ; temps en µs UTC dans les échanges (C2, C3), ns dans le brut MCAP ; lat / lon en
  degrés WGS84 ; repère navire : PR, x avant, y tribord, z bas ; profondeur positive vers le bas, toujours avec
  sa référence (`zref` / `datum`).
- Données simulées (HydroSim) marquées **simulées** jusqu'au bout.
- Commentaires et textes de l'interface en **français** ; identifiants en anglais. Interface traduite par
  table (comme `Lang.cpp` / `LangTable.inc` de PersonalDepth) quand le plugin aura une interface.
- Documentation GitHub bilingue FR / EN (README, CONTRIBUTING) ; documents de conception en français.
- En-tête de chaque fichier source :
  ```
  // HydroBridge_pi - acquisition et traitement des instruments pour OpenCPN
  // Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
  // (texte GPL v2 « or (at your option) any later version », comme PersonalDepth)
  // SPDX-License-Identifier: GPL-2.0-or-later
  ```
- Commandes données à l'utilisateur en **syntaxe PowerShell**.

## Règles MCAP (en vigueur, architecture § 3 et D5 / D9)

1. `MCAP_PUBLIC` défini **vide** (option de compilation `MCAP_PUBLIC=`) : aucun symbole exporté.
2. Fichiers ouverts par **notre propre couche** (`IWritable` / `IReadable` : `HbFileWriter`, `HbFileReader`),
   jamais par `FileWriter`, `FileReader`, `McapWriter::open(nom)` ou `McapReader::open(nom)` : chemins UTF-8
   sous Windows (`_wfopen`), positions 64 bits (`_fseeki64`, `fseeko`).
3. MCAP C++ **2.2.0** figé dans `deps/mcap-cpp-2.2.0/`, `MCAP_COMPRESSION_NO_LZ4`, `MCAP_COMPRESSION_NO_ZSTD`,
   compression des options à `None`, bloc fermé et vidé chaque seconde, messages par `log_time` croissant.
   Avertissements MSVC C4244 internes à la bibliothèque : acceptés.
Référence : `essais/mcap/` (essai réussi le 2026-11-27) et `docs/HydroBridge_pi-essai-mcap.md`.

## Compilation (Windows, comme OpenCPN)

- OpenCPN 5.14 est en **32 bits** : `C:\Program Files (x86)\OpenCPN`. Visual Studio Community 2026 :
  `C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1`
  (`-Arch x86 -HostArch amd64`), générateur `"Visual Studio 18 2026" -A Win32`.
- MSVC : `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` **obligatoire** (OpenCPN 5.14 livre une `msvcp140.dll` de 2017 :
  sans la macro, un `std::mutex` plante au premier verrouillage), `/utf-8 /W3`, `NOMINMAX`, `_USE_MATH_DEFINES`,
  `_CRT_SECURE_NO_WARNINGS`. Unix : `_FILE_OFFSET_BITS=64`.
- Essais lancés avec la `msvcp140.dll` d'OpenCPN copiée à côté de l'exécutable.
- Modèle à suivre : `D:\Bathymetry\Projets\OpenCPN_PersonnalDepth\PersonalDepth_pi` (`build.ps1`,
  `CMakeLists.txt`, `.github/workflows/build.yml`, `tools/ci/build-linux.sh`, `tests/test_core.cpp`).
- CI GitHub : Windows x86 (MSVC), Debian x86_64, arm64, armhf (qemu, essais allégés), macOS universel.

## Projets liés (lecture seule depuis ce dépôt)

| Projet | Emplacement | Pour |
|---|---|---|
| PersonalDepth_pi | `D:\Bathymetry\Projets\OpenCPN_PersonnalDepth\PersonalDepth_pi` | modèle de dépôt ; code sonar (`src/core/Tracks`, `SideScan`) à reprendre en V2 via `bathycore/sonar` |
| HydroSim | `D:\Bathymetry\Projets\HydroSim` | banc d'essai : sets d'instruments, flux NMEA / N2K / Signal K, journaux sonar, vérité terrain ; lecteurs Python de référence. Environnement : `pip install -e ".[env]"` (ou `".[all]"`, ou `-r requirements-dev.txt` : numpy, pyproj, scipy pour le set de référence) ; `python -m hydrosim check SET` dit ce qui manque, la simulation refuse de démarrer sinon. Lancé seulement, jamais modifié |
| DATAtest | `D:\Bathymetry\Projets\DATAtest` | données de test (**jamais dans le dépôt**) |
| bathycore | à créer | code partagé, en sous-module git épinglé (architecture § 8.1) |

## Fin de séance

Résumer dans `CHANGELOG.md` (section « Non publié ») ce qui a été fait, et lister les questions ouvertes à porter
dans la discussion « OpenCPN/HydroBridge » ou « OpenCPN/Général ».
