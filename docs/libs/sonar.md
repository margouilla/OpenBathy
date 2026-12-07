# `libs/sonar` — journaux d'écran Lowrance / Simrad / B&G

Bibliothèque `bathycore::sonar` (cible `bathycore_sonar`, dépend de `bathycore::util` et, depuis T14d, de
`bathycore::geo` pour l'image de la mosaïque). Créée le 2026-12-07 par la
tâche T14a ([`../hydrobridge/taches/T14-v2-sonar.md`](../hydrobridge/taches/T14-v2-sonar.md)) : le code sonar de
BathyView (venu de PersonalDepth) repris **à l'identique**, pour servir aussi à HydroBridge en V2 (conception de
HydroBridge v0.3, § 7.2 à § 7.4).

## Contenu (T14a, T14b, T14c, T14d)

| En-tête | Fonctions | Ce qu'elles font |
|---|---|---|
| `bathycore/sonar/SonarLog.h` | `SonarLog`, `SonarFrame`, `LogEnd`, `ChanCode`, `FreqKHzOfCode` | **lecteur unique** des `.sl2` / `.sl3` (T14b) : trame par trame (`Next`, `Samples`), index de toutes les trames, par voie et par heure (`BuildIndex`, `ChannelFrames`, `Nearest`), raison de la fin de lecture ; tous les champs connus de chaque trame |
| `bathycore/sonar/LogDepths.h` | `ReadSonarLogSamples`, `TrackSample`, `TrackInfo` | profondeur sous le transducteur de chaque ping (pieds → m), position et heure ; une seule voie gardée (primaire, sinon DownScan, sinon secondaire) ; pings d'une même position GPS réduits à leur médiane |
| `bathycore/sonar/SideScan.h` | `IsSonarLogFile`, `BuildSideScanMosaic`, `SideScanMosaic`, `SideScanOptions`, `SideScanInfo` | mosaïque de la voie 5 (latéral) : hauteur au-dessus du fond lue sur l'image, correction de portée oblique, position GPS interpolée, route lissée, cap tiré de la route, rayures, parasites, égalisation glissante ±150 pings, empreinte de chaque échantillon, étirement 2–98 % |
| | `EstimateSideScanOffset` | décalage sonde / antenne (avant, tribord) par corrélation de l'imagerie de lignes de sens opposés |
| `bathycore/sonar/TimeAlign.h` | `ReadLogPings`, `AlignLogTime`, `TimeAlignResult`, `TimeAlignOptions` | **recalage de l'heure d'un journal** sur l'heure GNSS d'une navigation de référence (T14c) : décalage, dérive, qualité, essais et avertissements ; voir ci-dessous |
| `bathycore/sonar/Navigation.h` | `PingNavigation`, `NavState`, `LogNavigation`, `TrackNavigation`, `TrackPoint`, `LeverArmNE` | **navigation des pings** (T14d) : position, cap, roulis, tangage à l'heure d'un ping ; navigation du journal ou piste donnée (HydroBridge) ; bras de levier tourné ; voir ci-dessous |
| `bathycore/sonar/SideScan.h` | `MosaicToRaster`, `SideScanPingTrack` | image 8 bits de la mosaïque pour un GeoTIFF (`libs/geo`) ; position du transducteur de chaque ping (`keepTrack`) |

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

## `TimeAlign` : heure du journal → heure GNSS (T14c)

L'écran date ses trames avec sa propre montre : **heure GNSS = heure du journal + décalage + dérive × (heure du
journal − origine)**, origine = premier ping. La date d'un journal est **tronquée à la seconde** (date de la 1re
trame + heure relative en ms depuis le premier ping) : même un écran à l'heure peut paraître décalé de 0 à 1 s.

- **Entrées** : pings du journal (`ReadLogPings` : une voie, primaire sinon DownScan sinon secondaire ; heure,
  profondeur sous le transducteur, position) ; navigation de référence (heure GNSS, latitude, longitude : la piste
  de HydroBridge) ; séries de profondeurs de référence (une par sondeur, une constante près).
