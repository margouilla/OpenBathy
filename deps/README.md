# Code tiers d'OpenBathy (`deps/`)

Règles (`docs/architecture.md` § 4, décision D13) : licence compatible GPL v2+, **copie sans modification**,
licence, version, origine et empreinte SHA-256 de chaque fichier notées ici et contrôlées par
`tools/check_deps.py` (essai `deps`). Toute mise à jour est notée dans `docs/DECISIONS.md` ; le dossier porte la
version.

| Code tiers | Version | Licence | Dossier | Utilisé par |
|---|---|---|---|---|
| miniz | 3.1.2 | MIT | `miniz-3.1.2/` | `libs/util` |
| SDK LZMA (7-Zip) | 26.06 | domaine public | `lzma-26.06/` | `libs/util` |
| MCAP C++ (Foxglove) | 2.2.0 | MIT | `mcap-cpp-2.2.0/` | `apps/hydrobridge` |
| SQLite | 3.38.2 | domaine public | `sqlite-3.38.2/` | `plugins/bathyview` |
| CivetWeb | 1.16 | MIT | `civetweb-1.16/` | `libs/net` (HydroBridge, BathyView) |
| csbschema (CCOM/JHC) | 1.1.2 | MIT | `csbschema-1.1.2/` | essais seulement (`tools/check_data_exports.py`) |

miniz et SDK LZMA : compilés en cibles à part (`bathycore_deps_miniz`, `bathycore_deps_lzma`) : avertissements
du code tiers seuls désactivés, **aucun symbole visible** (`-fvisibility=hidden`), pas de noms compatibles zlib
(`MINIZ_NO_ZLIB_COMPATIBLE_NAMES`), aucune ouverture de fichier par le code tiers (`MINIZ_NO_STDIO` ; les
archives 7z sont lues par un flux `ISeekInStream` posé sur `bathycore::util` `FileOpen`). Seule la partie
`util` en dépend.

Avis à reprendre dans les paquets qui incluent `bathycore::util` : `miniz-3.1.2/LICENSE` (MIT) ; ceux qui
incluent MCAP : `mcap-cpp-2.2.0/LICENSE` (MIT) ; ceux qui incluent `bathycore::net` (HydroBridge, BathyView) :
`civetweb-1.16/LICENSE.md` (MIT). BathyView : fichier `third-party-licenses.txt` du paquet et de l'installation,
écrit à la configuration par `plugins/bathyview/cmake/PdNotices.cmake` (miniz, CivetWeb, delaunator-cpp ; SQLite et
SDK LZMA mentionnés) ; HydroBridge : même règle quand il aura un paquet. Le SDK LZMA est dans le domaine public (aucun avis exigé ; on le
mentionne quand même).

SQLite : cible `pd_thirdparty` de BathyView (`plugins/bathyview/CMakeLists.txt`), mêmes règles (avertissements du
code tiers seuls coupés, symboles cachés). SQLite ouvre lui-même ses bases (chemin UTF-8, positions 64 bits) :
seule exception à « tout fichier est ouvert par `libs/util` ».

delaunator (triangulation de BathyView) **n'est pas dans `deps/`** : la copie reprise de PersonalDepth porte trois
corrections ; elle est devenue notre code (`plugins/bathyview/src/core/Delaunator.hpp`, avis MIT gardé en tête,
origine et corrections décrites ; `docs/DECISIONS.md`, 2026-11-29).

## miniz 3.1.2 — `miniz-3.1.2/`

- Licence : **MIT** (`LICENSE`).
- Origine : <https://github.com/richgel999/miniz>, publication `3.1.2` (commit `77d0dce8627735138c51770d1799a1ef48f2117d`),
  archive <https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip>
  (SHA-256 `f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a`).
