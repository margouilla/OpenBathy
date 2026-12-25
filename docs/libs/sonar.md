# `libs/sonar` — journaux d'écran Lowrance / Simrad / B&G, Humminbird, Garmin ; journaux XTF et EdgeTech JSF

Bibliothèque `bathycore::sonar` (cible `bathycore_sonar`, dépend de `bathycore::util` et, depuis T14d, de
`bathycore::geo` pour l'image de la mosaïque). Créée le 2026-12-07 par la
tâche T14a ([`../hydrobridge/taches/T14-v2-sonar.md`](../hydrobridge/taches/T14-v2-sonar.md)) : le code sonar de
BathyView (venu de PersonalDepth) repris **à l'identique**, pour servir aussi à HydroBridge en V2 (conception de
HydroBridge v0.3, § 7.2 à § 7.4).

## Contenu (T14a à T14d, T14f, T14g, T19a à T19g)

| En-tête | Fonctions | Ce qu'elles font |
|---|---|---|
| `bathycore/sonar/SonarLog.h` | `SonarLog`, `SonarFrame`, `LogEnd`, `ChanCode`, `FreqKHzOfCode`, `PositionLon`, `PositionLat`, `IsHumminbirdDat`, `SonarLogFiles`, `SonarLogSha256`, `SonarLogSize` | **lecteur unique** des `.sl2` / `.sl3` (T14b), des journaux Humminbird `.DAT` / `.SON` / `.IDX` et Garmin `.RSD` (T19f), XTF et EdgeTech JSF (T19g) : trame par trame (`Next`, `Samples`), index de toutes les trames, par voie et par heure (`BuildIndex`, `ChannelFrames`, `Nearest`), raison de la fin de lecture ; tous les champs connus de chaque trame |
| `bathycore/sonar/LogDepths.h` | `ReadSonarLogSamples`, `TrackSample`, `TrackInfo` | profondeur sous le transducteur de chaque ping (pieds → m), position et heure ; une seule voie gardée (primaire, sinon DownScan, sinon secondaire) ; pings d'une même position GPS réduits à leur médiane |
| `bathycore/sonar/SideScan.h` | `IsSonarLogFile`, `BuildSideScanMosaic`, `SideScanMosaic`, `SideScanOptions`, `SideScanInfo` | mosaïque de la voie 5 (latéral) : hauteur au-dessus du fond lue sur l'image, correction de portée oblique, position GPS interpolée, route lissée, cap tiré de la route, rayures, parasites, égalisation glissante ±150 pings, empreinte de chaque échantillon, étirement 2–98 % |
| | `EstimateSideScanOffset` | décalage sonde / antenne (avant, tribord) par corrélation de l'imagerie de lignes de sens opposés |
| `bathycore/sonar/TimeAlign.h` | `ReadLogPings`, `AlignLogTime`, `TimeAlignResult`, `TimeAlignOptions` | **recalage de l'heure d'un journal** sur l'heure GNSS d'une navigation de référence (T14c) : décalage, dérive, qualité, essais et avertissements ; voir ci-dessous |
| `bathycore/sonar/Navigation.h` | `PingNavigation`, `NavState`, `LogNavigation`, `TrackNavigation`, `TrackPoint`, `LeverArmNE` | **navigation des pings** (T14d) : position, cap, roulis, tangage à l'heure d'un ping ; navigation du journal ou piste donnée (HydroBridge) ; bras de levier tourné ; voir ci-dessous |
| `bathycore/sonar/Navigation.h` | `LeverArmDown` | composante verticale du bras de levier tourné par l'assiette (T14f, sondes du journal) |
| `bathycore/sonar/BottomAttributes.h` | `ReadBottomAttributes`, `PingBottom`, `PickStepIndex`, `NormalizeByDepth`, `BottomOptions`, `BottomPing`, `BottomChannel`, `BottomResult` | **attributs de fond** (T14f) des voies primaire et DownScan : fond lu sur l'image et contrôlé par la profondeur de l'écran, `bi`, `e1`, `e2`, normalisation selon la profondeur ; voir ci-dessous |
| `bathycore/sonar/SideScan.h` | `MosaicToRaster`, `SideScanPingTrack` | image 8 bits de la mosaïque pour un GeoTIFF (`libs/geo`) ; position du transducteur de chaque ping (`keepTrack`) |
| `bathycore/sonar/LiveSideScan.h` | `LiveSideScan`, `LiveSideScanOptions`, `LivePing`, `LiveSideScanStats`, `LivePingOf` | **mosaïque au fil des pings** (T19a) : pings poussés un par un avec leur navigation, égalisation sur une fenêtre passée, blocs réglés ; même calcul que `BuildSideScanMosaic` (`SideScanCore`) ; voir ci-dessous |
| `bathycore/sonar/SideScan.h` | `MosaicExtentOf`, `MosaicExtent`, `MosaicGridSteps`, `MosaicRegionToRaster` | emprise des pixels renseignés, pas de la grille, image d'un rectangle de pixels de la mosaïque (T19b) ; `MosaicToRaster` = `MosaicRegionToRaster` sur l'emprise (même calcul qu'avant, empreintes inchangées) |
| `bathycore/sonar/LiveTiles.h` | `MosaicBlockTiles`, `MosaicGridOf`, `MosaicGrid` | **tuiles d'une mosaïque qui se construit** (T19b) : tuiles Web Mercator touchées par des blocs changés, recalculées en entier ; grille et niveau natif d'une emprise ; voir ci-dessous |
| `bathycore/sonar/TargetDetect.h` | `FindTargets`, `TargetPing`, `TargetOptions`, `SensitiveTargets`, `Target` | **recherche d'objets** sur un sonar latéral (T19k) : écho suivi d'une ombre ; voir ci-dessous |
| `bathycore/sonar/PingProtocol.h` | `PingFramer`, `PingDecoder`, `PingStream`, `PingEcho`, `PingSideScan`, `Read…` des messages, `PingEncodeFrame`, `PingParseFrame` | **protocole Ping** de Blue Robotics (T19c) : trames « BR » découpées dans un flux, messages du Ping 1D et de l'Omniscan 450, pings sous les formes de `PingBottom` et de `LiveSideScan` ; voir ci-dessous |
| `bathycore/sonar/PingProtocol.h` | `EchoBottom` | attributs `bi`, `e1`, `e2` d'un ping du Ping 1D (`PingBottom` sur son profil ; T19d, sondes en direct) |
| `bathycore/sonar/Echogram.h` | `RenderEchogramPings`, `EchoPing`, `LiveEchogram`, `LiveEchoPing` | **cœur du rendu** d'un échogramme sur une suite de pings quelconque (journal relu ou pings en direct) ; **échogramme en direct** (T19d) : derniers pings de chaque voie en mémoire bornée ; voir ci-dessous |
| `bathycore/sonar/Echogram.h` | `RenderEchogram`, `EchogramRequest`, `EchogramImage`, `EchogramChannels`, `EchoChannelInfo`, `EchoNearestFrame`, `EchoTimeUs`, `EchoPalette`, `EchoPaletteRgb` | **échogramme** (T14g) : image en indices d'un intervalle de temps d'une voie, rééchantillonnée à la taille demandée, fonds en traits fins ; palettes grise, ambre et nuit ; voir ci-dessous |

Formats lus : `.sl2` et `.sl3`, Humminbird (9xx, Helix, Solix, Onix) et Garmin `.RSD` (T19f), XTF et JSF (T19g), par `SonarLog`
seulement (`LogDepths`, `SideScan`, `TimeAlign`, `BottomAttributes`, `Echogram`, `LiveSideScan` s'appuient dessus).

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

## Journaux Humminbird et Garmin (T19f)

Même interface (`SonarLog`, `SonarFrame`) : les traitements ne savent pas de quel écran vient le journal. Écrits
d'après les descriptions publiques (PINGVerter, PINGMapper, documentation de HydroSim) ; aucun code repris. Les
trames gardent les unités Lowrance (pieds, nœuds) : les champs des nouveaux formats y sont convertis.

| | Humminbird | Garmin `.RSD` |
|---|---|---|
| Fichiers | `<nom>.DAT` (donné à la commande) et dossier `<nom>/` : `B000.SON` à `B004.SON`, `.IDX` facultatifs | un fichier |
| Variantes | `9xx` (`.DAT` de 64 octets gros-boutiste, entête de ping de 67 octets), `helix` (72), `solix` (`.DAT` de 96 ou 100 octets petit-boutiste, 152), `onix` (`.DAT` texte `<Nom=valeur>`, 72) : `Variant()`, `Version()` = taille de l'entête de ping | entête « varstruct » à 0x5000 octets (magie `0xD9264B7C`), enregistrements varstruct + bloc de fin |
| Heure | `.DAT` (secondes Unix) + 0x81 (ms) | entête (secondes depuis le 1989-12-31) + champ 5 (ms) |
| Position | Mercator Humminbird (rayon 6 378 388 m, latitude corrigée ×1,0067642927) : `posCode = kPosHumminbird` | demi-cercles : `posCode = kPosSemicircles` |
| Voies | faisceau 0 → voie 1 (83 kHz), 1 → 0 (200 kHz), 4 → 2 (DownScan), 2 + 3 → 5 (latéral, bâbord puis tribord réunis rang par rang) | faisceau 3 (SideVü) → 5, 2 → 2, 1 → 0 ou 1 selon la fréquence (≥ 120 kHz : primaire) |
| Échantillons | 8 bits, pas fixe de 2 cm, du près au loin ; latéral : bâbord retourné puis tribord (`split`, `sideFile`, `sideData`, `sideSamples`), `Samples` assemble | 8 bits ; latéral composite, limites 0..R ramenées à −R..+R |
| Fréquence | 0x92 (Hz) → `freqHz`, `FreqKHz()` | milieu de f0..f1 de la voie (entête) |
| Contrôles | magie `C0 DE AB 21` et fin `0x21` de chaque ping, taille, `.IDX` comparés (`Notes`) ; `.DAT` : nombre de pings annoncé | **CRC-32 vérifiés par défaut** (entête du fichier, entête, données et bloc de fin de chaque enregistrement) ; `SetVerifyChecksums(false)` pour lire quand même |
| Inconnu | entête d'origine gardé entier (`Header(fr, n, side)`), étiquettes inconnues comprises | champs inconnus lus et sautés |

Fin de lecture : en plus de celles des `.sl2`, `kBadChecksum` (CRC faux) et `kBadRecord` (marque attendue
absente) ; `EndDetail()` dit où (« B003.SON : ping coupé par la fin du fichier (octet 3471) », « enregistrement à
l'octet 12345 : somme de contrôle (CRC) des données fausse »). Un `.SON` coupé ou abîmé arrête la lecture du
journal entier à cet endroit (pings des autres fichiers d'heure plus tardive non rendus), comme un `.sl2`. Un bord
latéral absent (fichier manquant) est laissé à 0 avec une remarque (`Notes()`).

`SonarLogFiles`, `SonarLogSize`, `SonarLogSha256` : fichiers d'un journal (`.DAT`, puis `.SON` / `.IDX` du dossier
triés), taille totale, empreinte (un seul fichier : son SHA-256 ; plusieurs : SHA-256 des lignes « nom\tSHA-256 »)
— utilisées par la recette « sonar » et l'échogramme de HydroBridge.

Vitesse de lecture (PC, fichiers en cache, `Next` + `Samples` de la voie latérale) : 131 000 pings/s
(Humminbird, 412 pings latéraux, 1,2 Mio), 250 000 pings/s (`.RSD`, 825), 700 000 pings/s (`.sl2`, 2 125).

## Journaux XTF et EdgeTech JSF (T19g)

Sonars latéraux remorqués ou de coque des levés professionnels. Même interface : les traitements (recalage par la
route, mosaïque, mosaïque au fil des pings, échogramme) ne savent pas de quel format vient le journal. Un fichier,
reconnu par son contenu (`0x7B` en tête : XTF ; marque `0x1601` : JSF) ; `IsSonarLogFile` accepte `.xtf` et `.jsf`.

| | XTF (Triton Imaging, aujourd'hui Exail) | JSF (EdgeTech) |
|---|---|---|
| Source | spécification **non lue** (sites refusés depuis le poste de développement) : champs relevés dans les structures de pyxtf 1.5.0 (MIT), aucun code repris | description publique d'EdgeTech « JSF File and Message Descriptions » (0023492, rév. S) |
| Structure | entête de 1 024 octets (6 voies ; voies suivantes à la suite), paquets `0xFACE` ; paquets sonar (type 0) lus, les autres sautés | messages de 16 octets d'entête (`0x1601`) ; messages 80 (données sonar) lus, les autres sautés |
| Heure | année, mois, jour, heure, minute, seconde, **centième** de l'entête de ping | secondes depuis 1970 + ms du jour (ms) ; protocoles anciens : année, jour |
| Position | degrés (`NavUnits` 3) du capteur (`sensorPos`), sinon du navire → demi-cercles (`kPosSemicircles`) ; position du navire gardée en plus (`shipEast`, `shipNorth`) pour le recalage (Q63 b) ; coordonnées projetées : non lues, remarque | minutes × 10 000 (unités 2) → demi-cercles ; position du sonar (`sensorPos`) seulement avec le drapeau 13 « position interpolée », sinon dernière position de navigation reçue (description d'EdgeTech) ; autres unités : non lues, remarque |
| Profondeur (`DepthM`) | `SensorPrimaryAltitude` : **hauteur du capteur au-dessus du fond** | altitude (mm) : idem |
| Voies | paires bâbord / tribord (k-ième voie de type 1 avec la k-ième de type 2) ; voie 5 = la paire de **plus basse fréquence**, les autres 500 + k ; sédiments et autres : 100 + n° de voie | sous-systèmes 20 à 22 (voie 0 bâbord, 1 tribord) : le plus petit → voie 5, les autres 500 + (sous-système − 20) ; autres : 1 000 + 4 × sous-système + voie |
| Échantillons | formats 8 (1 octet), 3 (2), 2 (4), 5 (flottant), 1 (flottant IBM), 0 ancien (selon le nombre d'octets) ; facteur de poids 2^−N ; zéros de début de fenêtre (`TimeDelay`) ; bâbord rangé du loin vers le centre | 0 enveloppe u16, 1 et 9 complexes (module), 2 brut (valeur absolue) ; facteur de poids 2^−N ; début de fenêtre en échantillons ; bords appariés par n° de ping (dans les deux ordres), bord manquant à 0 |
| Portée | `SlantRange` | (début + nombre d'échantillons) × intervalle × célérité / 2 (1 500 m/s si absente) |
| Contrôles | **aucune somme de contrôle** dans le format : marque et taille de chaque paquet, voies et nombres d'échantillons tenant dans le paquet | **aucune somme de contrôle** : marque et taille de chaque message |

Niveaux : les trames rendent des niveaux 8 bits comme les `.sl2`. Un octet : tel quel. Plus d'un octet : niveau =
16 · log2(amplitude) (1/16 d'octave, 6 dB = 16 niveaux) − 16 · N (poids) + référence, borné 1..255 (0 : amplitude
nulle). Référence automatique (`kLevelAuto`, par défaut) : 240 − 99,5ᵉ centile des 200 premiers enregistrements
latéraux, pour que les forts échos tombent vers 240 ; `SetLevelOffset(r)` (avant `Open`) la fixe, `LevelOffset()` la
donne. Plus de 32 767 échantillons par bord : maximum par groupes (comme les journaux Humminbird).

Fin de lecture : `kTruncated` (« paquet coupé par la fin du fichier »), `kBadRecord` (« marque de paquet attendue
(0xFACE) »), `kBadSize` (« taille du paquet invalide », « voie inconnue dans un paquet ») ; `EndDetail()` donne
l'octet (« paquet à l'octet 123456 : … », « message à l'octet … : … »). Les pings JSF en attente de leur autre bord
sont rendus avant la fin. `Notes()` : voie de format inconnu, coordonnées projetées, pings sans l'autre bord, messages
de format propriétaire. `Header(fr, n, side)` : entête de voie XTF (64 octets) ou entête et message 80 JSF (256).

Ce que ces formats ne donnent pas ici : pas de voie de profondeur (0, 1, 2) — ni sondes ni attributs de fond tirés
de ces journaux (le recalage se fait par la route) ; layback, immersion et câble d'un poisson remorqué non utilisés
(A-VALIDER Q61) ; bathymétrie interférométrique et paquets de navigation ou d'attitude séparés non lus.

Vitesse de lecture (conteneur Linux du cloud, fichiers en cache, `Next` + `Samples` de la voie latérale, 2 × 500
échantillons) : environ 320 000 pings/s en XTF 8 et 16 bits comme en JSF.

## `PingProtocol` : sonars au protocole Ping (T19c)

Sonars « ouverts » qui diffusent leurs pings : **Blue Robotics Ping 1D** (sondeur 115 kHz, liaison série ou UDP par
un pont) et **Cerulean Omniscan 450 SS** (sonar latéral, Ethernet). Écrit d'après la description publique du
protocole (interopérabilité) : rien de `bluerobotics/ping-protocol` ni de `ping-cpp` (aucune licence publiée) ;
`ping-python` (MIT) seulement en lecture croisée hors du dépôt. Formats des charges vérifiés champ par champ contre
l'encodeur de HydroSim (HS-1). Table des messages et de leurs champs : tête de `PingProtocol.h`.

- **Trame** (petit-boutienne) : `'B' 'R'`, longueur de la charge (u16), identifiant (u16), source (u8), destination
  (u8), charge, somme de contrôle (u16, somme des octets qui précèdent modulo 65 536).
- **`PingFramer`** : un flux d'octets → trames entières et morceaux d'**octets perdus** ; chaque octet est rendu une
  fois, dans l'ordre ; le résultat ne dépend que des octets, pas du découpage en lectures. Trame rendue seulement
  entière et à somme juste (**vérifiée par défaut** ; `verifyChecksum = false` la rend marquée). Après une trame à
  somme fausse, la recherche de « BR » reprend à l'octet qui suit son début : une trame valide cachée dans l'étendue
  d'une longueur abîmée est retrouvée. Longueur annoncée au-delà de `maxPayload` : rejetée sans attendre la suite
  (HydroBridge : 4 Kio pour le Ping 1D, 64 Kio pour l'Omniscan). Fin du flux (`Flush`) : trame commencée comptée
  coupée. Compteurs : octets, trames, sommes fausses (une fausse trame commencée dans une trame déjà fausse n'est pas
  recomptée), longueurs aberrantes, octets perdus, resynchronisations (suites d'octets perdus), trames coupées.
- **Messages lus** : `ascii_text` (3 ; « SIMULATED » ⇒ données simulées), `device_information` (4),
  `protocol_version` (5), Ping 1D `distance_simple` (1211), `distance` (1212), `profile` (1300) ; Omniscan
  `os_ping_params` (2197), `os_mono_profile` (2198). **Tout autre message** est compté par identifiant, gardé brut
  (dans le brut MCAP de HydroBridge) et non interprété ; un message connu de taille incohérente est compté illisible.
- **`PingDecoder`** → pings :
  - **`PingEcho`** (Ping 1D) : distance sous le transducteur (m ; NaN si 0), confiance, échelle (`upperM`,
    `lowerM`), profil 8 bits, voie primaire, 115 kHz ; même forme que `PingBottom` (échantillons, échelle,
    profondeur de l'appareil). Un 1212 est gardé jusqu'au message suivant : le 1300 du même ping le remplace (il
    contient la distance ; désaccord compté), sinon il est rendu seul (distance sans profil).
  - **`PingSideScan`** (Omniscan) : profils mono d'un même n° de ping réunis comme la voie 5 des journaux (bâbord du
    loin vers le centre, puis tribord), points ramenés à 8 bits (`(v + 128) >> 8`, 0 = puissance min, 255 = max),
    grille commune si les bords n'ont pas la même échelle (pas le plus fin), bord manquant à 0 (rendu au ping
    suivant) ; `ToLive` → `LivePing` pour `LiveSideScan` (heure et navigation données par l'appelant). Heure de
    l'appareil (`timestamp_ms`), cap du véhicule et des transducteurs, célérité gardés.
- **Hypothèses de HydroSim non publiées** (réglables, `PingDecoderOptions`) : points de `os_mono_profile` en u16
  (`pwrBits` 16, ou 8) ; voie 0 = bâbord (`side = kChannel`, `portChannel`) ou bord tiré du signe du cap du
  transducteur (−90 bâbord, +90 tribord : `kTransducerHeading`) ; pas de `device_information` pour l'Omniscan.
- **Mesures** (PC de développement, MSVC x64, copies HydroSim en cache, lectures de 1 460 octets) : **620 000
  trames/s** (204 000 pings latéraux de 2 × 1 000 points par seconde, 850 Mo/s) pour l'Omniscan, **7 millions de
  trames/s** pour le Ping 1D ; soit 5 µs par ping latéral et 0,3 µs par ping de sondeur : à 5 et 10 pings/s, moins de
  0,003 % d'un cœur. Flux abîmé au hasard (3 000 trames, une sur 50, 10 ou 3 avec un octet changé, ajouté ou
  retiré) : **100 % des trames intactes retrouvées**, aucune fausse trame acceptée.

## `TimeAlign` : heure du journal → heure GNSS (T14c)

L'écran date ses trames avec sa propre montre : **heure GNSS = heure du journal + décalage + dérive × (heure du
journal − origine)**, origine = premier ping. La date d'un journal est **tronquée à la seconde** (date de la 1re
trame + heure relative en ms depuis le premier ping) : même un écran à l'heure peut paraître décalé de 0 à 1 s.

- **Entrées** : pings du journal (`ReadLogPings` : une voie, primaire sinon DownScan sinon secondaire ; position du
  navire si la trame l'a, sinon celle de la trame, `sensorPings` comptant les positions du capteur à comparer à la
  piste portée au transducteur par `LeverTrack` (Navigation.h ; A-VALIDER Q63 b) ; heure,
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

## `BottomAttributes` : intensité et dureté du fond (T14f)

Une seule implémentation pour HydroBridge (`sonar --sondes`) et tout autre appelant (A-VALIDER Q46 c, d). Amplitude
`a` = octet / 255 ; fenêtres en mètres (`BottomOptions`) :

- **fond lu sur l'image** : saut de la colonne d'eau au fond par l'algorithme de PersonalDepth (`PickStepIndex`,
  partagé avec la hauteur de la mosaïque, résultat inchangé), puis front montant à mi-hauteur du saut ; **contrôle
  par la profondeur de l'écran** : écarté (`kDisagree`) s'il s'en éloigne de plus de max(0,3 m ; 10 %) ; sans
  profondeur de l'écran : `kNoDepth` ; sans saut net : `kNoPick` ;
- **`bi`** (dB) = 20·log10 de la moyenne de `a` sur [fond, fond + 0,10 m] ;
- **`e1`** = moyenne de `a²` sur [fond, fond + 0,20 m] moins le plancher de la colonne d'eau (médiane de `a²` entre
  0,5 et 0,9 fois le fond) ;
- **`e2`** = (moyenne de `a` sur [2·fond − 0,05 ; 2·fond + 0,30 m] moins celle des 0,25 m juste avant)², la
  fenêtres jamais plus fines que les échantillons (au moins 1 échantillon avant 2·fond, 4 après, base d'au moins 3 : profil
  du Ping 1D, 17,5 cm par échantillon à 35 m de portée) ; la
  soustraction faite sur l'amplitude (la queue du premier écho, longue sur fond meuble, ne compte pas) ; absent si
  la fenêtre sort de l'image (échelle trop courte : profondeur au-delà d'environ 3 m sur HydroSim) ;
- **DownScan** : `bi` seul (faisceau étroit, pas de second écho exploitable) ;
- **normalisation** (Q46 d 1, étape nommée `depth_slope`) : par voie, pente (dB par décade de profondeur) de
  chaque attribut mesurée dans des blocs de 30 pings consécutifs (coupés aux trous de plus de 10 s : un bloc ne
  mélange pas deux natures de fond éloignées), trois passes avec rejet à 4 σ (écart médian absolu) ; appliquée
  seulement si elle dépasse 3 σ ; chaque ping est ramené à la profondeur médiane de la voie. Les valeurs brutes
  restent dans `BottomPing` et se recalculent depuis le journal. Le gain de l'écran n'est pas dans le journal :
  il n'est pas corrigé (à comparer pour un même sondeur, une même voie et les mêmes réglages).

`test_sonar --bottom <journal>` écrit les attributs ping par ping (outil de mesure). Sur le set de nature du fond de
HydroSim 0.9.4 (journal complet), corrélation avec la dureté vraie : voie primaire 0,96 (`bi`) et 0,97 (`e1`),
DownScan 0,84 (`bi`) ; pente selon la profondeur non significative (HydroSim n'applique pas de gain).

## `TargetDetect` : recherche d'objets (T19k, A-VALIDER Q72 d à h)

`FindTargets(pings, réglage)` : écho plus fort que le fond voisin suivi d'une ombre, sur 2 pings au moins (règles dans
l'en-tête). **Aide au repérage : une absence de proposition ne dit rien.** Sur les journaux SIMULÉS de T19e et T14d
(10 passages : épave 4, roche 3, bloc 3) :

| Réglage | Passages vus | Fausses | Fin de l'ombre |
|---|---|---|---|
| prudent (3 σ, 1,5 σ) | 5 sur 10 | 0 | à 0,36 m au plus |
| sensible (2 σ, 1 σ) | 6 sur 10 | 0 | à 0,17 m au plus |

Bloc de 1 m (1 ou 2 pings) jamais vu. Fausses propositions sûrement sous-estimées : le fond simulé n'a ni rides, ni
bancs de poissons, et les seuils ont été choisis sur ces journaux. 0,1 s pour 1 000 pings de 400 échantillons.

`EchoSwathPasses` (`Echogram.h`) : passages dont la fauchée couvre un point (`EchoSwathPosition` : le plus proche).

## `SeabedClasses` : classes de fond (T19i, A-VALIDER Q73 et Q75)

`ReadSeabedLevels` lit les niveaux d'un journal (latéral sans égalisation, sinon sondeur à moins de 2 cm par échantillon),
`ClassifySeabed` classe les journaux d'un même groupe (`SameSeabedGroup`) en mailles de 5 m. **Classes d'écho, pas une
nature de fond.** Au latéral, niveau et texture (`across`, `along`, poids `textureWeight`) ; deux classes peuvent avoir le
même niveau. Règles dans l'en-tête ; étude et mesures : [`T19i-etude.md`](../hydrobridge/taches/T19i-etude.md).

Journal SIMULÉ des essais (vase, sable, gravier, roche à 12 m), mailles à plus de 5 m des limites :

| Classes | Justes | Indéterminées |
|---|---|---|
| 4 | 98,1 % | 4,6 % |
| 3 | 98,7 % | 3,1 % |
| 2 | 99,9 % | 1,6 % |

Limites : 65 à 67 % de justes quand chaque fond est à sa propre profondeur (6 à 20 m) et sans texture propre ; un fond uniforme est quand même
découpé (écarts de 0,1 à 0,2 dB). Jamais essayé sur de vrais fonds.

## `Echogram` : image d'une voie sur un intervalle de temps (T14g)

`RenderEchogram(log, demande, image, err)` : `log` ouvert et indexé (`BuildIndex`), demande = voie, `t0Us` → `t1Us`
(heure du journal, µs ; `EchoTimeUs` : UTC si la date est connue, sinon temps depuis le début), largeur et hauteur
(1 à 4096), ordonnée `topM` → `bottomM` (m sous le transducteur ; latéral : distance signée, bâbord négatif).

- Colonne : **maximum** d'au plus `maxPingsPerColumn` (4) pings répartis dans la colonne ; colonne sans ping : ping
  le plus proche s'il est à moins de 1,5 intervalle médian, sinon « sans donnée » ; plusieurs colonnes de suite sur
  le même ping : lu une fois.
- Ligne : maximum des échantillons de sa tranche d'ordonnée ; hors de la portée du ping : « sans donnée ».
- Voie 3 (latéral bâbord seul) en distance négative ; voie 5 de −portée (bâbord) à +portée (tribord).
- Indices : 0 à 249 niveaux (octet × 249 / 255), 250 sans donnée, 251 fond de l'écran (trait plein), 252 fond lu
  sur l'image (`PingBottom` / `PickStepIndex`, une colonne sur deux) ; traits des voies primaire, secondaire et
  DownScan seulement, ôtés avec `lines = false`.
- `EchoPaletteRgb` : 253 couleurs (gris, ambre, nuit : rouge seul) ; `util::EncodePngIndexed` en fait un PNG.
- Refus (`err` traduit) : demande invalide, voie absente du journal.
- `EchogramChannels` : voies présentes (pings, heures, portée, fréquence, échantillons, intervalle médian) ;
  `EchoNearestFrame` : trame la plus proche d'une heure (curseur) ; `EchoNearestPosition` (T16) : point d'une
  route de pings (`EchoRoutePoint` : heure, position) le plus proche d'une position, à moins d'un rayon (plan local,
  111 194,93 m par degré ; antiméridien ; positions non finies ignorées) : ping désigné sur la carte de BathyView.

Mesures (PC, MSVC x64) : 1600 × 300 pixels d'un journal de 615 pings par voie, 9 ms (journal entier, 615 pings lus)
ou 2 ms (10 s).

**Pings quelconques et direct (T19d).** `RenderEchogramPings(heures, voie, lire, demande, image, err)` fait tout le
calcul ci-dessus sur une suite de pings donnée par leurs heures croissantes et une fonction qui rend le ping `k`
(`EchoPing` : échantillons, échelle, profondeur de l'appareil) ; `RenderEchogram` l'appelle sur les trames d'une voie
du journal (empreintes de T14g inchangées). **`LiveEchogram`** garde les derniers pings de chaque voie
(`LiveEchoPing` : heure GNSS, voie C2, échelle, profondeur de l'appareil, fréquence, échantillons, position du
transducteur si la navigation est connue), au plus `maxBytes` d'échantillons en tout (32 Mio par défaut ; les plus
anciens oubliés d'abord, toutes voies confondues, au moins un ping gardé par voie) ; ping plus ancien que le dernier
de sa voie, sans échantillon ou d'échelle invalide : refusé (compté). `Channels` (mêmes champs que
`EchogramChannels`, voie désignée par son code C2), `Render` (même image qu'un journal qui aurait les mêmes pings :
vérifié octet pour octet), `Nearest` (curseur). Pas de verrou : l'appelant en met un (HydroBridge : `OpenSonar`).

## `LiveSideScan` : mosaïque au fil des pings (T19a)

Version de `BuildSideScanMosaic` pour le direct (conception § 7.3 « mosaïque en direct »). Les étapes du calcul sont
dans un en-tête interne, `src/SideScanCore.h` (hauteur lue sur l'image `PickBottom`, médiane `MedianAltitude`,
moyennes par tranche `PingBins`, facteurs d'égalisation et rayures `EqualizeFactors`, empreinte `PingFootprint`,
rééchantillonnage `PlaceSamples`, étirement `MosaicStretch`), extraites sans changer un calcul : la mosaïque de
post-traitement les appelle aussi (empreintes T14a, T14d, T14g inchangées).

- **Entrée** : `Push(LivePing)` : heure, portée par bord, profondeur de l'écran, échantillons (bâbord du loin vers le
  centre, puis tribord), navigation (`NavState` : point de navigation, cap, roulis, tangage). Le bras de levier
  (`LiveSideScanOptions::lever`) est appliqué comme pour une navigation donnée (T14d). Cap inconnu : direction depuis
  le point de navigation à plus de 5 m en arrière (plus de 2 m parcourus), sinon le dernier cap. Refus : moins de 8
  échantillons ou nombre impair, portée hors de ]0,5 ; 2 000[ m. `LivePingOf` fait un ping d'une trame de journal
  (relecture ping par ping).
- **Ordonnancement** : hauteur d'un ping quand les 12 suivants sont arrivés (médiane ± 12, comme le post-traitement) ;
  fenêtre d'égalisation [c − `pastPings`, c + `aheadPings`] ; ping c placé quand c + D est arrivé, D = 12 +
  max(1, `aheadPings`) (13 par défaut). `Finish` place les derniers (fenêtre tronquée, comme le post-traitement).
- **Réglages** : `pastPings` 150 (défaut), `aheadPings` 0 (égalisation causale), pas (`pixel` ; 0 : portée du premier
  ping / 400, de 0,1 à 1 m), repère local (`hasOrigin` ; sinon premier ping placé), `settlePings` 100.
- **Blocs réglés** : `TakeSettled` rend les blocs (128 × 128 pixels, clés `SideScanMosaic::Key`) qu'aucun ping placé
  n'a touchés depuis `settlePings` pings ; un bloc retouché (autre ligne) est rendu de nouveau ; `TakeSettled(true)`
  rend tous les blocs changés. Bloc touché : rectangle englobant la fauchée et l'empreinte du ping.
- **Mémoire** : seuls les pings récents sont gardés (fenêtre, médiane, voisins, 5 derniers mètres de route ; au plus
  2 000) : 164 pings avec les réglages par défaut (`LiveSideScanStats::kept`).

Mesures (essai `sonar_live`, journal HydroSim du set T14d : 2 125 pings, ± 40 m, 2 × 1 400 échantillons, 5 pings/s,
pas 0,10 m, navigation du journal) : avec `pastPings` = `aheadPings` = 150, même repère et même pas, mosaïque
**identique bit pour bit** au post-traitement ; égalisation causale (150 pings passés) : écart moyen à la mosaïque de
post-traitement **9,6 niveaux** (sur 255, étirement du post-traitement), médian 6, 95 % < 32, corrélation 0,951 ;
50 pings : 16,0 ; 300 : 10,1 ; 150 passés + 25 suivants : 7,9 (retard 37 pings). Temps (PC, MSVC x64) : 0,48 ms par
ping en moyenne, 2,1 ms au plus ; Raspberry Pi estimé 2 à 8 fois plus lent par cœur (non mesuré). Tableau complet :
tâche T19, « T19a ».

## `LiveTiles` : tuiles de la mosaïque en direct (T19b)

`MosaicBlockTiles(m, étirement, z, blocs, tuiles, emprise)` : tuiles du niveau `z` touchées par des blocs de 128 × 128
pixels de la mosaïque (clés `SideScanMosaic::Key`, par exemple `LiveSideScan::TakeSettled(true)`), chacune
**recalculée en entier** : image du rectangle de la mosaïque qui couvre la tuile, deux pixels de marge
(`MosaicRegionToRaster`, niveaux par l'étirement donné), découpée par `libs/geo` `TileRaster8` (même règle que pour la
mosaïque entière : point au centre du pixel arrondi au 1e-7°, le plus faible dans un pixel Web Mercator). Une tuile
renvoyée à chaque changement est donc, à la fin, celle du GeoTIFF de la mosaïque finale avec cet étirement (essai
`hydrobridge_sonar_live` : 0 pixel différent sur 126 tuiles). `emprise` (facultative) est étendue aux pixels
renseignés lus : la grille (`MosaicGridOf`) et l'emprise des centres de pixels de `status.products` sans relire toute
la mosaïque. `MosaicGridOf` : grille de l'image de `MosaicToRaster` sur une emprise et niveau natif (`GroundOf`, règle
de l'import d'imagerie de BathyView).

Utilisé par HydroBridge (`service::SonarLive`, mosaïque en direct sur relecture d'un journal) : étirement 2–98 % de
`LiveSideScan::Stretch` figé quand 300 pings sont placés, niveau natif figé au même moment, au plus un envoi par
seconde. Mesures (journal HydroSim du set T14d, ± 40 m, 5 pings/s, pas 0,10 m, PC, MSVC x64) : 1,1 ms par tuile pour
le calcul, 2,7 ms pour la compression zlib (HydroBridge) ; 5,9 tuiles envoyées par seconde de levé (chaque tuile
20 fois en moyenne pendant qu'elle se remplit) ; `LiveSideScan::Push` 0,5 ms par ping.

## `Contact` : position, hauteur par l'ombre, vignette (T19e)

| Fonction | Ce qu'elle fait |
|---|---|
| `SideAltitude` | hauteur du sonar au-dessus du fond sur des pings voisins (`kAltitudeHalfPings` = 12 de chaque côté) : médiane lue sur l'image (au moins 5 pings), sinon profondeur de l'écran |
| `ContactPosition` | point de l'image → position : transducteur, cap, distance oblique signée (bâbord < 0), distance au sol √(r² − h²) (0 dans la colonne d'eau) |
| `ShadowHeight` | hauteur = h × longueur de l'ombre / (distance + ombre), distances obliques d'un même bord (fond supposé plat) ; NaN si h est inconnue ou si les limites ne conviennent pas |
| `CutMosaicThumb` | carré de la mosaïque autour du contact (tuiles Web Mercator, nord en haut, étirement de la mosaïque) ; pixel vide entre deux pixels remplis comblé par leur moyenne, le long des lignes puis des colonnes (trous de `TileRaster8`) |
| `FootprintOfOutline` | contour au sol (≥ 3 sommets [lat, lon]) → centre de gravité de la surface, surface, longueur et largeur du plus petit rectangle qui le contient (enveloppe convexe, un rectangle par côté), cap de la longueur (0 à π) ; T19e suite, A-VALIDER Q70 b |
| `EchoRouteHeading`, `LiveEchogram::Around` (`Echogram.h`) | cap d'un point de la route (sur ± 5 m) ; pings voisins d'une voie en direct |

Écarts mesurés (points et ombres pris dans la vérité de HydroSim) : position à 3,5 à 4,0 m sur le journal de T19e
(position du journal, non recalée), 1,2 m en direct (T19d) ; hauteur 10 à 25 % sous la vraie (fond en pente,
ombre plus courte que l'objet n'est haut). Contour de l'épave (20 × 5 m, cap 60°) sur le journal de T19e, bords de
l'écho pris dans la vérité : 21,9 × 6,8 m, cap 60°, centre à 3,9 m (point seul : 7,0 m) ; tracé à la main dans la
page : 20,9 × 7,4 m, cap ≈ 66°, centre à 2,9 m. Largeur surestimée : l'écho d'un objet haut s'étale sur l'oblique.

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
  place). Essai de la commande avec HydroSim : `tests/hydrobridge/test_sonar_mosaic.cpp` ;
- attributs de fond (T14f), journaux synthétiques (`WriteSl2Bottom` : échos d'un fond dur ou meuble, second écho,
  pente en dB par décade injectée) : fond lu à 2 échantillons près, fond dur au-dessus du meuble pour `bi`, `e1`
  et `e2`, DownScan sans `e1` ni `e2`, `e2` hors échelle, refus (désaccord avec l'écran, sans profondeur, image
  plate ou nulle) ; 640 pings de 5 à 15 m : pente retrouvée à 3 dB par décade près quand elle est injectée, non
  significative sinon, classes séparées de plus de 3 σ ; valeurs brutes sans normalisation. Essai de la commande avec
  HydroSim : `tests/hydrobridge/test_sonar_soundings.cpp` ;
- échogramme (T14g) : journal synthétique (200 pings, fond de 8 à 12 m) : colonnes remplies, pings lus, fond de
  l'écran à sa place dans chaque colonne, eau plus sombre que le fond, zoom, au-delà du journal, au plus
  `maxPingsPerColumn` pings par colonne, ordonnée hors de l'image, refus, ping le plus proche, palettes ; PNG relu
  par un décodage indépendant (CRC, inflate, filtre « Sub ») ; journal HydroSim, chaque voie (latéral sans trait) ;
  empreintes des images comparées sur les deux familles d'arrondis (identiques). Essai du service avec HydroSim :
  `tests/hydrobridge/test_echogram.cpp`.

`tests/libs/test_sonar_live.cpp` (essai CTest `sonar_live`, T19a) : journaux synthétiques (ligne droite, allers-retours
avec bras de levier) et journal HydroSim **simulé** du set T14d (`tests/hydrobridge/data/simule_hds_t14d.sl2`) relus
ping par ping : fenêtre ± 150 identique bit pour bit à `BuildSideScanMosaic` (même navigation présentée comme
navigation donnée, même repère, même pas) ; écarts chiffrés de l'égalisation causale (couverture, écart moyen, médian,
95e centile, biais, corrélation ; plusieurs fenêtres) ; blocs réglés (contenu gardé tant qu'ils ne sont pas rendus de
nouveau, tous rendus à la fin) ; temps par ping ; refus, ping sans navigation, cap tiré de la route.

`tests/hydrobridge/test_sonar_live.cpp` (essai CTest `hydrobridge_sonar_live`, T19b) : `MosaicBlockTiles` et
`MosaicRegionToRaster` à travers le service : tuiles reçues par le client de `libs/c2` (dernière version) = tuiles de
`MosaicToRaster` + `TileRaster8` de la mosaïque finale, octet par octet ; mesures de délai et de débit.

`tools/sonarlog_check.py` (essai CTest `sonar_sllib`) : `test_sonar --dump` écrit chaque trame lue par `SonarLog` ;
l'outil compare chaque champ à **sllib** (lecteur Python de `hydrosim sonarlog`) sur les journaux de
`tests/libs/data/sonar/` et sur des journaux écrits par les encodeurs de HydroSim (`.sl2` profils HDS et Elite,
`.sl3`, copies coupées ; HydroSim importé, jamais modifié). Essai inscrit seulement si le Python de HydroSim est
trouvé : variable CMake `OPENBATHY_HYDROSIM`, sinon dossier `HydroSim` voisin du dépôt ; absent de la CI.
Depuis T19f, l'outil compare aussi les journaux Humminbird (`read_humminbird` de HydroSim : chaque ping de chaque
`.SON`, champs de l'entête, échantillons, bords latéraux réunis) et Garmin (`read_rsd` : chaque enregistrement,
voie, heure, position, profondeur, limites, échantillons) : journaux rangés et journaux écrits à l'essai (quatre
variantes Humminbird, `.RSD` à quatre voies ; `tools/make_t19f_data.py`).

