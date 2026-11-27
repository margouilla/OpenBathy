# T02 — Amorce de `bathycore` et journal `.hbj` (V0, étape 3)

Date : 2026-11-27. Applique : architecture v0.8 (§ 8.1, D9), contrat v0.4 (§ 2 et § 6), conception v0.3 (§ 12).

**Décisions de « OpenCPN/Général » (architecture v0.8, `docs/OpenCPN-architecture-generale.md`, § 3.2, § 8.1,
§ 10 G1–G3)** — à relire avant de commencer :
- **G1** : `bathycore` est créé par HydroBridge, dans `D:\Bathymetry\Projets\bathycore\`, dépôt GitHub **public**
  `margouilla/bathycore` dès cette tâche ; nom retenu.
- **G2** : `bathycore/util` est amorcé avec l'ouverture de fichiers seule (`FileOpen`) ; PersonalDepth y ajoutera
  JSON, SHA-256 et décompression ; `util` reste propriété de « Général ». Aucun JSON, SHA-256 ni décompression
  écrit ici.
- **G3** : un `.hbj` de version de format inconnue (≠ 1) est refusé avec un message clair ; les extensions passent
  seulement par la taille d'enregistrement et le masque (déjà écrit au contrat v0.4, § 6.5).
- Règles d'amorçage du § 8.1 : un dossier, un espace de noms et une cible CMake par partie ; aucune partie ne
  dépend d'une partie absente ; `util` ne dépend de rien.

**Commence par un plan** (mode plan) et attends sa validation avant d'écrire.

## But

Un dépôt `bathycore` public, testé sur les 6 plateformes, contenant `util` (ouverture de fichiers) et `model`
(lecture / écriture `.hbj`), étiqueté `v0.1.0`, et HydroBridge qui l'utilise en sous-module.

## À faire

### A. Dépôt `bathycore`
1. `git init` dans `D:\Bathymetry\Projets\bathycore\` (branche `main`) : `LICENSE` (GPL v2), `README.md` bilingue
   (but : code partagé de la chaîne libre de bathymétrie OpenCPN ; parties et propriétaires de l'architecture
   § 8.1), `CHANGELOG.md`, `.gitignore`, `.gitattributes`.
2. `CLAUDE.md` court : rôle du dépôt ; **chaque partie a un propriétaire** (tableau de l'architecture § 8.1) et
   ne change que sur décision de sa discussion ; règles communes (C++17 sans wxWidgets, GPL v2+, en-têtes de
   fichiers, réglages MSVC / Unix, ouverture des fichiers par `util`) ; même règles git que HydroBridge.
3. Arborescence : `util/` et `model/` (sources et en-têtes), `tests/`, `tools/`, `docs/`. Espace de noms
   `bathycore::util`, `bathycore::model`. Cibles CMake statiques `bathycore_util`, `bathycore_model`, avec alias
   `bathycore::util`, `bathycore::model` ; utilisables par `add_subdirectory` depuis un module.
4. CI dès la première étiquette (architecture § 8.1) : Windows x86 (VS 2022, `msvcp140.dll` d'OpenCPN 5.14 à
   empreinte contrôlée, macro `std::mutex`, D10), Linux x86_64, **i686**, arm64, armhf (qemu), macOS universel ;
   compilation, `ctest` (chemins UTF-8 et fichiers > 2 Go compris, ce dernier au moins sur une plateforme 32 bits),
   et l'étape Python du § D.

### B. `util` : ouverture de fichiers
5. Déplacer `HydroBridge_pi/src/io/FileOpen.h/.cpp` dans `bathycore/util/` **à l'identique** (seul l'espace de
   noms change), avec ses essais (chemin accentué, positions au-delà de 4 Gio en option `--gros`).

### C. `model` : journal `.hbj` (contrat v0.4, § 2 et § 6)
6. Type `Sounding` : `t_us`, `lat`, `lon`, `z`, `tvu`, état (valide / douteux / rejeté / interpolé), drapeaux
   (simulé, estime, rejeu, édité), `stream` (0 à 4 095), `fix` (0 à 15), `bi`, `e1`, `e2`, `f_khz`, `chan` ;
   valeur absente = NaN (flottants), 0 (`f_khz`), 255 (`chan`). **Seulement ce type** : observation, ping et
   recette viendront quand un traitement en aura besoin.
7. `HbjWriter` : création (session UUID, drapeaux simulé / `zref = datum`, masque, bloc JSON **fourni par
   l'appelant** sous forme de texte — pas de bibliothèque JSON dans cette tâche), taille d'enregistrement 36 si
   aucun bit 2 à 6 du masque, sinon 52 ; entête écrit une fois ; `append` par lots ; `flush()` appelé par
   l'utilisateur de la classe (règle d'une seconde laissée à HydroBridge) ; refus d'un `stream` > 4 095 ou d'un
   `fix` > 15.
8. `HbjReader` : contrôle de la signature, de la version (G3), de la taille d'enregistrement (refus < 36), de la
   taille d'entête ; nombre d'enregistrements = ⌊(taille − entête) / taille d'enregistrement⌋ (dernier
   enregistrement incomplet ignoré) ; lecture par indice et par lots ; octets au-delà de ceux connus ignorés ;
   champ dont le bit de masque est à 0 rendu absent ; bits réservés ignorés ; bloc JSON rendu tel quel (texte).
9. Écriture et lecture **octet par octet en petit-boutien** (pas de `memcpy` de structures) ; fichiers ouverts par
   `bathycore::util`.

### D. Essais de référence
10. **Implémentation Python indépendante** `tools/hbj.py` (Python ≥ 3.10, bibliothèque standard seule), écrite
    **d'après le contrat** et non d'après le code C++ : écrire, lire, `dump`, et `from-truth` qui fabrique un `.hbj`
    à partir d'un `truth_depth.csv` de HydroSim (`t_us`, `footprint_lat`, `footprint_lon`,
    `seabed_below_surface_m` → `z`, `zref = surface`, `outlier` → état « douteux », drapeau **simulé**).
11. Données de référence dans `tests/data/` (données simulées, publiables), avec un `LISEZMOI.md` qui dit comment
    elles ont été produites :
    - une exécution courte de HydroSim, en lecture seule (par exemple
      `python -m hydrosim run sets\reference_dst810_hs75_hds.json --fast --duration 60`) → `truth_depth.csv`
      réduit à quelques centaines de lignes ;
    - `ref_36.hbj` et `ref_52.hbj` (attributs de fond inventés, documentés) produits par `hbj.py`, et les CSV
      des valeurs attendues ;
    - cas limites : fichier tronqué au milieu d'un enregistrement ; taille d'enregistrement 60 (extension future,
      octets à sauter) ; taille 32 (refus) ; version 2 (refus) ; masque partiel (`tvu` absent).
12. Essais C++ (`ctest`) : aller-retour 36 et 52 octets, absents, bits de qualité, `fix` dans `stream`, limites,
    relecture des fichiers de référence Python et comparaison aux CSV, cas limites, chemin accentué.
    Étape CI Python : le C++ écrit un fichier, `hbj.py` le relit et le compare (lecture croisée dans les deux sens).

### E. HydroBridge utilise `bathycore`
13. Dans `HydroBridge_pi` : `bathycore` en **sous-module** `extern/bathycore`, épinglé sur l'étiquette `v0.1.0` ;
    `hb_io` utilise `bathycore::util` ; suppression de `src/io/FileOpen.*` (déplacé) ; essais T01 inchangés et
    réussis ; CI qui récupère les sous-modules.
14. `docs/` de HydroBridge : conception v0.3 § 12 (étape 3 faite), `docs/LISEZMOI.md` (architecture **v0.8**,
    contrat v0.4 corrigé pour G3 — déjà fait le 2026-11-27, à vérifier), `CHANGELOG.md`.
15. CI de HydroBridge : ajouter Linux **i686** (règle de l'architecture § 8.1, que la CI de T01 n'a pas).

## Critères de fin

- `bathycore` : 0 erreur, 0 avertissement (GCC `-Wall -Wextra`, MSVC `/W3`) ; essais C++ et lecture croisée
  Python réussis ; CI verte sur les 6 plateformes (i686 compris).
- `HydroBridge_pi` : `build.ps1` comme en T01 (avertissements limités aux C4244 de MCAP), CI verte avec le
  sous-module.
- Étiquette `v0.1.0` de `bathycore` posée **après** relecture par l'utilisateur.
- Commits proposés et relus avant d'être faits ; publication de `bathycore` en public **avec l'accord explicite**
  de l'utilisateur au moment du premier push.
- Aucun fichier modifié hors de `bathycore\` et `HydroBridge_pi\` (HydroSim est seulement exécuté).
- Compte rendu : fait, écarts, questions ouvertes (pour « OpenCPN/HydroBridge » ou « OpenCPN/Général »).

## Hors champ

Types observation / ping / recette ; JSON, SHA-256, décompression (`util`, PersonalDepth) ; `c3`, `sonar`.
Brut MCAP complet avec canaux et repères de temps (T03), NMEA 0183 direct (T04), plugin minimal (T05).
