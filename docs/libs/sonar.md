# `libs/sonar` — journaux d'écran Lowrance / Simrad / B&G

Bibliothèque `bathycore::sonar` (cible `bathycore_sonar`, dépend de `bathycore::util`). Créée le 2026-12-07 par la
tâche T14a ([`../hydrobridge/taches/T14-v2-sonar.md`](../hydrobridge/taches/T14-v2-sonar.md)) : le code sonar de
BathyView (venu de PersonalDepth) repris **à l'identique**, pour servir aussi à HydroBridge en V2 (conception de
HydroBridge v0.3, § 7.2 à § 7.4).

## Contenu (T14a, T14b)

| En-tête | Fonctions | Ce qu'elles font |
|---|---|---|
| `bathycore/sonar/SonarLog.h` | `SonarLog`, `SonarFrame`, `LogEnd`, `ChanCode`, `FreqKHzOfCode` | **lecteur unique** des `.sl2` / `.sl3` (T14b) : trame par trame (`Next`, `Samples`), index de toutes les trames, par voie et par heure (`BuildIndex`, `ChannelFrames`, `Nearest`), raison de la fin de lecture ; tous les champs connus de chaque trame |
| `bathycore/sonar/LogDepths.h` | `ReadSonarLogSamples`, `TrackSample`, `TrackInfo` | profondeur sous le transducteur de chaque ping (pieds → m), position et heure ; une seule voie gardée (primaire, sinon DownScan, sinon secondaire) ; pings d'une même position GPS réduits à leur médiane |
| `bathycore/sonar/SideScan.h` | `IsSonarLogFile`, `BuildSideScanMosaic`, `SideScanMosaic`, `SideScanOptions`, `SideScanInfo` | mosaïque de la voie 5 (latéral) : hauteur au-dessus du fond lue sur l'image, correction de portée oblique, position GPS interpolée, route lissée, cap tiré de la route, rayures, parasites, égalisation glissante ±150 pings, empreinte de chaque échantillon, étirement 2–98 % |
| | `EstimateSideScanOffset` | décalage sonde / antenne (avant, tribord) par corrélation de l'imagerie de lignes de sens opposés |

Formats lus : `.sl2` et `.sl3`, par `SonarLog` seulement (`LogDepths` et `SideScan` s'appuient dessus depuis T14b).

## `SonarLog` : champs d'une trame

Positions dans l'entête de trame, petit-boutiennes (sllib 0.2.3, doc memotech « Navico SLG Format », encodeurs de
HydroSim) ; table complète en tête de `SonarLog.h`.

| Champ (`SonarFrame`) | SL2 | SL3 | Unité, remarque |
|---|---|---|---|
| `pos`, `size` | 0, 28 | 0, 8 | position (contrôlée), taille de la trame |
| `channel` → `chan` | 32 | 12 | voie du journal → code C2 (0 à 5 gardés, autres → 255) |
| `samples`, `dataPos` | 34 | 44 | taille des échantillons ; ils occupent la **fin** de la trame (entête SL3 variable : 168 ou 128 octets) |
| `index` | 36 | 16 | n° de trame dans la voie |
| `upperFt`, `lowerFt` | 40, 44 | 20, 24 | pieds ; latéral combiné : −portée, +portée (sllib inverse les noms en SL3) |
| `freqCode` | 53 (u8) | 52 (u32) | code Lowrance : 0 = 200, 1 = 50, 2 = 83, 3 = 455, 4 = 800, 5 = 38, 6 = 28 kHz ; 7 à 10 : bandes CHIRP (130–210, 90–150, 40–60, 25–45 kHz, `FreqKHz` donne le milieu) ; SL2 : +53 des fichiers réels (sllib lit +50, faux pour HDS) ; SL3 : position de sllib, non confirmée sur un fichier réel |
| `date` | 60 | 40 | secondes UTC ; `StartDate` = date de la 1re trame |
| `depthFt` | 64 | 48 | pieds sous le transducteur ; 0 = fond non trouvé (`DepthM` : NaN) |
| `keelFt` | 68 | — | pieds (0 en SL3) |
| `gpsSpeedKn`, `tempC` | 100, 104 | 84, 88 | nœuds, °C |
| `east`, `north` | 108, 112 | 92, 96 | Mercator sphérique Lowrance (rayon polaire WGS84) ; `Lon`, `Lat` en degrés |
| `waterSpeedKn`, `cogRad`, `altitudeFt`, `headingRad` | 116 à 128 | 100 à 112 | nœuds, radians, pieds, radians (cap 0 sans compas) |
| `flags` | 132 | 116 | `kFlagPosition`, `kFlagHeading`… |
| `timeMs` | 140 | 124 | ms depuis l'ouverture du journal ; `UtcUs` = `StartDate` + `timeMs` (comme l'import de BathyView) |

