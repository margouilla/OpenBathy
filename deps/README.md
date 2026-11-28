# Code tiers de bathycore (`deps/`)

Règles (architecture générale v0.13, § 8.1 « code tiers », décision D13) : licence compatible GPL v2+, aucune
dépendance, **copie sans modification**, licence, version, origine et empreinte SHA-256 de chaque fichier notées
ici. Une mise à jour s'annonce dans la discussion « OpenCPN/Général » ; le dossier porte la version.

Compilé en cibles à part (`bathycore_deps_miniz`, `bathycore_deps_lzma`) : avertissements du code tiers seuls
désactivés, **aucun symbole visible** (`-fvisibility=hidden`), pas de noms compatibles zlib
(`MINIZ_NO_ZLIB_COMPATIBLE_NAMES`), aucune ouverture de fichier par le code tiers (`MINIZ_NO_STDIO` ; les
archives 7z sont lues par un flux `ISeekInStream` posé sur `bathycore::util` `FileOpen`). Seule la partie
`util` en dépend.

Avis à reprendre dans les paquets des plugins qui incluent `bathycore::util` : `miniz-3.1.2/LICENSE` (MIT). Le
SDK LZMA est dans le domaine public (aucun avis exigé ; on le mentionne quand même).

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

## Empreintes SHA-256

```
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
0115478d567121238cf6cc1c0c361926cf07a49d9e4c9e66da97fac6a01646b3  miniz-3.1.2/LICENSE
e2c1aeb66eef9191d8c3feb164db2def2335a61d039bf04ed849f6b042433b30  miniz-3.1.2/miniz.c
b53b62ed122e559b8f679e3cb787a0b0035fe87a58f909da0e44931678f4e85f  miniz-3.1.2/miniz.h
```

Contrôle (PowerShell) : `Get-FileHash -Algorithm SHA256 deps\*\* | Format-Table Hash, Path`
