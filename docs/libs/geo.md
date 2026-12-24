# `libs/geo` — géographie commune : tuiles Web Mercator, GeoTIFF, découpage d'une image

Bibliothèque `bathycore::geo` (cible `bathycore_geo`, dépend de `bathycore::util`, sans wxWidgets, symboles
cachés). Créée le 2026-12-07 par la tâche T14d ([`../hydrobridge/taches/T14-v2-sonar.md`](../hydrobridge/taches/T14-v2-sonar.md)).

## Contenu

| En-tête | Fonctions | Ce qu'elles font |
|---|---|---|
| `bathycore/geo/WebMerc.h` | `kTileSize`, `kDbMinLevel`, `kDbMaxLevel`, `LonLatToPixel`, `PixelToLonLat`, `PixelGroundSize`, `LevelForResolution`, `TileBounds` | tuiles Web Mercator (EPSG:3857, 256 × 256) des bases d'imagerie et de sondes ; **reprises telles quelles** de `core/WebMerc` de BathyView, qui les prend maintenant ici (`core/WebMerc.h` : déclarations `using`, rien ne change pour le reste du plugin) |
| `bathycore/geo/GeoTiffWriter.h` | `GeoRaster8`, `WriteGeoTiff8`, `EncodeGeoTiff8` | **GeoTIFF 8 bits** : une bande, niveaux 0 à 255, emprise en degrés WGS84 |
| `bathycore/geo/GeoTiffReader.h` | `DecodeGeoTiff8`, `ReadGeoTiff8` | relecture **stricte** des GeoTIFF écrits par `EncodeGeoTiff8` (T14e : HydroBridge relit la mosaïque de `sonar --mosaique`) ; tout autre fichier est refusé (le lecteur général reste celui de BathyView) |
| `bathycore/geo/RasterTiles.h` | `kPointQuantumDeg`, `GroundOf`, `GeographicSteps`, `ImageryResolution`, `TileRaster8`, `RasterDataBounds`, `StretchRowCount`, `StretchRow`, `StretchColumnStep`, `Stretch2to98`, `RasterStretch` | **découpage d'une image en tuiles** Web Mercator du niveau natif (messages `tiles`, contrat C2 § 4.3) et géométrie de l'import d'imagerie de BathyView (T14e) |

## GeoTIFF écrit

- TIFF classique, **petit-boutien**, écrit octet par octet (ordre explicite), sans compression ; bandes de 64 Kio
  au plus ; entrées de l'IFD dans l'ordre croissant, valeurs longues avant l'IFD ; refus au-delà de 4 Gio
  (TIFF classique).
- Géoréférencement : `ModelPixelScale` (33550 : `dLon`, `dLat`), `ModelTiepoint` (33922 : coin nord-ouest du pixel
  (0, 0)), `GeoKeyDirectory` (34735 : `GTModelTypeGeoKey` = 2 géographique, `GTRasterTypeGeoKey` = 1 pixel =
  surface, `GeographicTypeGeoKey` = 4326, unité angulaire 9102 degré) ; valeur sans donnée : `GDAL_NODATA`
  (42113, texte `"0"`) si `hasNoData` ; `ImageDescription` (270) si `description` n'est pas vide (T19i).
- Fichier ouvert par `libs/util` (`WriteFileReplace` : fichier temporaire puis renommage ; chemins UTF-8).
- Messages en français, traduits par `util::Tr` (tables de HydroBridge, lues par `tools/check_lang.py`).

## Relecture

TIFF classique petit-boutien, une image, 8 bits non signés, une bande, sans compression, bandes de lignes
contiguës ; `ModelPixelScale`, `ModelTiepoint` au pixel (0, 0), GeoKeys géographiques (2), pixel = surface (1),
WGS84 (4326), degrés (9102) ; `GDAL_NODATA` facultatif. Positions et tailles contrôlées avant toute lecture ;
fichier ouvert par `libs/util`.

## Découpage en tuiles (T14e)

Une seule implémentation pour HydroBridge (tuiles envoyées) et BathyView (import d'imagerie) : les tuiles reçues
donnent exactement l'imagerie que donnerait l'import du GeoTIFF de la même mosaïque (essai `bathyview_core`).
- **Niveau natif** (`GroundOf`) : latitude du milieu de l'image (`latNorth − ½ hauteur × dLat`), pas au sol
  (`dLon × 111 320 × cos φ`, `dLat × 110 574`), résolution = plus petit pas, au moins la moitié du plus grand,
  niveau = `LevelForResolution` ; BathyView (`core/Imagery` `AnalyzeImagery`) prend ces fonctions ici.
- **Répartition** (`TileRaster8`) : chaque pixel rempli (1 à 255, et différent de la valeur sans donnée) est un point
  au centre du pixel, position arrondie au 1e-7° (`kPointQuantumDeg`, égal à `pd::PointCloud::kQ` : vérifié à la
  compilation dans BathyView), rangé dans le pixel Web Mercator qui le contient (`floor` de `LonLatToPixel`) ; deux
  points dans un même pixel : le plus faible. Calcul séparable (colonne → x, ligne → y). Tuiles triées par rangée
  puis colonne. Les trous entre deux nœuds de la grille ne sont pas comblés ici : la base de BathyView les comble, à
  l'import comme à la réception.
- **Emprise** (`RasterDataBounds`) : centres arrondis des pixels remplis extrêmes (celle des points d'un import).
- **Étirement** 2 % – 98 % (`RasterStretch`) : au plus 400 lignes lues, régulièrement espacées, colonnes au pas de
  `largeur × lignes / 1 500 000` ; mêmes fonctions que l'analyse d'imagerie de BathyView.

Le lecteur GeoTIFF de BathyView (`core/GeoTiff`) relit ces fichiers : emprise, taille et valeurs vérifiées par
`tests/bathyview/test_core.cpp` (mosaïque de sonar latéral synthétique, chemin accentué).

## Essais

`tests/libs/test_geo.cpp` (essai CTest `geo`) : `WebMerc` comparé à des valeurs de référence calculées à part
(Python, 17 chiffres) et `TileBounds` ; GeoTIFF relu par un lecteur minimal de l'essai (entête, chaque étiquette,
bandes, pixels, géoréférencement, GeoKeys, valeur sans donnée), chemin UTF-8 accentué, remplacement d'un fichier
existant, refus (image vide, taille incohérente, géoréférencement invalide) ; relecture par `ReadGeoTiff8` (image
identique, refus d'un fichier tronqué, compressé ou d'un autre ordre d'octets) ; `TileRaster8` comparé pixel par pixel à
un calcul point par point, `RasterDataBounds`, `Stretch2to98`, image vide.

## Suite

La triangulation de BathyView (`Triangulate`, delaunator) et `EstimateTrackOffset` viendront ici quand HydroBridge
en aura besoin (voir [`sonar.md`](sonar.md)).
