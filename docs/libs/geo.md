# `libs/geo` — géographie commune : tuiles Web Mercator, GeoTIFF

Bibliothèque `bathycore::geo` (cible `bathycore_geo`, dépend de `bathycore::util`, sans wxWidgets, symboles
cachés). Créée le 2026-12-07 par la tâche T14d ([`../hydrobridge/taches/T14-v2-sonar.md`](../hydrobridge/taches/T14-v2-sonar.md)).

## Contenu

| En-tête | Fonctions | Ce qu'elles font |
|---|---|---|
| `bathycore/geo/WebMerc.h` | `kTileSize`, `kDbMinLevel`, `kDbMaxLevel`, `LonLatToPixel`, `PixelToLonLat`, `PixelGroundSize`, `LevelForResolution`, `TileBounds` | tuiles Web Mercator (EPSG:3857, 256 × 256) des bases d'imagerie et de sondes ; **reprises telles quelles** de `core/WebMerc` de BathyView, qui les prend maintenant ici (`core/WebMerc.h` : déclarations `using`, rien ne change pour le reste du plugin) |
| `bathycore/geo/GeoTiffWriter.h` | `GeoRaster8`, `WriteGeoTiff8`, `EncodeGeoTiff8` | **GeoTIFF 8 bits** : une bande, niveaux 0 à 255, emprise en degrés WGS84 |

## GeoTIFF écrit

- TIFF classique, **petit-boutien**, écrit octet par octet (ordre explicite), sans compression ; bandes de 64 Kio
  au plus ; entrées de l'IFD dans l'ordre croissant, valeurs longues avant l'IFD ; refus au-delà de 4 Gio
  (TIFF classique).
- Géoréférencement : `ModelPixelScale` (33550 : `dLon`, `dLat`), `ModelTiepoint` (33922 : coin nord-ouest du pixel
  (0, 0)), `GeoKeyDirectory` (34735 : `GTModelTypeGeoKey` = 2 géographique, `GTRasterTypeGeoKey` = 1 pixel =
  surface, `GeographicTypeGeoKey` = 4326, unité angulaire 9102 degré) ; valeur sans donnée : `GDAL_NODATA`
  (42113, texte `"0"`) si `hasNoData`.
- Fichier ouvert par `libs/util` (`WriteFileReplace` : fichier temporaire puis renommage ; chemins UTF-8).
- Messages en français, traduits par `util::Tr` (tables de HydroBridge, lues par `tools/check_lang.py`).

Le lecteur GeoTIFF de BathyView (`core/GeoTiff`) relit ces fichiers : emprise, taille et valeurs vérifiées par
`tests/bathyview/test_core.cpp` (mosaïque de sonar latéral synthétique, chemin accentué).

## Essais

`tests/libs/test_geo.cpp` (essai CTest `geo`) : `WebMerc` comparé à des valeurs de référence calculées à part
(Python, 17 chiffres) et `TileBounds` ; GeoTIFF relu par un lecteur minimal de l'essai (entête, chaque étiquette,
bandes, pixels, géoréférencement, GeoKeys, valeur sans donnée), chemin UTF-8 accentué, remplacement d'un fichier
existant, refus (image vide, taille incohérente, géoréférencement invalide).

## Suite

La triangulation de BathyView (`Triangulate`, delaunator) et `EstimateTrackOffset` viendront ici quand HydroBridge
en aura besoin (voir [`sonar.md`](sonar.md)).
