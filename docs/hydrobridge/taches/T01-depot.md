# T01 — Création du dépôt HydroBridge_pi (V0, étape 2)

Date : 2026-11-27. Étape V0 n° 2 de la conception v0.3 (§ 12). L'étape n° 1 (essai MCAP) est faite.

**Commence par un plan** (mode plan) et attends sa validation avant d'écrire.

## But

Un dépôt git local qui compile et passe ses essais sous Windows 32 bits (chaîne d'OpenCPN) et prépare la CI des
autres plateformes. **Aucun code métier**, pas de plugin, pas de wxWidgets.

## À faire

1. **Dépôt** : `git init` dans `D:\Bathymetry\Projets\OpenCPN_HydroBridge\HydroBridge_pi\` (branche `main`).
   Ce `CLAUDE.md` et `docs/taches/` y sont déjà.
2. **Fichiers de base** : `LICENSE` (GPL v2, copie de celle de PersonalDepth), `README.md` court et bilingue
   (but, état « conception », licence, lien vers `docs/`), `CHANGELOG.md` (section « Non publié »),
   `.gitignore` et `.gitattributes` (repris de PersonalDepth, à adapter), `deps/THIRD_PARTY.md` (MCAP 2.2.0, MIT,
   origine `releases/cpp/v2.2.0`).
3. **Documents** : déjà copiés dans `docs/` (copies de référence du 2026-11-27) : architecture générale v0.5,
   conception v0.3, contrat v0.4, fichiers v0.2, essai MCAP. Vérifier qu'ils sont là ; ne rien supprimer dans
   `..\docs\` ni dans `..\essais\`. L'architecture générale n'est jamais modifiée dans ce dépôt (elle vient de la
   discussion « OpenCPN/Général ») ; ajouter en tête de `docs/` un `LISEZMOI.md` d'une ligne par document
   (rôle, version, d'où il vient).
4. **Dépendance** : copier `..\essais\mcap\deps\mcap-cpp-2.2.0\` dans `deps/mcap-cpp-2.2.0/` (avec sa licence).
5. **Bibliothèque `hb_io`** (statique) : `src/io/McapFile.h/.cpp` = les adaptateurs `HbFileWriter` /
   `HbFileReader` et la fonction d'ouverture UTF-8 de l'essai (`essais/mcap/hb_mcap_essai.cpp`), plus le seul
   fichier qui définit `MCAP_IMPLEMENTATION`. Les règles MCAP de `CLAUDE.md` s'appliquent (définitions de
   compilation `MCAP_PUBLIC=`, `MCAP_COMPRESSION_NO_LZ4`, `MCAP_COMPRESSION_NO_ZSTD` portées par la cible).
   La fonction d'ouverture UTF-8 ira plus tard dans `bathycore/util` : la garder isolée (`src/io/FileOpen.h`).
6. **Essais** (`tests/test_io.cpp`, style `CHECK` de PersonalDepth, `ctest`) : reprendre l'essai MCAP —
   écriture de 10 min au profil `hydrobridge`, relecture (6063 messages), arrêt brutal + coupure de 37 octets
   (6062), phrase à somme fausse conservée, **chemin accentué** (`Données été`), et un cas « fichier > 4 Go » **non
   lancé par défaut** (option `--gros`) pour vérifier les positions 64 bits. Fichiers temporaires dans le dossier de
   build, effacés à la fin.
7. **CMake** : C++17, réglages MSVC / Unix de `CLAUDE.md`, option `HB_BUILD_TESTS` (ON), pas d'installation.
8. **`build.ps1`** sur le modèle de PersonalDepth : environnement VS 2026 x86, configuration, compilation
   (`build.log`), décompte des erreurs et avertissements, copie de la `msvcp140.dll` d'OpenCPN à côté des essais,
   `ctest`. Options `-Clean`. Fichier en UTF-8 **avec BOM** et `[Console]::OutputEncoding` en UTF-8.
9. **CI** `.github/workflows/build.yml` (inspiré de PersonalDepth, sans paquet ni release) : Windows x86 MSVC,
   Debian 12 x86_64, arm64, armhf (qemu, essais allégés), macOS universel ; compilation + `ctest`. Elle ne pourra
   être vérifiée qu'après un premier push : la préparer, ne pas pousser.

## Critères de fin

- `powershell -ExecutionPolicy Bypass -File build.ps1` : 0 erreur ; avertissements limités aux C4244 de MCAP ;
  tous les essais réussis, chemin accentué compris.
- Compilation et essais aussi sous Linux si un environnement est disponible (WSL), sinon le dire.
- Aucun fichier modifié hors de `HydroBridge_pi\`.
- **Un seul commit local** proposé (message en français) après relecture par l'utilisateur ; pas de push, pas de
  dépôt GitHub.
- Compte rendu : ce qui est fait, écarts par rapport à cette consigne, questions ouvertes (à porter dans
  « OpenCPN/HydroBridge »), et ajout au `CHANGELOG.md`.

## Hors champ (tâches suivantes)

`bathycore` et `.hbj` (T02), brut MCAP complet avec canaux et repères de temps (T03), NMEA 0183 direct (T04),
plugin minimal (T05), ligne de commande (T06).
