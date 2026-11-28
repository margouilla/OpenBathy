# Essai MCAP — HydroBridge, contrat C1 (2026-11-27, version 2)

But : vérifier les critères de l'architecture générale (§ 3) avant de retenir MCAP pour le brut :
compilation avec la chaîne d'OpenCPN (Windows 32 bits MSVC x86, Linux x86_64 / arm64 / armhf, macOS,
Raspberry Pi), écriture, relecture, récupération d'un fichier tronqué, lecture par l'outil `mcap` et par
la bibliothèque Python.

Bibliothèque : **MCAP C++ 2.2.0** (étiquette `releases/cpp/v2.2.0`, licence MIT), en-têtes figés dans
`deps/mcap-cpp-2.2.0/` (260 Ko), **sans lz4 ni zstd** (`MCAP_COMPRESSION_NO_LZ4`, `MCAP_COMPRESSION_NO_ZSTD`).
Aucun fil ni mutex dans la bibliothèque.

## Ce que fait l'essai (`hb_mcap_essai.cpp`)

`write` : 10 minutes simulées au profil `hydrobridge` — métadonnée `session` (simulé, session HydroSim),
pièce jointe `registry.json`, canaux `/raw/udp10110` (`nmea0183`, 5 Hz, dont une phrase à somme de
contrôle fausse gardée telle quelle), `/raw/udp1457` (`n2k-ydraw`, 5 Hz), `/hb/events` et `/hb/clock`
(JSON) ; un bloc (chunk) fermé et vidé sur disque chaque seconde, sans compression.
Avec `x` : arrêt brutal (ni résumé ni pied) ; le script coupe en plus 37 octets au milieu d'un enregistrement.
`read` : relecture avec reprise sans résumé (`ReadSummaryMethod::AllowFallbackScan`), comptage par canal,
contrôle des sommes NMEA.

Attendu : **6063** messages (fichier complet), **6062** (tronqué : seul le dernier bloc est perdu),
**1** phrase à somme fausse conservée.

## Résultats

| Cible | Compilateur | Compile | Écrit / relit | Fichier tronqué | Fichier identique à x86_64 |
|---|---|---|---|---|---|
| Linux x86_64 | GCC 13.3 | oui, 0 avertissement (`-Wall -Wextra`) | 6063 / 6063 | 6062 | — |
| Linux i686 (32 bits) | GCC 13.3 `-m32` | oui | 6063 | — | oui, octet pour octet |
| Linux arm64 | GCC 13 croisé (exécuté sous qemu) | oui | 6063 | — | oui |
| Linux armhf (Raspberry Pi 32 bits) | GCC 13 croisé (qemu) | oui (notes d'ABI `-Wpsabi` seulement) | 6063 | — | **oui, octet pour octet** |
| Windows 32 bits | MinGW-w64 i686 (posix et win32) | oui (exécutable PE32 lié) | non exécuté | — | — |
| **Windows 32 bits, chaîne d'OpenCPN** (poste, 2026-11-27) | **MSVC 19.51 x86** (Visual Studio 2026), `msvcp140.dll` d'OpenCPN 5.14 | **oui** (v1 : 99 avertissements ; **v2 : 11**, C4244 de la bibliothèque) | **6063 / 6063** ; chemin accentué : 609 | **6062** | — |

Avertissements MSVC du premier essai : 86 × C4251 (classes MCAP exportées de la DLL, car `MCAP_PUBLIC` vaut
`__declspec(dllexport)` par défaut), 11 × C4244 (conversions `uint64_t` → `size_t` en 32 bits, tailles bornées),
2 × C4996 (`fopen`). **Version 2 de l'essai** (même jour) : `MCAP_PUBLIC` vide (aucun symbole exporté par le
plugin), `_CRT_SECURE_NO_WARNINGS`, couche fichier propre (ci-dessous) ⇒ restent les C4244 de la bibliothèque.
GCC et MinGW : 0 avertissement.

Outils :
- **outil `mcap`** (0.4.0, construit depuis les sources) : `info` lit le profil, les 4 canaux, la pièce jointe et
  la métadonnée ; `doctor` sans erreur (seul avertissement : profil « hydrobridge » non répertorié, attendu) ;
  `recover` sur le fichier tronqué : 6062 messages, pièce jointe et métadonnée récupérées, code 3 (« récupération
  avec perte », normal : fichier coupé au milieu d'un enregistrement) ; le fichier récupéré est relu par l'essai.
- **bibliothèque Python `mcap`** : fichier complet lu (messages, pièce jointe, métadonnée) ; fichier tronqué :
  le lecteur par défaut (`make_reader`) **échoue** (il cherche le pied du fichier) ; le lecteur séquentiel
  (`NonSeekingReader`, `iter_messages(log_time_order=False)`) lit les 6062 messages avant la coupure.

Constats pour HydroBridge :
1. Écrire les messages **dans l'ordre de leur heure de réception** (`log_time` croissant) : `doctor` le contrôle ;
   c'est naturel en direct (heure prise à la lecture), à surveiller en rejeu et dans HydroSim.
2. Fermer le bloc chaque seconde : `closeLastChunk()` puis `dataSink()->flush()` ; perte maximale ≈ 1 s.
3. Compression par défaut de la bibliothèque = zstd : la mettre explicitement à `None`.
4. **Couche fichier propre à HydroBridge** (`HbFileWriter` / `HbFileReader`, version 2 de l'essai) au lieu de
   `FileWriter` / `FileReader` de MCAP :
   - **chemins UTF-8 sous Windows** (`_wfopen`, `wmain`) : `fopen` de MCAP n'accepte que la page de code ANSI, un
     dossier comme `Documents\Données` échouerait ;
   - **positions 64 bits** partout (`_fseeki64`, `fseeko`) : le lecteur fourni utilise `fseek(long)` sur Linux, limité
     à 2 Go en 32 bits (armhf, i686).
   Vérifié sous Linux (dossier `Données été`), MinGW et armhf : fichiers identiques octet pour octet à la version 1.
6. **`MCAP_PUBLIC` vide** quand la bibliothèque est compilée dans le plugin (pas d'export de symboles).
7. Console Windows en UTF-8 (`SetConsoleOutputCP`) pour les messages accentués.
5. Lecteurs Python d'un fichier tronqué : passer par `NonSeekingReader` (ou `mcap recover` d'abord).

## Conclusion

Critères de l'architecture générale (§ 3) **remplis** sauf macOS : compilation Windows 32 bits avec la chaîne
d'OpenCPN, Linux x86_64 / arm64 / armhf (Raspberry Pi) ; écriture, relecture, fichier tronqué récupéré
(`mcap recover`) ; lecture par l'outil `mcap` et par la bibliothèque Python. **MCAP retenu pour C1.**

## Reste à faire

1. ~~Relancer `essai.ps1` (version 2)~~ → **fait le 2026-11-27** : 11 avertissements (C4244 de la bibliothèque
   seulement), 6063 / 6062 messages, chemin accentué `resultats\Données été` écrit et relu (609 messages).
   Affichage des accents dans PowerShell corrigé dans le script (`[Console]::OutputEncoding` en UTF-8).
2. Ouvrir `resultats\ok.hbr.mcap` dans l'outil `mcap` (si installé) ou avec Python : `pip install mcap`.
3. **macOS universel** : à faire par la CI GitHub du futur dépôt (aucune machine macOS ici).
4. Reporter le résultat dans l'architecture générale (§ 3, D5) : discussion « OpenCPN/Général ».