T19f dans `test_sonar` (sans HydroSim, CI) : journaux de contrôle **simulés** rangés dans `tests/libs/data/sonar/`
(`simule_gen_{9xx,helix,solix,onix}.DAT` et leurs dossiers, `simule_gen.RSD`) : chaque champ comparé aux pings
synthétiques écrits (heure, position, profondeur absente tous les 13 pings, cap aux pings impairs, fréquences,
limites, entête d'origine avec ses étiquettes inconnues), latéral réuni octet par octet, fichiers, taille et
empreinte ; journaux abîmés (`.SON` coupé, ping abîmé, `.IDX` différent, bord absent, dossier ou `.SON` absents ;
CRC des données, d'un entête, de l'entête du fichier faux, fichier coupé, lecture sans vérification) ; profondeurs,
attributs de fond, échogramme, pings du recalage ; journaux du set aux cibles (`--t19f`) : mosaïque, ping au fil de
l'eau, vitesse de lecture. Comparaison à la vérité de HydroSim (recalage, transducteur, portée oblique, mosaïque) :
`tests/hydrobridge/test_sonar_mosaic.cpp` ; service de l'échogramme : `tests/hydrobridge/test_echogram.cpp`.

`tests/libs/test_sonar_xtf.cpp` (essai CTest `sonar_xtf`, T19g, sans HydroSim) : un même jeu de 400 pings latéraux
connus (fond texturé, cible, aller-retour) écrit par l'essai (`tests/libs/sonar_xtf_synth.h`) en `.sl2` (voie 5), en
XTF (1 et 2 octets, format ancien, deux paires latérales, sondeur de sédiments, paquets de notes) et en JSF (deux
sous-systèmes latéraux, sédiments, messages auxiliaires, poids, bords dans les deux ordres, un bord manquant) : champs
de chaque trame (heure, position, cap, vitesse, hauteur, température, fréquence, portée), voies, échantillons octet
par octet, référence des niveaux fixée et automatique ; fichiers coupés, marque, taille, nombre d'échantillons, voie
inconnue, entête abîmé ou coupé, format inconnu, premier paquet introuvable, coordonnées projetées ; mosaïque de la
même navigation donnée **identique bit pour bit** à celle du `.sl2` (XTF 8 et 16 bits, JSF), mosaïque par la
navigation du journal proche, échogramme et mosaïque au fil des pings identiques, pings du recalage ; vitesse. Le
journal simulé de T14d récrit en XTF et en JSF passe aussi par `hydrobridge sonar --mosaique`
(`tests/hydrobridge/test_sonar_mosaic.cpp`) : même recalage et même mosaïque que le `.sl2`. Aides aux essais en
local (vrais fichiers, HS-2 ; guide `docs/hydrobridge/taches/T19g-essais-locaux.md`) : `test_sonar_xtf --decrire
<journal> [--csv <fichier>]` (ce qu'OpenBathy lit d'un journal ; pour un JSF, en plus, relevé brut des messages et
des champs de navigation), `--comparer <A> <B>` (deux journaux d'un même levé :
pings appariés par l'heure, mosaïques sur une grille commune), `tools/xtf_check.py` (XTF lu par pyxtf, installé à
part, comparé ping par ping).

`tests/libs/test_sonar_ping.cpp` (essai CTest `sonar_ping`, T19c) : trames écrites puis relues ; découpage identique
tout d'un coup, octet par octet et par morceaux au hasard ; flux abîmé (parasites, somme fausse, trame coupée au
milieu et en fin de flux, longueur abîmée cachant 20 trames valides, message inconnu, message connu de taille
fausse) : trames intactes toutes retrouvées, compteurs exacts, vérification coupée ; flux abîmé au hasard ; Ping 1D
(distance + profil, distance seule, sans fond, désaccord, `distance_simple`, `PingBottom` sur le profil) ; Omniscan
(bords réunis octet par octet, bord manquant, échelles différentes, points 8 bits, bord par le cap, 8 bits reçus pour
16 annoncés : illisible ; 400 pings placés par `LiveSideScan`) ; copies **simulées** de HydroSim
(`tests/libs/data/sonar/simule_ping1d_t19c.bin`, `simule_omniscan450_t19c.bin`) : chaque trame comparée champ par
champ à `hydrosim_ping_t19c.tsv` (champs relus par l'encodeur de HydroSim, vérité : distance = `measured_m` de
`truth_depth.csv` au mm près, heure du ping), données marquées simulées, `PingBottom` sur les 120 profils ; débit.
`tools/make_t19c_data.py` fabrique ces copies (exécution réduite du set `essai_ping_cibles`, 12 s, sorties réseau
remplacées par des fichiers ; HydroSim non modifié) ; essai CTest `sonar_ping_hydrosim` (inscrit seulement si le
Python de HydroSim 0.9.5 est trouvé, comme `sonar_sllib`) : données refaites identiques octet pour octet et relues par
`test_sonar_ping --compare`.