- Fichiers repris de l'archive, sans modification : `miniz.c`, `miniz.h` (version d'un seul tenant), `LICENSE`.
- Emploi : inflate / deflate zlib et deflate brut (`bathycore/util/Zlib.h`), données des archives ZIP. Le
  répertoire ZIP est lu par notre code (`Archive.cpp`), pas par l'API ZIP de miniz (`MINIZ_NO_ARCHIVE_APIS`).

## SDK LZMA 26.06 — `lzma-26.06/`

- Licence : **domaine public** (déclaré en tête de chacun des fichiers repris ; le reste de 7-Zip, non repris,
  est sous LGPL).
- Origine : <https://github.com/ip7z/7zip>, étiquette `26.06` (commit `d3296e39e1f1f92c7b41c0c3848e65640428d42d`),
  dossier `C/`, de Igor Pavlov.
- Fichiers repris sans modification : le décodeur d'archives 7z (LZMA, LZMA2, BCJ, BCJ2, Delta).
- Emploi : lecture des archives `.7z` des données externes (`bathycore/util/Archive.h`).

## MCAP C++ 2.2.0 — `mcap-cpp-2.2.0/`

- Licence : **MIT** (`LICENSE`).
- Origine : <https://github.com/foxglove/mcap>, étiquette `releases/cpp/v2.2.0`, dossier `cpp/mcap/include`.
- Fichiers : en-têtes seuls (13 fichiers, ≈ 250 Ko) et `LICENSE`, copiés **sans modification** depuis l'essai
  MCAP du 2026-11-27 (`docs/hydrobridge/HydroBridge_pi-essai-mcap.md`) ; empreintes ci-dessous relevées le
  2026-11-28 sur la copie reprise de HydroBridge_pi.
- Emploi : format du brut d'acquisition (contrat C1, décision D5). Réglages portés par la cible `hb_io`
  (`apps/hydrobridge/CMakeLists.txt`) : `MCAP_PUBLIC=` (vide, aucun symbole exporté), `MCAP_COMPRESSION_NO_LZ4`,
  `MCAP_COMPRESSION_NO_ZSTD` (compression `None`). `MCAP_IMPLEMENTATION` est défini dans un seul fichier :
  `apps/hydrobridge/src/io/McapFile.cpp`. Les fichiers sont ouverts par `HbFileWriter` / `HbFileReader`, jamais
  par `mcap::FileWriter` / `mcap::FileReader`.

## SQLite 3.38.2 — `sqlite-3.38.2/`

