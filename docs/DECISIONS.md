# Journal des décisions

Une ligne par décision : date, décision, raison. Le détail de D1 à D14 est dans l'archive de l'ancienne
architecture (`OpenBathy-archive-ancienne-architecture.md`, Projet Claude Desktop) ; la v0.9 est dans le dépôt
(`docs/archives/OpenCPN-architecture-generale.md`). Les questions qui reviennent à l'auteur (§ 6.2) sont dans
`A-VALIDER.md`.

## Avant OpenBathy : architecture générale OpenCPN (v0.1 à v0.15), résumé

| Date | Décision | Raison |
|---|---|---|
| 2026-11-27 | **D1** — C2 : attributs de fond facultatifs `bi`, `e1`, `e2`, `chan`, `f_khz` (`proto` 1.2) ; `.hbj` avec taille d'enregistrement et masque dans l'entête | imagerie et nature du fond sans casser le format |
| 2026-11-27 | **D2** — C3 : imagerie, couverture et contacts dans `.pdi` (format d'imagerie existant), pas dans les tuiles de profondeur ; un seul écrivain | réutiliser le format de PersonalDepth |
| 2026-11-27 | **D3** — rendu des mosaïques, attributs et contacts par l'afficheur (BathyView) ; échogramme par HydroBridge | la colonne d'eau n'entre ni dans la base ni sur la carte ; seul HydroBridge a les pings |
| 2026-11-27 | **D4** — code partagé (ex-`bathycore`, désormais `libs/`) ; le code sonar de PersonalDepth (`.sl2` / `.sl3`) devient le point de départ de `libs/sonar` | une seule implémentation |
| 2026-11-27 | **D5** — C1 = MCAP (essai réussi MSVC x86, Linux 4 architectures, macOS) ; `MCAP_PUBLIC` vide, fichiers ouverts par notre couche | format ouvert, outils existants, aucune dépendance |
| 2026-11-27 | **D6** — Estran hors du projet ; tout le code de la chaîne est libre (GPL v2+) | licence |
| 2026-11-27 | **D7** — formats C3 versionnés `majeure.mineure` ; majeure inconnue refusée | compatibilité |
| 2026-11-27 | **D8** — contacts modifiés par l'utilisateur : surcouche dans la base de l'afficheur (UUID), reprise par le post-traitement comme éditions | aucune écriture chez l'autre produit |
| 2026-11-27 | **D9** — une seule couche d'ouverture de fichiers (`libs/util` : chemins UTF-8, positions 64 bits) | chemins accentués sous Windows, fichiers > 4 Gio |
| 2026-11-27 | **D10** — Windows : `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR`, essais avec la `msvcp140.dll` d'OpenCPN 5.14 (empreinte contrôlée en CI) | OpenCPN 5.14 livre une `msvcp140.dll` de 2017 : `std::mutex` plante sans la macro |
| 2026-11-27 | **D11** — le dépôt fait foi pour les documents ; les copies hors dépôt sont des miroirs | une seule source |
| 2026-11-27 | **D12** — `bathycore` amorcé par HydroBridge (`util` fichiers, `model` `.hbj`) ; JSON, SHA-256 et décompression apportés par PersonalDepth | ne pas attendre |
| 2026-11-27 | **G1–G5** — `bathycore` public ; `util` amorcé avec `FileOpen` ; `.hbj` de version inconnue refusé (G3) ; champ absent = inconnu (G4) ; sondes en ordre croissant par flux (G5) | précisions du contrat C2 |
| 2026-11-27 | **D13** — code tiers figé dans `deps/` sans modification (miniz 3.1.2, SDK LZMA 26.06), empreintes contrôlées, symboles cachés, pas de noms compatibles zlib | cohabitation avec les autres plugins d'OpenCPN |
| 2026-11-28 | **D14** — symboles cachés dans toutes les bibliothèques ; contrôles d'intégrité par défaut (adler32, CRC-32) (résumé reconstitué d'après T03 et le journal de `bathycore` ; à corriger d'après l'archive v0.15 si besoin) | aucun symbole visible hors du plugin ; fichiers abîmés détectés |

## OpenBathy