- **Méthodes**, essayées toutes et choisies dans cet ordre : *profondeurs* (meilleure série retenue), *route*
  (positions du journal), *heure du journal* (sans mesure fine, si les positions du journal sont à moins de
  `logTimeCheckM` de la navigation), sinon *repli* sur la navigation du journal. `forced` impose le décalage.
- **Calcul** : recherche grossière (moyenne tronquée à 80 % des écarts, ± `searchS`, toute la session si la date
  est inconnue), puis par fenêtres de `windowS` : Gauss-Newton sur la pente lissée (± 1 s) de la référence,
  écart-type de fenêtre = σ des résidus / √(Σ pente²) ; droite pondérée sur les fenêtres (fenêtres à plus de 5
  écarts-types écartées, au plus 20 %) ; **dérive gardée si elle dépasse 3 écarts-types**, sinon décalage constant.
- **Qualité** : `u95S`, incertitude à 95 % de l'heure recalée aux deux bouts du journal ; `scatterS`, écart des
  fenêtres à la droite. Méthode retenue si `u95S` ≤ 0,2 s et, à partir de 3 fenêtres, `scatterS` ≤ 0,1 s
  (A-VALIDER Q47) : un sondeur placé ailleurs que le transducteur de l'écran donne des fenêtres qui changent de
  signe d'une ligne à l'autre et est écarté (« fenêtres en désaccord »).
- **Avertissements** (`AlignNote`) : repli et sa raison ; heure du journal gardée sans mesure fine ; décalage
  imposé loin de la mesure ; profondeurs et route en désaccord (GPS de l'écran en retard ou loin de l'antenne) ;
  date du journal inconnue.

Résultats sur HydroSim (essai `hydrobridge_sonar`, 240 s à 6 nœuds, set `essai_sl2.json`) : profondeurs de l'écran
qui les envoie en NMEA 2000, ± 0,04 s (95 %), heure vraie retrouvée à 0,02 s (0,03 s sur une copie décalée de
−12,345 s et dérivant de 100 ppm, dérive non mesurable sur 4 min) ; route (écran qui ne les envoie pas),
± 0,004 s, heure vraie à 0,0002 s (0,0024 s sur une copie décalée de +3,21 s et dérivant de −300 ppm, dérive
retrouvée à 15 ppm près). Sur une heure (essai `sonar`, synthétique), la dérive par les profondeurs est retrouvée
à 11 ppm près.

## `Navigation` : où est le transducteur à l'heure d'un ping (T14d)

`BuildSideScanMosaic` place chaque ping par une **navigation** (`SideScanOptions::nav`) :

- **aucune** ou **`LogNavigation`** : navigation du journal, comme avant T14d (positions GPS de l'écran arrondies
  au mètre, route lissée, cap tiré de la route, décalage antenne / sonde donné ou estimé sur les lignes de sens
  opposés) ; résultats identiques bit pour bit (empreintes T14a) ;
