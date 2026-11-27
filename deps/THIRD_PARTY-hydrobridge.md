# Dépendances tierces / Third-party dependencies

Toutes les dépendances sont libres, compatibles GPL v2+, et figées dans ce dossier avec leur licence et
leur version. Aucune autre sans accord (voir `CLAUDE.md`).

| Dépendance | Version | Licence | Origine | Dossier |
|---|---|---|---|---|
| MCAP C++ (Foxglove) | 2.2.0 | MIT (`mcap-cpp-2.2.0/LICENSE`) | <https://github.com/foxglove/mcap>, étiquette `releases/cpp/v2.2.0`, dossier `cpp/mcap/include` | `mcap-cpp-2.2.0/` |

## MCAP C++ 2.2.0

- En-têtes seuls (13 fichiers, ≈ 250 Ko), copiés **sans modification** depuis l'essai MCAP du 2026-11-27
  (`..\essais\mcap\deps\mcap-cpp-2.2.0\`, voir `docs/HydroBridge_pi-essai-mcap.md`).
- Usage : format du brut d'acquisition (contrat C1, décision D5 de l'architecture générale).
- Réglages (portés par la cible `hb_io`, `CMakeLists.txt`) : `MCAP_PUBLIC=` (vide, aucun symbole exporté),
  `MCAP_COMPRESSION_NO_LZ4`, `MCAP_COMPRESSION_NO_ZSTD` (ni lz4 ni zstd : compression `None`).
  `MCAP_IMPLEMENTATION` est défini dans un seul fichier : `src/io/McapFile.cpp`.
- Les fichiers sont ouverts par `HbFileWriter` / `HbFileReader` (`src/io/McapFile.h`), jamais par
  `mcap::FileWriter` / `mcap::FileReader`.
- Avertissements MSVC C4244 internes à la bibliothèque (`uint64_t` → `size_t` en 32 bits) : acceptés.