- Licence : **domaine public** (déclaré en tête de `sqlite3.c` et `sqlite3.h` ; <https://www.sqlite.org/copyright.html>).
- Origine : <https://www.sqlite.org/2022/sqlite-amalgamation-3380200.zip>
  (SHA-256 `8f766439c9fa1ae24ec1bdb71d7b58f0d9a90027cf03abdddb07b618e0a5332c`).
- Fichiers repris de l'archive, sans modification : `sqlite3.c`, `sqlite3.h` (comparés le 2026-11-29 à l'archive
  officielle : identiques à la copie de PersonalDepth). Le `LICENSE.txt` de cette copie (licence BSD d'un dépôt
  tiers qui republiait l'amalgamation, pas celle de SQLite) n'est pas repris.
- Emploi : base de bathymétrie de BathyView (`BathyDb`), références verticales (`Datum`), traits de côte.
  Réglages : `SQLITE_THREADSAFE=1`, `SQLITE_OMIT_LOAD_EXTENSION`, `SQLITE_OMIT_DEPRECATED`.

## CivetWeb 1.16 — `civetweb-1.16/`

- Licence : **MIT** (`LICENSE.md`, section « Civetweb License » ; les autres licences de ce fichier concernent des
  parties non reprises : Lua, Duktape, SQLite de Lua, TLS…).
- Origine : <https://github.com/civetweb/civetweb>, étiquette `v1.16` (commit `d7ba35bbb649209c66e582d5a0244ba988a15159`),
  archive <https://github.com/civetweb/civetweb/archive/refs/tags/v1.16.tar.gz>
  (SHA-256 `f0e471c1bf4e7804a6cfb41ea9d13e7d623b2bcc7bc1e2a4dd54951a24d60285`).
- Fichiers repris de l'archive, sans modification : `include/civetweb.h`, `src/civetweb.c` et les seuls fichiers
  `src/*.inl` qu'il inclut avec nos réglages (`handle_form`, `match`, `md5`, `response`, `sha1`, `sort`), `LICENSE.md`.
- Emploi : serveur et client WebSocket du contrat C2 (`bathycore/net/WebSocket.h`), plus tard la page web de
  HydroBridge (même port). Cible `bathycore_deps_civetweb` (`libs/CMakeLists.txt`) : `NO_SSL`, `NO_CGI`, `NO_FILES`,
  `NO_FILESYSTEMS` (**aucun fichier ouvert** par CivetWeb : messages d'erreur et journal d'accès remplacés par
  `libs/net/src/civetweb_ext/`, notre code), `NO_CACHING`, `USE_WEBSOCKET`, `CIVETWEB_API=` (vide : aucun symbole
  exporté), avertissements du code tiers seuls coupés.

## Empreintes SHA-256

```
bc24af9ffb777f4842f8556ac752efd5ea212c55d2eccfae58cc2c2a24ea1f03  civetweb-1.16/LICENSE.md
e3a12c0a659b3bc6f75aa67799232ca343572dcb3add8b2475666633fa4afad3  civetweb-1.16/include/civetweb.h
e572a29680c063b6202377131cee65f238fc801692a57ec7797fdad381fde786  civetweb-1.16/src/civetweb.c
bddad9e1e9d0ec227cf3ad3ca6bd44ffacf44bd756f631527d2b5798c4e36fbf  civetweb-1.16/src/handle_form.inl
1f575b361135b13c377fa84b6d5f9b6faf8b6c6416dfec476509d09a7eb743e3  civetweb-1.16/src/match.inl
0b9c95a45d00c4aa74c2ef0de24baad7f9961a95c3d5835a262a31173d0c3916  civetweb-1.16/src/md5.inl
e6455d9739845593e18c3ae756b6791cb051f57fafd40806b65ba56e2ff7b20b  civetweb-1.16/src/response.inl
8955644bf6aa8ffdae8a3ab61d09eac1d8bfe0abd160edf83fbe8e1a357151e8  civetweb-1.16/src/sha1.inl
2a371807ed7e4b6cf078251dd36df4ea3385becafdc4dd0c50d39f5258e59f6e  civetweb-1.16/src/sort.inl
b3f59ce743927000b704d925aa6e31795c572acb43814a7e50ebbcc785bfccf1  lzma-26.06/7z.h
f48b0eab42de8caa9339aac078707f31889efb9a92fb71712f5e4b7738de3b8e  lzma-26.06/7zAlloc.c
b8e7138b05910d60fb70e44464f166ddbbfaa37b4cc02b2032afee39771de71d  lzma-26.06/7zAlloc.h
22549aea84b2055af07f060470551f778e192cdc79c9b589cd59fb063c54261a  lzma-26.06/7zArcIn.c
54ecf8ed84545b20f2fb8519de4de309efcef6434353b03383dea6bd79e9c4c7  lzma-26.06/7zBuf.c
8077b812692353fa662bcb267a38737cdca7660d4b086067afac16dfe5809c3d  lzma-26.06/7zBuf.h
6c826585a824f991488d16fc4fa236ab6abe317b8f853fea77282e31d5160c54  lzma-26.06/7zCrc.c
75ff8362de5ef390c286adfec246f16eceaff6dff1090a80240495c47d88e923  lzma-26.06/7zCrc.h
df23d84d9297358f401e36c0a0a5b004304f72f588f0f1db346a74d30e10036a  lzma-26.06/7zCrcOpt.c
5a2a882095107994f07294947c3ed6da2c32e45227bfab1f7c8df35d63958206  lzma-26.06/7zDec.c
835941df3324d828770bc09749a976bad8449e3733896d51bf102557c9ac0acb  lzma-26.06/7zStream.c
a5d03b8cb65cd3a2a56bde46dd68fb356d2ebacd9d70283e7d4d20b4e0a64713  lzma-26.06/7zTypes.h
996e5dc62a022e05c95142c53729abfdc308b8b006dddbdf78793ff4fb2b8dc6  lzma-26.06/7zWindows.h
52f5c6bbaf512f867fe46a378d79888825a5b4e31abbd4c94f007058a890174e  lzma-26.06/Bcj2.c
e45c841e5d805deeb2ae3f212c8860ce312252efdc55f713f52f837cf8c4452f  lzma-26.06/Bcj2.h
c90cbc0747a406d056daf3d7b2bf05cf88c55529777469db5ca15f754b7c38e8  lzma-26.06/Bra.c
bf4addce6209562a700edf040a8efc5b392bb33d4427b1513b6e3a877d04f431  lzma-26.06/Bra.h
0925d655955bdd2b7b25a01bbb3d2d395e5bac6d572f2cfd273141d1896af0ec  lzma-26.06/Bra86.c
29e249368a098988bee5585a7f0225b9067155e46b8e16d606c5e63e274e9c30  lzma-26.06/BraIA64.c
d5e42be77d26beaa8c81d3e62ef99fc5685736cfc079779fdb9154d05fa8bc4a  lzma-26.06/Compiler.h
1e0f166e34946fc7da05647a85d8edeb64038282915e73eef676cd067d6a7527  lzma-26.06/CpuArch.c
259145c6f4b085f44284014574f39f3f562fc78466746bfb388efe06b4dd59b4  lzma-26.06/CpuArch.h
d5b3fad0896c21b428c9803760e537a30b82ed344faa525d39ca9a4b555a80f2  lzma-26.06/Delta.c
ce359ff7eb4c9d806777e21d0ec0416cf06c1f556242cbbcf565492b47141eeb  lzma-26.06/Delta.h
3d691d30e4a1f4b661d56fc483db702167ff6a91781d143a017c793c1860476f  lzma-26.06/Lzma2Dec.c
a4b97083c3817d3e1e3049f8b1abc0b4ca3e91192606497c02bb5351b57422c7  lzma-26.06/Lzma2Dec.h
4e6ec665a6df01f1722e2b2fc36dc5e3aa7c3890e0f8cb11c6a07c9a01f3309b  lzma-26.06/LzmaDec.c
3aaf07b4ae4173a2d103179455dc7089b5ddbc7fc3db3c0e40964a7499c69266  lzma-26.06/LzmaDec.h
c8903f2e36a771a272d8981e1e9ffed5ba16ca3d2f3dca6d1414d2340a6829d0  lzma-26.06/Precomp.h
9bc3ff572bec5611c5c2508b7d0c18706a1dc4c908ea3bd432237c33056e1f28  lzma-26.06/RotateDefs.h
da11235665c17d4c1634072dae92b8ba1b38d6fdde2ccf19a6bbede33253f58d  mcap-cpp-2.2.0/LICENSE
90be0096e2189dd5b9ca610cd351409e1d0993a458a9a739e110dde5596b3bb4  mcap-cpp-2.2.0/cpp/mcap/include/mcap/crc32.hpp
698c82eb71c7db4a8a31a40e6e4b66785d08372bcbc97ba4b2b5a9a02f378e14  mcap-cpp-2.2.0/cpp/mcap/include/mcap/errors.hpp
334e8a4c8d5a4d02f256d460bbef1f2c71fe944a9f934989dc51ad77eb0d93b4  mcap-cpp-2.2.0/cpp/mcap/include/mcap/internal.hpp
62c17bb11e811b8ef7ca72b3eca5f4014f4e27049125ac065bc60fcc2f605016  mcap-cpp-2.2.0/cpp/mcap/include/mcap/intervaltree.hpp
996cd1457e8ca5fbfcb0a178f765e1ec1f1a8c389a56aa7f0f2d4bc9fc806cc7  mcap-cpp-2.2.0/cpp/mcap/include/mcap/mcap.hpp
d4faab3749c538f7a57f9e84ddaf1036a2ee6d9500fcf553715ed0ca51ce4b1a  mcap-cpp-2.2.0/cpp/mcap/include/mcap/read_job_queue.hpp
e657be312d5804de760a2b9e5fb5be70f942af2736488b58bf46ca0b0a687637  mcap-cpp-2.2.0/cpp/mcap/include/mcap/reader.hpp
5f8f60e6b7b80dd015862bb3e75d290e50efbf7a43872d7117ea0ac5af9191e1  mcap-cpp-2.2.0/cpp/mcap/include/mcap/reader.inl
832070c2c25c083ac9a91d0241359601f8ac047fdffc80169bb2242b43d17a03  mcap-cpp-2.2.0/cpp/mcap/include/mcap/types.hpp
25ab0ee3cf5440f8996ff363097d256065b75c20abfc5a3f510aeaccce4715db  mcap-cpp-2.2.0/cpp/mcap/include/mcap/types.inl
a15790192eea49af509addd30047efa9e6c344554c5b2e4cf52d0ed3881a2a80  mcap-cpp-2.2.0/cpp/mcap/include/mcap/visibility.hpp
dd79ceb86d2749d619ce55c024b6a2e208ebb7c55d2f89061602b80a6b68c420  mcap-cpp-2.2.0/cpp/mcap/include/mcap/writer.hpp
8bf4f1c763815de401745f179f531575b27b5061664ebfa2a1350e3acbd61f5c  mcap-cpp-2.2.0/cpp/mcap/include/mcap/writer.inl
0115478d567121238cf6cc1c0c361926cf07a49d9e4c9e66da97fac6a01646b3  miniz-3.1.2/LICENSE
e2c1aeb66eef9191d8c3feb164db2def2335a61d039bf04ed849f6b042433b30  miniz-3.1.2/miniz.c
b53b62ed122e559b8f679e3cb787a0b0035fe87a58f909da0e44931678f4e85f  miniz-3.1.2/miniz.h
254d5579c10ae6a7425ddd055abbdecc5d7b7e6b473ddf28729cd831f25bbd8d  sqlite-3.38.2/sqlite3.c
61ded34ca2ddf50ad19cf5c55f595db775350be22d09efa5cda359caf2ee93b0  sqlite-3.38.2/sqlite3.h
```

Contrôle (PowerShell) : `Get-ChildItem deps -Recurse -File | Get-FileHash -Algorithm SHA256 | Format-Table Hash, Path` (ou `python tools/check_deps.py`)

## Schémas CSB de l'OHI (csbschema 1.1.2) — `csbschema-1.1.2/`

- Licence : **MIT** (`LICENSE.txt`), CCOM/JHC, université du New Hampshire.
- Origine : <https://github.com/CCOMJHC/csbschema>, publication 1.1.2, dossier `csbschema/data` (schémas) ; téléchargés le
  2026-12-23 de la branche `main`.
- Fichiers repris **sans modification** : schémas JSON 3.1.0, révision 2024-04, du GeoJSON et des métadonnées du CSV.
- Emploi : relecture des exports CSB par `tools/check_data_exports.py` (essais) ; rien n'en est compilé ni livré.

```
0ff7303eb74d98b7679c03cef3c6e04e7d87b92c3fe5071a1f33bc437dba02ba  csbschema-1.1.2/CSB-schema-3_1_0-2024-04.json
4fd7834936c9f6bbc1b58410fdadd471d334c6eda1632352ef73e093965408d3  csbschema-1.1.2/LICENSE.txt
283ec742f4370b86b6cb60bef8cf84c3bdcdab927b6611992dd646bdc3b68370  csbschema-1.1.2/XYZ-CSB-schema-3_1_0-2024-04.json
```
