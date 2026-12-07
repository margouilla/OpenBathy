# `libs/sonar` — journaux d'écran Lowrance / Simrad / B&G

Bibliothèque `bathycore::sonar` (cible `bathycore_sonar`, dépend de `bathycore::util`). Créée le 2026-12-07 par la
tâche T14a ([`../hydrobridge/taches/T14-v2-sonar.md`](../hydrobridge/taches/T14-v2-sonar.md)) : le code sonar de
BathyView (venu de PersonalDepth) repris **à l'identique**, pour servir aussi à HydroBridge en V2 (conception de
HydroBridge v0.3, § 7.2 à § 7.4).

## Contenu (T14a)

| En-tête | Fonctions | Ce qu'elles font |
|---|---|---|
| `bathycore/sonar/LogDepths.h` | `ReadSonarLogSamples`, `TrackSample`, `TrackInfo` | profondeur sous le transducteur de chaque ping (pieds → m), position et heure ; une seule voie gardée (primaire, sinon DownScan, sinon secondaire) ; pings d'une même position GPS réduits à leur médiane |
| `bathycore/sonar/SideScan.h` | `IsSonarLogFile`, `BuildSideScanMosaic`, `SideScanMosaic`, `SideScanOptions`, `SideScanInfo` | mosaïque de la voie 5 (latéral) : hauteur au-dessus du fond lue sur l'image, correction de portée oblique, position GPS interpolée, route lissée, cap tiré de la route, rayures, parasites, égalisation glissante ±150 pings, empreinte de chaque échantillon, étirement 2–98 % |
| | `EstimateSideScanOffset` | décalage sonde / antenne (avant, tribord) par corrélation de l'imagerie de lignes de sens opposés |

Formats lus : `.sl2` et `.sl3` (champs des trames décrits en tête de `LogDepths.cpp` et `SideScan.cpp`) ; le
reste des voies et des champs sera lu par le lecteur unique `SonarLog` (T14b).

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
- messages traduits par la fonction de traduction donnée.

## Suite (V2)

Plan et découpage : tâche T14, section « Plan ». En bref : lecteur unique `SonarLog` ping par ping (T14b),
recalage journal ↔ navigation (T14c), mosaïque avec la navigation de HydroBridge (T14d), tuiles `tiles` vers
BathyView (T14e), attributs de fond `bi`, `e1`, `e2` (T14f), échogramme (T14g).