- **`TrackNavigation`** : piste donnée (`TrackPoint` : heure GNSS, position du point de position, cap, roulis,
  tangage ; non finis = inconnus), heure du ping ramenée à l'heure GNSS par le `TimeAlignResult` du recalage ;
  interpolation linéaire (cap par le plus court chemin), jamais d'extrapolation ni de saut d'un trou de plus de
  1 s : ping écarté (`navMissing`). Le transducteur est placé au point de la piste plus le **bras de levier**
  (`SideScanOptions::lever`, avant / tribord / bas, m) tourné par `LeverArmNE` : R = Rz(cap)·Ry(tangage)·Rx(roulis)
  (contrat C2 § 1), roulis positif tribord en bas, comme HydroSim (vérifié sur sa vérité : 7,6 mm). Cap : celui de
  la piste (compas) ; inconnu : cap tiré de la route (`headingFromTrack`) ; assiette inconnue : nulle
  (`attitudeMissing`). Le décalage du journal (`offsetFwd`, `offsetStbd`) n'est pas appliqué : le bras de levier
  le remplace (l'estimation sur les lignes de sens opposés reste possible par `autoOffset`).

Le reste (hauteur lue sur l'image, distance au sol sur fond plat, égalisation, étirement) est le même code pour les
deux navigations. `placePing` limite les pings placés (heure du journal) sans changer le calcul des autres
(hauteur, route, décalage) ; `keepTrack` rend la position du transducteur de chaque ping (`SideScanInfo::track`).

`MosaicToRaster` : la mosaïque est une grille régulière en longitude / latitude autour de (`lon0`, `lat0`) (pas
`pixel / kDegM` en latitude, `pixel / (kDegM · cos lat0)` en longitude) ; l'image en reprend les pixels un pour un,
sur l'emprise des pixels remplis, niveaux 1 à 255 par l'étirement de la mosaïque (`lo`, `hi`), 0 = sans donnée.

## Ce qui reste dans BathyView (et pourquoi)

| Fonction | Raison |
|---|---|
| `ImportSideScan` | versement dans la base d'imagerie `.pdi` : BathyView est le seul écrivain de la base (contrat C2 § 4 bis) ; s'appuie sur `BathyDb`, `PointCloud`, `Datum` |
| `EstimateTrackOffset` | décalage sonde / antenne sur les profondeurs : s'appuie sur la triangulation de BathyView (`Triangulate`, delaunator) et sert à toute trace (GPX compris) ; à déplacer avec la triangulation (dans `libs/geo`, créée par T14d) quand HydroBridge en aura besoin |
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
  (voies, tailles des échantillons, heures croissantes) ;
- `TimeAlign` (T14c), scène synthétique (allers-retours, fond en pente et ondulé, bruit d'un générateur fixe) :
  profondeurs sur une heure (décalage +4,5 s, dérive 40 ppm), route (−2 s, −20 ppm), date du journal inconnue,
  navire immobile (heure du journal gardée, avertissement), repli (journal deux jours plus tard), décalage imposé
  et son avertissement, absence de données. Essai de la commande avec HydroSim : `tests/hydrobridge/test_sonar_cmd.cpp` ;
- navigation (T14d) : `LeverArmNE` (cap, roulis, tangage, assiette inconnue) ; `TrackNavigation` (tri, interpolation,
  cap à travers le nord, trou, pas d'extrapolation, décalage d'heure) ; allers-retours synthétiques avec la piste
  exacte de l'antenne et le bras de levier : transducteur de chaque ping à moins de 1 cm, écart au fond vrai 4,9
  contre 15,3 avec la navigation du journal ; navigation du journal donnée explicitement = chemin d'avant T14d ;
  piste partielle (pings écartés) et vide (refus) ; `MosaicToRaster` (pas, emprise, niveaux, chaque pixel à sa
  place). Essai de la commande avec HydroSim : `tests/hydrobridge/test_sonar_mosaic.cpp`.

`tools/sonarlog_check.py` (essai CTest `sonar_sllib`) : `test_sonar --dump` écrit chaque trame lue par `SonarLog` ;
l'outil compare chaque champ à **sllib** (lecteur Python de `hydrosim sonarlog`) sur les journaux de
`tests/libs/data/sonar/` et sur des journaux écrits par les encodeurs de HydroSim (`.sl2` profils HDS et Elite,
`.sl3`, copies coupées ; HydroSim importé, jamais modifié). Essai inscrit seulement si le Python de HydroSim est
trouvé : variable CMake `OPENBATHY_HYDROSIM`, sinon dossier `HydroSim` voisin du dépôt ; absent de la CI.

## Suite (V2)

Plan et découpage : tâche T14, section « Plan ». En bref : lecteur unique `SonarLog` ping par ping (T14b, fait),
recalage journal ↔ navigation (T14c, fait), mosaïque avec la navigation de HydroBridge (T14d, fait), tuiles `tiles` vers
BathyView (T14e), attributs de fond `bi`, `e1`, `e2` (T14f), échogramme (T14g).