Valeurs brutes dans leurs unités d'origine (les traitements repris de BathyView calculent exactement comme avant),
méthodes en SI (`DepthM`, `UpperM`, `LowerM`, `GpsSpeedMs`…).

Fin de lecture (`End`) : `kEnd` (fin du fichier entre deux trames), `kTruncated` (fin au milieu d'une trame : si
l'entête est entier, la trame est rendue avec `truncated = true`, sans échantillons), `kBadOffset` (position de
trame inattendue), `kBadSize` (taille plus petite que l'entête), `kReadError`, `kCancelled`. La lecture s'arrête
à la première trame abîmée (pas de recherche de la suivante, contrairement à sllib en mode non strict).
`ReadSonarLogSamples` compte encore la dernière trame coupée (comme avant) ; `BuildSideScanMosaic` et `BuildIndex`
l'écartent.

Règles : fichiers ouverts par `util::OpenUtf8` (chemins UTF-8, positions 64 bits), lecture séquentielle par blocs
de 8 Mio, champs lus octet par octet en petit-boutien ; messages en français traduits par `util::Tr` (BathyView
donne `pd::tr` à `util::SetTranslator` : ses tables anglaise et russe traduisent ces messages, contrôlé par
`bathyview_core`) ; symboles cachés.

## Ce qui reste dans BathyView (et pourquoi)

| Fonction | Raison |
|---|---|
| `ImportSideScan` | versement dans la base d'imagerie `.pdi` : BathyView est le seul écrivain de la base (contrat C2 § 4 bis) ; s'appuie sur `BathyDb`, `PointCloud`, `Datum` |
| `EstimateTrackOffset` | décalage sonde / antenne sur les profondeurs : s'appuie sur la triangulation de BathyView (`Triangulate`, delaunator) et sert à toute trace (GPX compris) ; à déplacer avec la triangulation (future `libs/geo`) quand HydroBridge en aura besoin |
| `ReadGpxSamples`, `LoadTrack`, `IsTrackFile` | traces GPX et nuage de points de l'import (`PointCloud`, `LoadOptions`, hauteurs d'eau) |

BathyView garde ses noms (`pd::BuildSideScanMosaic`, `pd::TrackSample`…) par des déclarations `using` dans
`core/SideScan.h` et `core/Tracks.h` : rien ne change pour le reste du plugin.

## Essais

`tests/libs/test_sonar.cpp` (essai CTest `sonar`) :
- essais sonar repris de BathyView (mosaïque d'un journal SL3 synthétique, cible, portée utile, parasites ;
  décalage estimé sur des allers-retours ; profondeurs d'un SL2) ; journaux synthétiques dans
  `tests/libs/sonar_synth.h`, communs avec `tests/bathyview/test_core.cpp` (qui garde le versement dans la base) ;
- **non-régression du déplacement** : empreintes SHA-256 de la mosaïque (sommes et poids de chaque pixel), du
  résumé, des décalages et des sondes, relevées avec le code de BathyView avant le déplacement et comparées
  exactement. Deux familles d'arrondis : MSVC x86, GCC et Clang x86_64 (Linux) d'une part, MSVC x64 d'autre
  part ; les autres plateformes (i686 à virgule flottante x87, ARM, macOS) affichent leurs empreintes sans les
  comparer, les contrôles de fond restant obligatoires ;
- journaux HydroSim **simulés** (`tests/libs/data/sonar/`) : trames et pings comme `hydrosim sonarlog` ;
- messages traduits par la fonction de traduction donnée ;
- `SonarLog` (T14b) : chaque champ d'un SL3 latéral synthétique, ping par ping puis par l'index, accès par heure ;
  SL2 (dates, voies, fond non trouvé, fréquence) ; trame coupée dans ses échantillons ou dans son entête, taille
  ou position de trame fausse ; SL3 version 2 avec voie inconnue (9 → 255) à entête court ; journaux HydroSim
  (voies, tailles des échantillons, heures croissantes).

`tools/sonarlog_check.py` (essai CTest `sonar_sllib`) : `test_sonar --dump` écrit chaque trame lue par `SonarLog` ;
l'outil compare chaque champ à **sllib** (lecteur Python de `hydrosim sonarlog`) sur les journaux de
`tests/libs/data/sonar/` et sur des journaux écrits par les encodeurs de HydroSim (`.sl2` profils HDS et Elite,
`.sl3`, copies coupées ; HydroSim importé, jamais modifié). Essai inscrit seulement si le Python de HydroSim est
trouvé : variable CMake `OPENBATHY_HYDROSIM`, sinon dossier `HydroSim` voisin du dépôt ; absent de la CI.

## Suite (V2)

Plan et découpage : tâche T14, section « Plan ». En bref : lecteur unique `SonarLog` ping par ping (T14b, fait),
recalage journal ↔ navigation (T14c), mosaïque avec la navigation de HydroBridge (T14d), tuiles `tiles` vers
BathyView (T14e), attributs de fond `bi`, `e1`, `e2` (T14f), échogramme (T14g).
