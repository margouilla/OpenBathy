# bathycore — consignes pour Claude Code

Code **partagé** de la chaîne libre de bathymétrie OpenCPN (acquisition → traitement → base → affichage).
Dépôt public `margouilla/bathycore`, GPL v2+, auteur Marcaurelio Franzetti (margouilla). Inclus par chaque module
en **sous-module git épinglé sur une étiquette** `v0.x.y` ; une mise à jour = changer d'étiquette dans un commit
à part.

## Lire d'abord

`docs/LISEZMOI.md` (rôle des parties, documents de référence). Le document de référence est l'architecture
générale (§ 8.1), tenue dans la discussion « OpenCPN/Général » et copiée dans le dépôt de chaque module.

## Chaque partie a un propriétaire

| Partie | Contenu | Propriétaire (décide) |
|---|---|---|
| `util` | ouverture de fichiers (UTF-8, 64 bits) ; puis JSON, SHA-256, décompression | Général (fichiers : HydroBridge ; le reste : PersonalDepth) |
| `model` | sonde ; lecture / écriture `.hbj` (contrat C2) | HydroBridge |
| `c3` | `.pdb` / `.pdi`, `TileCodec`, `WebMerc`, contacts (contrat C3) | PersonalDepth |
| `vref` | références verticales | PersonalDepth |
| `tide` | marée | PersonalDepth |
| `geo` | projections, géodésie | PersonalDepth |
| `sonar` | journaux d'écran, mosaïque latérale | HydroBridge (après le transfert) |

Une partie ne change que sur décision de la discussion de son propriétaire ; les autres proposent. Si la tâche
semble l'exiger, s'arrêter et proposer un texte pour la discussion concernée.

## Règles

- Une partie = un dossier (`<partie>/include/bathycore/<partie>/`, `<partie>/src/`), un espace de noms
  (`bathycore::<partie>`), une cible CMake statique (`bathycore_<partie>`, alias `bathycore::<partie>`).
  Aucune partie ne dépend d'une partie absente ; `util` ne dépend de rien.
- Entrée : une bibliothèque utilisée par au moins deux dépôts vient ici ; sinon elle reste dans son dépôt.
- C++17 **sans wxWidgets** ; **0 avertissement** (GCC `-Wall -Wextra`, MSVC `/W3`) ; unités SI ; temps en µs UTC.
- Réglages : MSVC `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` (obligatoire, D10), `/utf-8`, `NOMINMAX`,
  `_USE_MATH_DEFINES`, `_CRT_SECURE_NO_WARNINGS` ; Unix `_FILE_OFFSET_BITS=64`.
- Tout fichier est ouvert par `bathycore::util` (chemins UTF-8 sous Windows, positions 64 bits, D9).
- Formats binaires lus et écrits octet par octet, ordre d'octets explicite (pas de copie de structures).
- Données de test : simulées seulement (HydroSim), marquées simulées ; **jamais** de `DATAtest`.
- Commentaires et messages en français ; identifiants en anglais. En-tête de chaque fichier source :
  ```
  // bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
  // Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
  // (texte GPL v2 « or (at your option) any later version »)
  // SPDX-License-Identifier: GPL-2.0-or-later
  ```
- Dépendances : libres, compatibles GPL v2+, figées dans `deps/` avec licence et version ; aucune sans accord.
- CI sur 6 plateformes dès chaque étiquette : Windows x86 (VS 2022, `msvcp140.dll` d'OpenCPN 5.14 à empreinte
  contrôlée), Linux x86_64 / i686 / arm64 / armhf, macOS universel.
- Commandes données à l'utilisateur en syntaxe PowerShell.

## Git

Ne pas committer ni pousser sans qu'on le demande ; ne jamais réécrire l'historique ; une étiquette n'est posée
qu'après relecture par l'utilisateur et n'est jamais déplacée. Messages de commit en français.

## Fin de séance

Résumer dans `CHANGELOG.md` (section « Non publié ») ce qui a été fait, avec les questions ouvertes et la
discussion où les porter.