`tests/libs/test_sonar_data.cpp` (essais CTest `sonar_data_t19d`, `sonar_data_t19e`, sans HydroSim) : contrôle des
données d'essai rangées pour T19d et T19e (`tests/libs/data/sonar/t19d/`, `t19e/`, voir leur LISEZMOI) : flux Ping 1D,
Omniscan et NMEA relus (trames justes, données simulées, un ping par ligne de vérité, distance = `measured_m` au mm,
heure des pings = vérité, pings sans fond de l'aération du set, cibles vues à leur portée oblique vraie, au moins
10 échos par cible pour T19d) ; journal `.sl2` (pings, durée, heure du premier
ping, position de l'écran, épave, roche et bloc vus avec leur ombre).

T19d (`tests/libs/test_sonar.cpp`, `TestEchogram`) : les 200 pings du journal synthétique donnés un par un à
`LiveEchogram` → mêmes voies et **même image** que `RenderEchogram` (vue entière et zoom) ; ping plus ancien, vide,
d'échelle nulle refusés ; mémoire de 50 pings : 150 oubliés, une deuxième voie plus grande que la mémoire garde son
ping. Essai de bout en bout dans HydroBridge : `hydrobridge_open_sonar` (données de `t19d`, voir
`docs/hydrobridge/taches/T19-v3.md`).

## Suite (V2)

Plan et découpage : tâche T14, section « Plan ». En bref : lecteur unique `SonarLog` ping par ping (T14b, fait),
recalage journal ↔ navigation (T14c, fait), mosaïque avec la navigation de HydroBridge (T14d, fait), tuiles `tiles` vers
BathyView (T14e, fait), attributs de fond `bi`, `e1`, `e2` (T14f, fait), échogramme (T14g, fait), curseur partagé
avec la carte de BathyView (T16, fait : `EchoNearestPosition`). V3 (tâche T19) : mosaïque au fil des pings (T19a,
fait), tuiles de la mosaïque en direct (T19b, fait : `LiveTiles`), Humminbird et Garmin (T19f, fait), XTF et JSF (T19g,
fait), protocole Ping (T19c, fait : `PingProtocol`), sonars ouverts en direct (T19d, fait : `EchoBottom`,
`RenderEchogramPings`, `LiveEchogram` ; le reste est dans HydroBridge : recette « direct » 0.12, `OpenSonar`).
