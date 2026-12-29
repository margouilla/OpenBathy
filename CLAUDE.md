# OpenBathy — consignes pour Claude Code

Chaîne libre de bathymétrie : instruments → **HydroBridge** (application, 64 bits) → **BathyView** (seul plugin
OpenCPN). GPL v2+, auteur Marcaurelio Franzetti (margouilla). Dépôt public `margouilla/OpenBathy`.

## Lire

- `docs/architecture.md` — référence (produits, formats, organisation). Le lire au début de chaque tâche.
- `docs/DECISIONS.md` — journal ; **toute décision technique y est notée** (une ligne : date, décision, raison).
- `docs/A-VALIDER.md` — questions à l'auteur.
- Le reste (`docs/hydrobridge/`, `docs/libs/`, contrats) : seulement quand la tâche le demande.

## Qui décide

Claude Code décide seul de tout ce qui est technique, et le note. Il **s'arrête et demande** (question, options,
recommandation écrites dans `docs/A-VALIDER.md`) pour : interface (fenêtres, réglages, textes, page web) ;
matériel nécessaire ; licence, ce qui est rendu public, toute publication de version ; compromis de
fonctionnement visibles ; partage des données et vie privée ; ce qui ne peut pas être défait (suppression,
archivage). Architecture § 6.2.

## Arborescence

`libs/` (C++17 sans wxWidgets : `util`, `model`…) · `apps/hydrobridge/` · `plugins/bathyview/` · `deps/` (code
tiers figé) · `tests/<libs|hydrobridge|bathyview>/` · `tools/` · `docs/`. Un seul `CMakeLists.txt` racine.

## Règles techniques

- Une seule implémentation de chaque fonction ; ce qui sert à deux produits va dans `libs/`.
- Symboles cachés partout ; 0 avertissement dans notre code (GCC `-Wall -Wextra`, MSVC `/W3`).
- Tout fichier est ouvert par `libs/util` (chemins UTF-8, positions 64 bits) ; sommes de contrôle vérifiées par
  défaut ; formats binaires lus et écrits octet par octet, ordre d'octets explicite.
- Code tiers : libre, compatible GPL v2+, copié sans modification dans `deps/`, empreintes dans
  `deps/README.md` (essai `deps`).
- MSVC : `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` obligatoire (D10), `/utf-8`, `NOMINMAX`, `_USE_MATH_DEFINES`,
  `_CRT_SECURE_NO_WARNINGS` ; Unix `_FILE_OFFSET_BITS=64`.
- MCAP : `MCAP_PUBLIC=` vide, ni lz4 ni zstd, fichiers ouverts par `HbFileWriter` / `HbFileReader` seulement.
- Unités SI, temps en µs UTC (ns dans le brut), profondeur positive vers le bas **avec sa référence** ; données
  simulées marquées jusqu'au bout ; **jamais de `DATAtest`** dans le dépôt.
- Commentaires et messages en français, identifiants en anglais ; en-tête de fichier source :
  `// OpenBathy - <produit> ... // Copyright (C) 2026 Marcaurelio Franzetti ... // SPDX-License-Identifier: GPL-2.0-or-later`.
- Commandes données à l'auteur en syntaxe PowerShell.

## Compiler

- Windows : `powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview` (x86, comme OpenCPN 5.14 ;
  `-Arch x64` : OpenCPN 5.15 et suivants, wxWidgets 3.4.0) ou
  `-Cible hydrobridge` (x64) ; `-Gros` : essais > 4 Gio.
- Linux / macOS : `cmake -S . -B build ; cmake --build build ; ctest --test-dir build`.
- Avant chaque envoi à la CI d'un changement de BathyView ou de HydroBridge : compiler et essayer aussi sous WSL
  avec `tools/essais-wsl.sh` (`docs/essais-locaux.md`) : `Debian12` (GCC 12), `Debian` (GCC 14, Clang 19), puis
  `Ubuntu2604` (GCC 15), 0 avertissement ; `essais-wsl.sh flatpak` (dans `Debian`) si le changement touche au paquet, à
  CMake ou à l'interface de BathyView ; ASan + UBSan (`… clang san`) pour un changement de code mémoire. Node.js est
  installé dans les trois (`/usr/bin/node`, essais de la page ; outils : `docs/essais-locaux.md`). Si une distribution manque,
  le dire à l'auteur et ne pas installer de paquets sans son accord.

## Git

Messages de commit en français. Session locale : commit et envoi directement sur `main`, sans demande de fusion
(les demandes de fusion servent aux sessions dans le cloud). Ne jamais réécrire l'historique publié ni déplacer une étiquette. Pas de release
ni de paquet publié sans accord (§ 6.2). Fin de tâche : journal du produit (`*/CHANGELOG.md`, « Non publié »)
et `docs/DECISIONS.md` à jour.