| Date | Décision | Raison |
|---|---|---|
| 2026-11-28 | Réorganisation : un seul dépôt `margouilla/OpenBathy` (architecture v0.1), HydroBridge application autonome 64 bits, BathyView seul plugin, PersonalDepth gelé | fin des sous-modules, des étiquettes entre bibliothèques et des relais entre discussions |
| 2026-11-28 | Dépôt **public** dès sa création ; historique de `HydroBridge_pi` (privé jusque-là) rendu public avec le reste (A-VALIDER Q1, Q2 : validé par l'auteur) | CI gratuite, testeurs, GPL |
| 2026-11-28 | Reprise des trois dépôts par `git filter-repo` (chemins réécrits vers l'arborescence finale), puis fusion `--allow-unrelated-histories` ; chaque commit repris porte « (origine : dépôt@commit) » ; étiquettes préfixées `bathycore/…`, `personaldepth/…` | `git log` et `git blame` suivent les fichiers à leur nouvelle place sans `--follow` ; les étiquettes `v*` d'origine ne déclenchent rien |
| 2026-11-28 | Modifications non committées de `bathycore` (v0.2.0) et de `HydroBridge_pi` (documents T03, conception) reprises telles quelles dans deux commits à part | rien de perdu ; les dossiers d'origine restent intacts |
| 2026-11-28 | Arborescence : `libs/` (util, model), `apps/hydrobridge/`, `plugins/bathyview/` (ex-`PersonalDepth_pi` entier), `deps/` (miniz, LZMA, MCAP), `tests/<libs|hydrobridge|bathyview>/`, `tools/` (outils Python des libs, `ci/`), `docs/<libs|hydrobridge>/`, `docs/archives/` | § 4 ; essais regroupés dans `tests/` |
| 2026-11-28 | Espace de noms C++ `bathycore::`, en-têtes `bathycore/…` et cibles `bathycore::util` / `bathycore::model` gardés | pas de changement sans gain ; renommage possible plus tard en un seul commit |
| 2026-11-28 | Un seul `CMakeLists.txt` racine ; options `OPENBATHY_HYDROBRIDGE` (par défaut en 64 bits seulement, refusé en 32 bits), `OPENBATHY_BATHYVIEW`, `OPENBATHY_LIBS_TESTS`, `OPENBATHY_REQUIRE_PYTHON` ; exécutables dans `build/bin` | une seule version et une seule configuration ; HydroBridge 64 bits (§ 4) |
| 2026-11-28 | Windows : deux dossiers de compilation (`build-x86` : libs + BathyView ; `build-x64` : libs + HydroBridge) par `build.ps1 -Cible` | BathyView suit OpenCPN (x86), HydroBridge est en 64 bits |
| 2026-11-28 | Une seule CI (`.github/workflows/build.yml`) : libs partout, BathyView sur Windows x86 / Debian 12-13 x86_64 et arm64 / armhf / macOS, HydroBridge sur Windows x64 / Debian 12 x86_64 et arm64 / macOS ; libs seules sur i686 (fichier > 4 Gio) ; paquets en « Artifacts » ; **aucune release** (le brouillon de release de PersonalDepth est retiré) | § 4 ; publication = § 6.2 point 3 |
| 2026-11-28 | BathyView garde provisoirement ses copies de code tiers (`plugins/bathyview/third_party/` : SQLite 3.38.2, miniz modifié, SDK LZMA, delaunator) et son cœur `src/core` (JSON, SHA-256, archives, fichiers en double avec `libs/util`) | étape 4 : comportement inchangé ; le passage sur `libs/` (une seule implémentation) est une tâche à part, avec ses propres essais |
| 2026-11-28 | Modèles d'issues et de pull request de PersonalDepth non repris à la racine | textes publics propres à PersonalDepth ; à refaire quand BathyView sera proposé aux testeurs |
| 2026-11-28 | CI : 0 avertissement exigé pour `libs/`, `apps/hydrobridge/` et leurs essais ; BathyView affiche les siens sans bloquer (MSVC x86 : C4996 `fopen` / `getenv`, C4244 / C4267 conversions 64 → 32 bits dans `src/core` : `BathyDb`, `NcConvert`, `NetCdf`, `PointCloud`…) | code de PersonalDepth jamais contrôlé ; certaines conversions peuvent tronquer au-delà de 4 Gio en 32 bits : à corriger lors du passage sur `libs/` |
| 2026-11-28 | BathyView (étape 4) : nom affiché « BathyView » partout où « PersonalDepth » apparaissait ; départ vierge (aucun réglage repris) (A-VALIDER Q3, Q4 : validé par l'auteur) | coexistence avec PersonalDepth, sans écriture commune |
| 2026-11-28 | BathyView : identifiants `BathyView_pi` (bibliothèque, classe, dossier de données), `/PlugIns/BathyView`, `BathyView_<code>.po`, paquet `BathyView-…`, `application=BathyView` (NOAA), catalogue lu dans `OpenBathy/plugins/bathyview/data/catalog.json` ; options et cibles CMake `PD_*`, `pd_core`, `pd-package` gardées | s'installer à côté de PersonalDepth ; noms internes sans effet visible |
| 2026-11-28 | BathyView garde les identifiants de **format** de PersonalDepth (`meta.format = 'PersonalDepth 1'`, `PersonalDepth_datum.sqlite`, `# PD-RAMP`, `.pdb` / `.pdi` / `.pdtide` / `.pdgrid` / `.pdfmt`) et le message « base créée par une version antérieure de PersonalDepth » | lire les bases et fichiers existants ; le message parle bien de PersonalDepth |
| 2026-11-28 | BathyView : symboles cachés (`pd_core`, `pd_thirdparty`, plugin) ; essai `bathyview_exports` (seuls `create_pi` / `destroy_pi` ; aucun symbole `pd::`, SQLite, miniz, LZMA) | sous Linux, deux plugins qui exportent les mêmes symboles s'interposent : PersonalDepth et BathyView partagent le même code, bientôt en versions différentes |
| 2026-11-28 | En-têtes de licence des fichiers repris (« PersonalDepth_pi - … », « bathycore - … », « HydroBridge_pi - … ») laissés tels quels, sauf fichiers renommés | pas de bruit dans l'historique ; les nouveaux fichiers portent « OpenBathy - … » |
| 2026-11-28 | CI macOS : wxWidgets **3.2.8** (au lieu de 3.2.6) pour l'édition de liens de BathyView | 3.2.6 (zlib, libpng intégrées) ne compile plus avec le SDK de Xcode 16.4 ; ABI stable dans la série 3.2 et le plugin utilise le wxWidgets d'OpenCPN à l'exécution (`PdMacFixWx.cmake`) ; Windows et Linux inchangés |
| 2026-11-28 | Contrat C2 **v0.5** (`docs/contrat-C2.md`, étape 5) : messages de plugin `HYDROBRIDGE_*_V1` remplacés par des messages JSON sur la WebSocket du service (`ws://<hôte>:10120/v2`, protocole 2.0 : `hello`, `status`, `soundings`, `journal`, `session_end`, `tiles`, `contacts`, `fetch`, `error`) ; mêmes contenus de sondes et mêmes règles (G4, G5, simulé, `zref`) | HydroBridge devient une application autonome, éventuellement sur une autre machine |
| 2026-11-28 | **BathyView seul écrivain de la base** : HydroBridge n'écrit plus de `.pdi` de session ; tuiles d'imagerie (256 × 256, 8 bits, zlib) et vignettes des contacts (PNG) envoyées en messages binaires joints ; BathyView calcule la pyramide | architecture § 3 ; une base n'a qu'un écrivain, même sur une autre machine |
| 2026-11-28 | Rattrapage par le réseau (`resume` dans `hello`, `fetch` par `seq` ou par temps, réponses `replay`), au moins 10 min gardées en mémoire par HydroBridge, puis relecture de son `.hbj` | BathyView ne peut plus lire le `.hbj` s'il est sur une autre machine |
| 2026-11-28 | Accès au service : réseau du bord, lecture libre, commandes avec code d'appairage (A-VALIDER Q5 : validé par l'auteur) ; BathyView ne fait que lire | Raspberry Pi sans écran joignable ; réglages protégés |
| 2026-11-28 | Contrat v0.4 renommé `docs/contrat-C2.md` (historique git gardé) ; architecture § 3 renvoie à la v0.5 | un seul nom stable pour le contrat partagé par les deux produits |
| 2026-11-28 | macOS : `-Wl,-no_warn_duplicate_libraries` à l'édition de liens | le ld d'Xcode 15+ signale une bibliothèque statique liée par deux chemins (ordre normal de CMake) ; ce n'est pas un avertissement de notre code, la règle « 0 avertissement » reste entière |
| 2026-11-28 | Étape 6 (accord de l'auteur) : `margouilla/bathycore` et `margouilla/HydroBridge_pi` archivés sur GitHub avec README de renvoi ; `OpenCPN_HydroBridge\` trié (A-VALIDER Q6) : sources et résultat de l'essai MCAP dans `tests/hydrobridge/essai-mcap/`, le reste (renvois, images, `Gemini\Emulateur` aux licences inconnues) archivé sur place en lecture seule | § 8 étape 6 ; rien de publié dont la licence est inconnue |
| 2026-11-28 | `docs/note-format-deeprey.md` (format des bases Deeprey Bathy) gardée hors du dépôt public (`.gitignore`), à la demande de l'auteur | § 6.2 point 3 ; format d'un plugin tiers retrouvé par analyse, publication à décider si un lecteur est écrit |
