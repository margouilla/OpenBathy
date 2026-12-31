# Journal des modifications / Changelog

## Non publié

### 2026-12-31 — GeoTIFF en réels de 32 bits (T22, A-VALIDER Q83)

- `geo` : `WriteGeoTiffTiles` (tuiles de 256 × 256 au fil de l'eau, Deflate et prédicteur 3, plusieurs bandes, système
  projeté, métadonnées de GDAL, BigTIFF au-delà de 4 Gio, tuiles vides partagées).
- `util` : `CommitFile`, fin de `WriteFileReplace`, aussi pour un fichier écrit par morceaux.

### 2026-12-25 — texture dans les classes de fond (A-VALIDER Q75)

- `sonar` : `SeabedLevels::across` et `along`, `SeabedMapOptions::textureWeight`, `SeabedClass::texture`,
  `SeabedTextureKey` ; classes d'après le niveau et la texture du latéral, chacun rapporté à son bruit.

### 2026-12-24 — classes de fond (T19i, A-VALIDER Q73)

- `sonar` : `SeabedClasses` (`ReadSeabedLevels`, `ClassifySeabed`, `KMeans1D`, `EnlargeSeabedRaster`) ;
  `SeabedMap::uniform` et `depthVaries` (avertissements, Q74).
- `c2` : nature `classes` de `status.products` (contrat v0.27), `SeabedColors.h`. `Client` : un produit retiré puis
  revenu à l'identique est de nouveau reçu (ses tuiles étaient prises pour des doublons).
- `geo` : `GeoRaster8::description` (balise 270 du GeoTIFF).

### 2026-12-24 — recherche d'objets et contact depuis la carte (T19k, A-VALIDER Q72)

- `sonar` : `TargetDetect` (`FindTargets` : écho suivi d'une ombre), `EchoSwathPasses` (passages sur un point).
- `c2` : `contact_at`, `contact_at_ok` (contrat v0.26), `Client::requestContactAt`.

### 2026-12-24 — `sonar` : `e2` sur au moins 4 échantillons (suite de HS-4)

- `PingBottom` : fenêtre du 2ᵉ écho d'au moins 4 échantillons (`e2WindowMinSamples`). Profil grossier (Ping 1D à 35 m,
  17,5 cm) : plus de `e2` nul, dispersion réduite. Inchangé sous 7,5 cm par échantillon.

### 2026-12-23 — exports pour la recherche (T19h)

- `c2` : `ContactExport.h`, contacts en GPX (repris de HydroBridge) et en GeoJSON (anneaux fermés, antihoraires ; contour
  qui se croise remis en polygone simple).
- `util` : `Time.h` (heures UTC ISO 8601, écriture et lecture), `SimulationName` (repris de HydroBridge).

### 2026-12-22 — contour des contacts (suite de T19e, A-VALIDER Q70 b)

- `c2` : champ facultatif `outline` d'un contact (3 à 64 sommets [lat, lon], contrôlés à la lecture ; contrat v0.25).
- `sonar` : `FootprintOfOutline` (centre de la surface, surface, longueur, largeur et cap du plus petit rectangle).

### 2026-12-22 — contacts (T19e, A-VALIDER Q69)

- `c2` : message `contacts` (ajout ou modification, suppression, vignette PNG jointe et contrôlée), `fetch` et
  `resume` des contacts, `status.products` des contacts ; client : `takeContacts`, `fetchContacts` (contrat v0.24).
- `sonar` : `Contact` (hauteur du sonar au-dessus du fond, position d'un point de l'image, hauteur par l'ombre,
  vignette tirée des tuiles de la mosaïque, trous du découpage comblés), `EchoRouteHeading`, `LiveEchogram::Around`.
- `util` : `DecodePngIndexed` (PNG à couleurs indexées relu et contrôlé : CRC, zlib, taille).

*English* — `contacts` message with PNG thumbnails, fetch and resume; contact position, height by the shadow and
thumbnail in `sonar`; indexed PNG decoder in `util`.

### 2026-12-21 — `sonar` : `e2` juste sur un profil grossier (A-VALIDER Q68)

- `PingBottom` : les fenêtres du 2ᵉ écho ne sont plus plus fines que les échantillons (`e2LeadMinSamples` 1,
  `e2BaseMinSamples` 3). Avec les 200 points du Ping 1D sur 35 m (17,5 cm par échantillon), le niveau de base tombait
  sur le début du 2ᵉ écho : `e2` nul sur 23 % des pings de l'essai, 0,2 % maintenant. Inchangé sous 5 cm par
  échantillon (ouverture) et 8,3 cm (base) : journaux de sondeurs.
- Données de T19d refaites avec HydroSim 0.9.16 (portée du Ping 1D 35 m) ; dureté vraie du fond ajoutée.

*English* — `PingBottom`: second-echo windows are never finer than the samples; `e2` was zero for 23 % of Ping 1D
pings at 35 m range (0.2 % now). T19d test data regenerated with a 35 m Ping 1D range and true bottom hardness.

### 2026-12-19 — `sonar` : données d'essai de T19d refaites (A-VALIDER Q60 g)

- Essais seulement. `sonar_data_t19d` contrôle les données refaites (fenêtre de 190 à 680 s, Omniscan à 10 pings/s,
  au moins 10 échos par cible, pings sans fond du Ping 1D : distance 0 et confiance 0, à l'aération de la vérité).

*English* — Tests only: `sonar_data_t19d` checks the regenerated T19d data (longer window, 10 pings/s, at least 10
echoes per target, Ping 1D no-bottom pings).

### 2026-12-12 — `sonar` : journaux XTF et EdgeTech JSF (T19g)

- `SonarLog` lit les journaux **XTF** (eXtended Triton Format) et **EdgeTech JSF** (reconnus par leur contenu ;
  `IsSonarLogFile` accepte `.xtf`, `.jsf`) derrière la même interface : heure, position, cap, vitesse, température,
  hauteur au-dessus du fond, fréquence, portée ; paires latérales réunies en voie 5, autres voies à part ;
  échantillons de 1 à 4 octets (entiers, flottants, flottants IBM, complexes) ramenés à 8 bits par une échelle
  logarithmique et une référence automatique (`SetLevelOffset`, `LevelOffset`, `kLevelAuto`). Ni l'un ni l'autre
  format n'a de somme de contrôle : marques et tailles contrôlées, lecture arrêtée au premier paquet abîmé, avec
  l'octet (`EndDetail`) ; remarques (`Notes`) pour une voie de format inconnu, des coordonnées projetées, un ping
  sans l'autre bord, des messages de format propriétaire. Recalage, mosaïque, mosaïque au fil des pings et
  échogramme inchangés.
- JSF écrit d'après la description publique d'EdgeTech (0023492 rév. S) ; XTF d'après les champs relevés dans pyxtf
  (MIT), la spécification de Triton n'ayant pas pu être lue ; aucun code repris. Hypothèses : `docs/DECISIONS.md`.
- Essai `sonar_xtf` (journaux **simulés** écrits par l'essai, `tests/libs/sonar_xtf_synth.h`) : champs, voies,
  échantillons, fichiers abîmés ; mosaïque identique bit pour bit à celle du même jeu de pings écrit en `.sl2`.
- Tables anglaise et russe des nouveaux messages ; « Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin
  RSD, XTF, EdgeTech JSF) » (A-VALIDER Q61 a).
- Aides aux essais en local : `test_sonar_xtf --decrire` / `--comparer`, `tools/xtf_check.py` (lecture croisée avec
  pyxtf, installé à part) ; guide `docs/hydrobridge/taches/T19g-essais-locaux.md`.
- Premiers vrais fichiers (2026-12-13, en local) : un XTF lu comme par pyxtf ; un JSF lu jusqu'au bout mais sans
  navigation. `--decrire` donne pour un JSF un relevé brut des messages ; sous Windows, accents justes dans la console.
- `test_sonar_xtf --comparer` apparie les pings malgré un décalage d'heure et compare les échantillons bord par bord
  (bâbord à l'envers signalé) ; `--decrire` dit si la colonne d'eau est au centre des deux bords (sens du bâbord).

### 2026-12-12 — données d'essai de T19d et T19e (préparation du cloud)

- Données **SIMULÉES** rangées : `tests/libs/data/sonar/t19d/` (flux Ping 1D, Omniscan 450 SS et NMEA 0183 du set
  `essai_ping_cibles` réduit, heure de chaque écriture, vérité) et `t19e/` (journal `.sl2` latéral du set de T14d,
  cibles et échos vrais) ; LISEZMOI avec version de HydroSim et empreintes SHA-256 ; outils
  `tools/make_t19d_data.py`, `tools/make_t19e_data.py`.
- Essais `sonar_data_t19d`, `sonar_data_t19e` : données relues et comparées à leur vérité, sans HydroSim.

### 2026-12-12 — `sonar` : protocole Ping de Blue Robotics (T19c)

- **`PingProtocol.h`** : `PingFramer` (découpage d'un flux en trames « BR » : resynchronisation, longueur aberrante,
  somme de contrôle vérifiée par défaut, octets perdus et trames coupées comptés ; résultat indépendant du découpage
  en lectures ; chaque octet rendu une fois), lecture des messages (`ascii_text`, `device_information`,
  `protocol_version`, Ping 1D `distance_simple` 1211, `distance` 1212, `profile` 1300 ; Omniscan 450 `os_ping_params`
  2197, `os_mono_profile` 2198), `PingDecoder` (pings : `PingEcho` pour le sondeur, forme de `PingBottom` ;
  `PingSideScan` pour le latéral, bords réunis comme la voie 5 des journaux, `ToLive` → `LivePing`), `PingStream`.
  Message inconnu : compté, non interprété. Hypothèses de HydroSim réglables (`PingDecoderOptions` : points u16 ou u8,
  bord par la voie ou par le cap du transducteur).
- Écrit d'après la description publique du protocole ; rien de `ping-protocol` ni de `ping-cpp` (sans licence).
- Essais `sonar_ping` (trames abîmées, flux abîmé au hasard : 100 % des trames intactes retrouvées ; copies HydroSim
  comparées champ par champ ; débit) et `sonar_ping_hydrosim` (avec HydroSim) ; `tools/make_t19c_data.py`.

### 2026-12-11 — `sonar` : journaux Humminbird et Garmin (T19f)

- **`sonar` `SonarLog`** lit les journaux **Humminbird** (`.DAT` + dossier des `.SON` / `.IDX` ; 9xx, Helix, Solix,
  Onix ; coordonnées Mercator Humminbird ; voies B000 à B004, bords latéraux réunis) et **Garmin `.RSD`**
  (« varstruct », CRC-32 vérifiés par défaut, `SetVerifyChecksums`) derrière la même interface : `Kind`, `Variant`,
  `DataFiles`, `EndDetail`, `Notes`, `Header` (entête d'origine, champs inconnus compris) ; trame : `posCode`,
  `freqHz`, bords latéraux (`split`, `sideFile`, `sideData`, `sideSamples`) ; fins `kBadChecksum`, `kBadRecord`.
  Fonctions `PositionLon` / `PositionLat`, `IsHumminbirdDat`, `SonarLogFiles`, `SonarLogSize`, `SonarLogSha256`.
- `SideScan`, `LogDepths`, `Echogram` passent par ces fonctions (positions, échantillons, fréquence exacte) ;
  `IsSonarLogFile` reconnaît `.rsd` et le `.dat` Humminbird. `.sl2` / `.sl3` : empreintes T14a, T14d, T14g
  inchangées.
- Essais : journaux de contrôle simulés (quatre variantes, `.RSD`), journaux abîmés, traitements ;
  `tools/sonarlog_check.py` compare chaque champ aux lecteurs de HydroSim ; `tools/make_t19f_data.py`. Lecture :
  130 000 pings latéraux/s (Humminbird), 250 000 (`.RSD`).

### 2026-12-11 — `sonar` : tuiles de la mosaïque en direct (T19b)

- **`sonar` `LiveTiles`** : `MosaicBlockTiles` (tuiles Web Mercator touchées par des blocs changés, recalculées en
  entier), `MosaicGridOf` (grille et niveau natif d'une emprise).
- **`sonar` `SideScan`** : `MosaicExtentOf`, `MosaicGridSteps`, `MosaicRegionToRaster` (image d'un rectangle de la
  mosaïque) ; `MosaicToRaster` l'appelle sur l'emprise, sans changement de résultat (empreintes T14a, T14d inchangées).

### 2026-12-11 — `sonar` : mosaïque au fil des pings (T19a)

- **`sonar` `LiveSideScan`** : mosaïque de sonar latéral calculée ping par ping (`Push`, `Finish`), égalisation sur
  une fenêtre de pings passés (150 par défaut, retard de 13 pings), blocs réglés (`TakeSettled`), étirement
  (`Stretch`), mémoire bornée ; `LivePingOf` (ping d'une trame de journal, relecture).
- **`sonar` `SideScan`** : étapes de `BuildSideScanMosaic` partagées avec `LiveSideScan` (en-tête interne
  `SideScanCore`), sans changement de résultat (empreintes T14a, T14d, T14g inchangées).
- Essai `sonar_live` (journaux synthétiques et journal HydroSim simulé : identité avec le post-traitement, écarts de
  l'égalisation causale, blocs réglés, temps par ping).

### 2026-12-10 — `c2`, `sonar` : curseur partagé (T16)

- **`c2`** : messages `cursor` (`Cursor`, `WriteCursorFields` : mêmes champs pour la réponse `sonar_cursor` de la
  page) et `cursor_at` (`CursorAt`), champ `reason` de `error` ; contrat C2 v0.20. Client : abonnement « cursor »,
  dernier curseur gardé dans la vue (oublié à la déconnexion), `requestCursorAt` et sa réponse (curseur ou erreur,
  temps aller-retour). `status` d'un service au repos sans session accepté (le client restait « en connexion »
  devant un HydroBridge qui n'avait encore rien enregistré).
- **`sonar`** : `EchoNearestPosition` (point d'une route de pings le plus proche d'une position, rayon maximal,
  antiméridien).
- Essais `c2` et `sonar` complétés.

### 2026-12-10 — `sonar`, `util` : échogramme (T14g)

- **`sonar` `Echogram`** : `RenderEchogram` (image en indices d'un intervalle de temps d'une voie, à la taille
  demandée : maximum d'au plus 4 pings par colonne, ping le plus proche en vue rapprochée, fond de l'écran et fond
  lu sur l'image en traits fins, latéral bâbord négatif), `EchogramChannels`, `EchoNearestFrame`, palettes grise,
  ambre et nuit (`EchoPaletteRgb`).
- **`util` `Png`** : `EncodePngIndexed` (PNG indexé 8 bits, filtre « Sub », zlib de miniz).
- Essai `sonar` complété (journal synthétique, journal HydroSim, empreintes des images sur les deux familles
  d'arrondis, PNG relu par un décodage indépendant).

### 2026-12-09 — `sonar` : attributs de fond (T14f)

- **`BottomAttributes`** : `ReadBottomAttributes` (voies primaire et DownScan d'un journal), `PingBottom` (un ping),
  `NormalizeByDepth` : fond lu sur l'image (saut de PersonalDepth puis front à mi-hauteur) contrôlé par la
  profondeur de l'écran ; `bi` (dB), `e1` (énergie du 1er écho moins le plancher de la colonne d'eau), `e2`
  (2e écho vers deux fois le fond, au-dessus de sa base) ; DownScan : `bi` seul ; normalisation selon la profondeur
  (`depth_slope` : pente par blocs de pings, appliquée si significative), valeurs brutes gardées.
  **`PickStepIndex`** : saut de la colonne d'eau au fond, partagé avec la hauteur de la mosaïque (`SideScan`,
  résultat inchangé, empreintes T14a identiques).
- **`Navigation`** : `LeverArmDown` (composante verticale du bras de levier tourné par l'assiette).
- Essai `sonar` complété (fonds dur et meuble synthétiques, pente injectée, refus) ; `test_sonar --bottom <journal>`
  (attributs ping par ping).

### 2026-12-09 — `c2`, `geo`, `net` : tuiles d'imagerie (T14e)

- **`c2`** : messages **`tiles`** (`Tiles`, `TileRef`) et **binaires joints** (`EncodeBinary`, `DecodeBinary` :
  entête petit-boutien de 8 octets, octet par octet), tuiles zlib (`CompressTile`, `InflateTile` : adler32,
  exactement 65 536 octets), `TileInBox` ; `status.products` (`StatusProduct`) ; `fetch` de tuiles (produit,
  emprise) ; `hello` `resume.tiles` ; `kMaxTilesPerMessage` = 64. Client du direct : tuiles reçues et contrôlées,
  gardées compressées jusqu'à `takeTiles` ; trou de `seq` → `fetch` de l'emprise du produit ; erreur de protocole
  (binaire inattendu, incomplet, illisible, texte avant la fin des binaires) → connexion fermée, reprise par
  `resume.tiles` ; produit recalculé (`rev`) redemandé depuis le seq 1. Dépend maintenant de `geo`.
- **`geo`** : **`ReadGeoTiff8`** / `DecodeGeoTiff8` (relecture stricte des GeoTIFF écrits par `EncodeGeoTiff8`) ;
  `RasterTiles.h` : **`TileRaster8`** (image 8 bits → tuiles Web Mercator du niveau natif, règle des points de
  l'import d'imagerie de BathyView), `GroundOf` (niveau natif, pas au sol), `RasterDataBounds`, étirement 2–98 %
  (`RasterStretch`, `Stretch2to98` et l'échantillonnage de BathyView).
- **`net`** : `WsServer::sendAll` (plusieurs messages mis dans la file d'un client d'un seul coup : un message et
  ses binaires joints ne sont jamais séparés).
- Essais `c2` et `geo` complétés.

### 2026-12-07 — `geo` (nouvelle) et `sonar` : mosaïque avec une navigation donnée, GeoTIFF (T14d)

- **`libs/geo`** (`bathycore::geo`, nouvelle, sans wxWidgets) : `WebMerc.h` (tuiles Web Mercator, reprises telles
  quelles de BathyView, qui les prend maintenant ici) ; `GeoTiffWriter.h` : **`WriteGeoTiff8`** /
  `EncodeGeoTiff8`, image 8 bits (`GeoRaster8`) en GeoTIFF classique petit-boutien, emprise en degrés WGS84
  (EPSG:4326, pixel = surface), valeur sans donnée (`GDAL_NODATA`), bandes de 64 Kio, écrit octet par octet et
  ouvert par `libs/util` (fichier temporaire puis renommage).
- `sonar/Navigation.h` : **`PingNavigation`** (position, cap, roulis et tangage à l'heure d'un ping) ;
  `LogNavigation` (navigation du journal, comme avant) ; **`TrackNavigation`** (piste donnée, heure du journal
  ramenée à l'heure GNSS par un `TimeAlignResult`, interpolation sans extrapolation ni saut d'un trou) ;
  **`LeverArmNE`** (bras de levier tourné par cap, tangage, roulis : R = Rz·Ry·Rx, roulis positif tribord en bas,
  comme HydroSim).
- `SideScan.h` : `SideScanOptions::nav`, `lever`, `placePing`, `keepTrack` ; navigation donnée : cap compas
  (sinon route), bras de levier du transducteur ; `SideScanInfo` : `navigation`, `navMissing`,
  `headingFromTrack`, `attitudeMissing`, `track` (position du transducteur de chaque ping) ; **`MosaicToRaster`**
  (image 8 bits de la mosaïque : étirement ramené aux niveaux 1 à 255, 0 = vide). Sans navigation donnée ou avec
  la navigation du journal : résultats identiques à avant (empreintes T14a inchangées).

### 2026-12-07 — `sonar` : recalage de l'heure d'un journal sur une navigation (T14c)

- `TimeAlign.h` : **`AlignLogTime`** donne le décalage et la dérive entre l'heure d'un journal `.sl2` / `.sl3` et
  l'heure GNSS d'une navigation de référence (`RefNavPoint`) et de séries de profondeurs (`RefDepthSeries`) :
  méthodes profondeurs, route, heure du journal, repli sur la navigation du journal ; décalage imposé (`forced`) ;
  qualité (`u95S`, `scatterS`), essais (`AlignTrial`) et avertissements (`AlignNote`, textes par `util::Tr`).
  **`ReadLogPings`** : pings d'une voie (primaire, sinon DownScan, sinon secondaire) avec heure, profondeur et
  position. Ne dépend ni de wxWidgets ni de HydroBridge.
- Essais `sonar` : scène synthétique (profondeurs sur une heure avec dérive, route, date inconnue, navire immobile,
  repli, décalage imposé) ; empreintes T14a inchangées.

### 2026-12-07 — `sonar` : lecteur unique `SonarLog`, ping par ping (T14b)

- `SonarLog.h` : **`SonarLog`** lit les journaux `.sl2` et `.sl3` trame par trame (`Next`), avec un index de toutes
  les trames (`BuildIndex`, `Frames`, `Channels`, `ChannelFrames`) et l'accès par heure (`Nearest`) ;
  **`SonarFrame`** donne tous les champs connus : voie du journal et code de voie C2 (`ChanCode` : 0 à 5, autres
  → 255), n° de trame, limites haute et basse, fréquence (`FreqKHzOfCode`), date, profondeur, quille (SL2),
  vitesses GPS et surface, température, position (Mercator Lowrance et degrés), route, altitude, cap, drapeaux,
  heure relative, échantillons (`Samples`) ; heure absolue `UtcUs` (date de la 1re trame + heure relative).
  Valeurs brutes dans leurs unités (pieds, nœuds) et méthodes en SI. Champs lus octet par octet, petit-boutiens.
- Fin de lecture expliquée (`End` : fin, trame coupée, taille ou position de trame fausse, lecture impossible) ;
  une dernière trame coupée est rendue marquée `truncated`.
- `ReadSonarLogSamples` et `BuildSideScanMosaic` lisent par `SonarLog` ; les deux anciens lecteurs sont retirés.
  Résultats identiques (empreintes T14a inchangées). Seul changement : `.sl3`, l'entête de trame minimal est de
  128 octets pour les deux (le sonar latéral s'arrêtait à une trame de moins de 168 octets).
- Essais : `sonar` (champs, ping par ping, index, heure, journaux coupés ou abîmés, voie inconnue, entête SL3
  court, journaux HydroSim) ; `sonar_sllib` (`tools/sonarlog_check.py`) : chaque champ de chaque trame comparé à
  `sllib` sur des journaux HydroSim (`.sl2` versions 0 et 1, `.sl3`, copies coupées), lancé quand l'environnement
  de HydroSim est trouvé (`OPENBATHY_HYDROSIM` ou dossier voisin du dépôt).

### 2026-12-07 — `sonar` : journaux d'écran `.sl2` / `.sl3` repris de BathyView (T14a)

- Nouvelle bibliothèque **`bathycore::sonar`** (`libs/sonar`, dépend de `util`), reprise **à l'identique** du code
  de BathyView (lui-même venu de PersonalDepth) ; seuls changent l'espace de noms, la traduction des messages
  (`util::Tr`) et la taille du fichier (`util::FileSize`) :
  - `LogDepths.h` : `ReadSonarLogSamples`, `TrackSample`, `TrackInfo` (profondeurs d'un journal, une voie gardée,
    médiane par position GPS) ;
  - `SideScan.h` : `IsSonarLogFile`, `SideScanOptions`, `SideScanInfo`, `SideScanMosaic`, `BuildSideScanMosaic`,
    `EstimateSideScanOffset` (mosaïque de sonar latéral, décalage sonde / antenne).
- Restent dans BathyView : `ImportSideScan` (versement dans la base `.pdi`), `EstimateTrackOffset` (s'appuie sur la
  triangulation de BathyView), la lecture GPX et `LoadTrack`.
- Essai **`sonar`** (`tests/libs/test_sonar.cpp`) : essais sonar repris de BathyView, empreintes SHA-256 des
  résultats (mosaïque pixel pour pixel, résumé, décalages, sondes) **identiques à celles relevées avec le code
  de BathyView avant le déplacement** (MSVC x86 et x64, GCC et Clang x86_64 ; les autres plateformes arrondissent
  autrement et ne les comparent pas), journaux HydroSim simulés (`tests/libs/data/sonar/`, pings comptés comme
  `hydrosim sonarlog`), messages traduits. Journaux synthétiques communs à BathyView : `tests/libs/sonar_synth.h`.

### 2026-12-04 — `c2` : `LiveSounding::tvu` (recette 0.9)

- `c2` : `LiveSounding` garde `tvu` (incertitude verticale, NaN inconnue), lue dans la colonne `tvu` du message
  `soundings` (contrat C2 v0.15) ; aucun changement de format.

### 2026-12-04 — `model`, `c2` : incertitude horizontale `thu` (T11b)

- `model` : `Sounding::thu`, bit 7 du masque (`mask::kThu`), enregistrement de 56 octets (`thu` en float32 à
  l'octet 52, contrat C2 v0.13 § 6) ; les fichiers de 36, 52 et 60 octets restent lus ; nouveau fichier de
  référence `tests/libs/data/ref_56.hbj`, relu aussi par `tools/hbj.py` (essai croisé).
- `c2` : colonne facultative `thu` du message `soundings` (m, au mm ; `null` = inconnue), lue et écrite ;
  `LiveSounding::thu` ; `SessionFetch` demande `thu` dans le `.hbj` reconstitué. Protocole 2.0 inchangé.

### 2026-12-02 — `c2` : sources des corrections navire dans `status` (T08)

- `c2` : `Status::nav` (`StatusNav`, `StatusNavSource`) — champ `nav` du message `status` (contrat C2 v0.8 § 4.3) :
  sources de cap, d'assiette et de pilonnement (connexion, phrase, variante de `$PASHR`, cadence) et
  `pashr_variant_missing` ; écrit seulement s'il est connu, relu s'il est présent. Ajout compatible (protocole
  2.0) : BathyView l'ignore.
- `model` : correction de `IsHbjFollower` — un premier journal dont la session commence par 8 chiffres
  (« …_96710994.hbj ») était pris pour un journal suivant ; un suivant est désormais « …_<n>.hbj », n de 2 à 999999
  sans zéro en tête.

### 2026-12-01 — `c2` : session entière redemandée ; `model` : journaux suivants (T07b)

- `c2` : `FetchSessionToHbj` (`SessionFetch.h`) — toutes les sondes d'une session redemandées sur une connexion à
  part (le client du direct continue) et écrites au fil de l'eau dans un `.hbj` : `hello` avec `resume` de la
  session sans flux, puis un `fetch` sans sondes dont le `fetch_end` marque la fin du rattrapage ; contrôles : `seq`
  sans trou par flux, nombre reçu au moins égal à `journal.records` ; résultat `Ok`, `NotServed` (autre session,
  service injoignable), `Incomplete`, `Failed`, `Cancelled` ; journal effacé sauf réussite. Positions au 1e-8 °,
  profondeurs au mm (précision des messages C2) ; champs tvu et fix gardés (36 octets par sonde).
- `model` : `HbjWithFollowers` et `IsHbjFollower` (« x.hbj », « x_2.hbj »…) repris de la ligne de commande de
  HydroBridge (T06), qui s'en sert désormais : la règle sert aussi à BathyView.
- Essai `hydrobridge_ws` : session terminée redemandée en entier (mêmes sondes que le journal du service, aux
  arrondis des messages près), autre session refusée sans fichier laissé.

### 2026-12-01 — `c2` : sondes numérotées et reprise d'une session connue (T07a)

- `Client::copyReceived` : sondes de la session à partir d'un numéro d'arrivée (doublons exclus ; stable quand les
  plus anciennes sont retirées de la mémoire ou effacées), avec la session et le nombre de sondes manquées.
- `ClientOptions::resumeSession` : premier `hello` avec `resume` de cette session, sans flux (le service renvoie
  toute la session depuis le `seq` 1, contrat § 4.2) ; ignoré par le service s'il en est à une autre session.
- Essai `c2` : numérotation, sondes retirées comptées, nouvelle session, `hello` de reprise.

### 2026-11-30 — `util` et `net` pour le service autonome de HydroBridge (T05a)

- `util` : `ReadWholeFile`, `WriteFileReplace` (fichier temporaire écrit sur le support puis remplacement d'un
  coup : jamais de fichier à moitié écrit) dans `FileOpen.h` ; `Format` (`{0}`, `{1}`… dans un modèle déjà
  traduit) dans `Text.h`.
- `net` : `WsServer` sert aussi des **pages HTTP** sur le port de la WebSocket (`Options::http` : gestionnaire de
  l'appelant, contenus en mémoire, aucun fichier ouvert par CivetWeb) ; `Handlers::onOpen` reçoit `WsPeer`
  (adresse, en-têtes `Origin` et `Host`) au lieu du seul texte de l'adresse.
- Essais : `util` (lecture et remplacement sur chemin accentué, `Format`), `c2` (page, `HEAD`, 404, `/v2` sans
  poignée de main, en-têtes vus par le serveur).

### 2026-11-29 — `net` et `c2` : WebSocket et messages du contrat C2 (session 4)

- `bathycore::net` (`net/include/bathycore/net/WebSocket.h`) : `WsServer` (écoute, un chemin WebSocket, une file
  et un fil d'envoi par client, file bornée : client trop lent fermé ; fermeture après les messages en file) et
  `WsClient` (sondage TCP borné avant la poignée de main, messages fragmentés recollés, fermeture en ≤ 2 s), sur
  **CivetWeb 1.16** (`deps/civetweb-1.16/`, MIT) compilé sans TLS, sans CGI, **sans aucun accès aux fichiers**
  (`NO_FILESYSTEMS` ; messages d'erreur et journal d'accès : `net/src/civetweb_ext/`) et sans symbole exporté.
- `bathycore::c2` (`c2/include/bathycore/c2/`) : `Messages.h` — écriture et lecture des messages `hello`,
  `status`, `soundings` (colonnes facultatives, `null`), `journal`, `session_end`, `fetch`, `fetch_end`, `error` ;
  refus d'un lot sans `zref`, de colonnes de longueurs différentes, d'un `dt` décroissant ; majeure de `proto`
  inconnue signalée ; passage lot ↔ `model::Sounding`. `Client.h` — client du direct (fil à lui, reconnexion
  toutes les 5 s, `resume`, `fetch` sur trou de `seq`, lots en double écartés, trous restés après `fetch_end`
  comptés perdus, nouvelle session, version incompatible, mémoire bornée).
- Essai `c2` (`tests/libs/test_c2.cpp`) : aller-retour des messages, refus, WebSocket en local (texte, binaire de
  3 Mio, fermeture par le serveur, chemin inconnu, personne à l'écoute), client face à un faux HydroBridge.

### 2026-11-29 — essai `exports` sous Clang

- Le plugin d'essai A (`tests/libs/plugin/plugin_a.cpp`) est compilé en symboles cachés, comme un vrai plugin :
  sous Clang (Linux), le destructeur de `std::vector<bathycore::util::ArchiveEntry>` instancié dans le plugin
  lui-même ressortait et faisait échouer l'essai (vu sous WSL Debian, Clang 19 ; la CI n'a pas de Clang Linux).
  Aucun changement de `libs/`.

### 2026-11-29 — `util` : apports pour le passage de BathyView sur `libs/`

- `FileOpen.h` : `OpenIn` / `OpenOut` (flux C++ sur un chemin UTF-8), `U8Path`, `FileSize` (64 bits, -1 si
  absent), `FileMTime` (0 si absent), `RemoveFile` ; repris de `pd::FileUtil` de BathyView (comportement
  inchangé), qui est retiré.
- `Number.h` : `ParseNumberAt` (lecture en flux, avance le pointeur) et `IsNumberSep` deviennent publics :
  l'analyseur rapide des fichiers texte de BathyView (`PointCloud`) s'en sert au lieu de sa copie.
- Essais `util` : taille, date, effacement et flux sur un chemin accentué ; lecture en flux de nombres.
- Rien ne change dans l'existant.

### 2026-11-29 — `util` : écriture JSON et UUID (pour T03)

- `bathycore::util::JsonWriter` (`JsonWriter.h`) : écriture JSON compacte (objets, tableaux, textes échappés,
  entiers 64 bits, booléens, réels sans dépendre de la locale, non finis écrits `null`), contrôle d'emploi
  (`ok()`) ; essai : relecture par `Json::Parse`, locale à virgule décimale.
- `bathycore::util::Uuid` (`Uuid.h`) : UUID v4 tiré au hasard, texte, lecture ; essai : 10 000 tirages distincts.
- Rien ne change dans l'existant.

### 2026-11-28 — Passage dans OpenBathy (architecture OpenBathy v0.1, § 8, étapes 1 à 3)

- Dépôt `bathycore` repris avec son historique dans `margouilla/OpenBathy` : `libs/util`, `libs/model`,
  `tests/libs/`, `tools/`, `docs/libs/` ; `deps/` inchangé (MCAP de HydroBridge ajouté, empreintes notées).
- Plus de sous-module ni d'étiquette propre : une seule version du dépôt. La v0.2.0 ci-dessous, jamais
  étiquetée dans `bathycore`, est finie ici (contrôles par défaut, 7z > 4 Gio, symboles cachés de `model`,
  essai `exports`) et vérifiée par la CI d'OpenBathy.
- CMake : construit depuis la racine (`OPENBATHY_LIBS_TESTS`, `OPENBATHY_REQUIRE_PYTHON` remplacent
  `BATHYCORE_BUILD_TESTS`, `BATHYCORE_REQUIRE_PYTHON`) ; espace de noms et cibles `bathycore::` gardés.

## v0.2.0 — 2026-11-28

Apports de PersonalDepth à `util` (D12, D13) : nombres, JSON, SHA-256, zlib, archives zip / 7z, code tiers
`deps/`. Format `.hbj` et API de `model` inchangés.

### 2026-11-28 — PersonalDepth : contrôles par défaut, essais 7z > 4 Gio et exports (demandes de Général)

Suite à la relecture de D13 par « OpenCPN/Général » :
- **Contrôles par défaut** : `ZlibInflate(…, checkAdler = true)` vérifie l'adler32 ; `ExtractArchive(…,
  checkCrc = true)` vérifie le CRC-32 de chaque entrée zip (message « Archive zip : somme de contrôle fausse
  (nom) », fichier non laissé). Option sans contrôle : `false` (comportement d'avant). Les archives 7z sont
  toujours contrôlées par le SDK LZMA. **Changement de comportement** pour les appelants qui passaient par le
  défaut : un flux zlib abîmé est maintenant refusé.
- **`model` cache ses symboles** (`CXX_VISIBILITY_PRESET hidden`, `VISIBILITY_INLINES_HIDDEN`), comme `util` et
  `deps/` ; API et format inchangés.
- Essais :
  - `--gros` : **archive 7z de plus de 4 Gio** écrite par l'essai (méthode « copie », un bloc par fichier,
    CRC ; format vérifié avec `7zr t` de 7-Zip 26.06 sur une petite archive du même écrivain), entête et
    dernière entrée au-delà de 4 Gio relus par le flux `ISeekInStream` posé sur `FileOpen` ;
  - **`exports`** (`tools/check_exports.py`) : le plugin d'essai A (`util` + `model` + `deps/`) n'exporte
    aucun symbole de bathycore, de miniz ni du SDK LZMA (Linux `nm -D`, macOS `nm -gU`, Windows : table d'export
    PE lue directement, seul `bc_plugin_a_check` admis). Contre-essai sans symboles cachés : 151 symboles
    exportés, essai en échec ;
  - zlib : adler32 faux refusé par défaut, accepté sans contrôle ; zip : entrée stockée abîmée refusée par
    défaut, lue sans contrôle.
- `docs/bathycore-util-comparaison-decompression.md` : § 3 mis à jour.

Résultat local : Linux x86_64 (GCC 13), 0 avertissement, 6 essais réussis, `--gros` réussi (fichier 4 Gio,
zip et 7z de 4,3 Gio). Windows x86, i686, arm64, armhf, macOS : par la CI avant l'étiquette.

Questions ouvertes : aucune nouvelle. Pour PersonalDepth (à son passage sur bathycore) : ses appels qui
dépendaient de l'ancien défaut sans contrôle (grilles, GeoTIFF, `.pdtide`) gardent le défaut contrôlé ; ses
essais diront si un de ses fichiers de référence a un adler32 faux.

### 2026-11-27 — PersonalDepth : décompression dans `util`, code tiers `deps/` (D13)

Applique l'architecture générale v0.13 (§ 8.1 « code tiers », D13).

- **`deps/`** : miniz **3.1.2** (MIT, archive officielle `miniz-3.1.2.zip`, version d'un seul tenant) et SDK LZMA
  **26.06** (domaine public, 30 fichiers du décodeur 7z, dossier `C/` de 7-Zip), **sans modification** ; origine,
  commit et SHA-256 dans `deps/README.md`, contrôlés par `tools/check_deps.py` (essai `deps`). Note : la copie
  de miniz de PersonalDepth n'était pas intacte (commentaires retirés, `MZ_FORCEINLINE` changé) ; celle de
  `deps/` est l'originale. Le SDK LZMA de PersonalDepth est identique à 7-Zip 26.06.
- `.gitattributes` : `deps/** -text`, pour que git garde le code tiers octet pour octet (le `LICENSE` de miniz a
  des fins de ligne CRLF ; converties en LF au premier commit, elles faisaient échouer l'essai `deps` sur les
  6 plateformes de la CI).
- Cibles `bathycore_deps_miniz` et `bathycore_deps_lzma` : avertissements du code tiers seuls coupés, symboles
  cachés (`C_VISIBILITY_PRESET hidden`), `MINIZ_NO_STDIO`, `MINIZ_NO_TIME`, `MINIZ_NO_ARCHIVE_APIS`,
  `MINIZ_NO_ZLIB_COMPATIBLE_NAMES` ; `util` les lie en privé et cache aussi ses propres symboles. Le projet
  CMake déclare désormais le langage C.
- **`Zlib.h`** : `ZlibInflate` (mêmes règles que l'ancien `pd::ZlibInflate` ; `checkAdler` en option),
  `ZlibUncompress` (taille exacte, adler32 contrôlé), `ZlibCompress`, `RawInflate`, `Crc32`. Deux défauts de
  miniz neutralisés : entrée épuisée complétée par des zéros (refusée), table de Huffman dégénérée qui produit
  sans fin (plafond de 1 032 octets par octet d'entrée).
- **`Archive.h`** : `DetectArchive`, `ListArchive`, `ExtractArchive`, `SafeEntryName` repris de PersonalDepth ;
  lecture **en flux** par `FileOpen` (plus de lecture de l'archive entière en mémoire), entrées zip décompressées
  par morceaux, **ZIP64** (archives et entrées de plus de 4 Gio, plus de 65 535 entrées), fichier en cours
  effacé en cas d'échec. 7z par un flux `ISeekInStream` posé sur `FileOpen`.
- **`Text.h`** : `SetTranslator` / `Tr` ; messages de `util` en français, traduits par la fonction du module
  (PersonalDepth : `pd::tr`).
- Comparaison avec l'ancien code (question de Général) : `docs/bathycore-util-comparaison-decompression.md`.
  Flux valides : **identiques** (1 309) ; archives : **154 / 155 identiques**, la seule différence étant une
  archive ZIP64 désormais lue.
- Essais : `test_util` (zlib ; 6 archives d'essai simulées sous chemins accentués ; noms dangereux ; archives
  abîmées ; traduction ; `--gros` : archive ZIP64 de 4,3 Gio, entrée au-delà de 4 Gio extraite) ; **`plugins`** :
  un plugin qui embarque `util` chargé après un « plugin » qui exporte de faux miniz / zlib / LZMA, et après un
  plugin lié à la vraie zlib : aucune collision, aucun symbole de `deps/` visible (contre-essai : sans symboles
  cachés, l'essai échoue) ; `deps`. Archives d'essai : `tools/make_archives.py` (`tests/data/archives/`).

Résultat local : Linux x86_64 (GCC 13), 0 avertissement, 5 essais réussis, `--gros` réussi. Windows x86 et
i686 : à vérifier (`build.ps1 -Gros`, CI) ; pas de chaîne 32 bits ici.

Questions ouvertes :
- ~~essai 7z > 4 Gio~~, ~~symboles de `model`~~, ~~adler32 par défaut~~ : tranchés par Général le
  2026-11-28, faits (entrée ci-dessus).

### 2026-11-27 — PersonalDepth : JSON, SHA-256 et nombres dans `util`

Applique l'architecture générale (§ 8.1 : « `util` : … puis JSON, SHA-256, décompression », propriétaire
PersonalDepth pour ces fichiers). Fait sur `v0.1.1`. Code repris à l'identique de `PersonalDepth_pi/src/core` ; seuls l'espace de
noms, les en-têtes et l'ouverture des fichiers changent.

- **`Number.h`** : `ParseNumber(s, decimal, v)`, lecture d'un nombre indépendante de la locale (ancien
  `pd::ParseFieldNumber`). `util` reste sans dépendance.
- **`Json.h`** : `Json` (types, `num`, `integer`, `boolean`, `str`, `[]`, `has`, `members`, `items`, `Parse`) ;
  BOM, `\u` et paires de substitution, 65 niveaux d'imbrication au plus ; messages d'erreur en français.
- **`Sha256.h`** : `Sha256` (`update`, `hex`, `OfString`, `OfFile`) ; `OfFile` ouvre par `OpenUtf8`.
- Essais (`test_util`) : nombres (dont locale française si le système la fournit), JSON (valeurs, erreurs,
  imbrication), SHA-256 (vecteurs FIPS 180-4 dont 1 000 000 « a » par morceaux, fichier à nom accentué).

Résultat local : Linux x86_64 (GCC), 0 avertissement, essais `util`, `model`, `cross_python` réussis.
Windows et 32 bits : à vérifier par la CI.

Questions ouvertes :
- (« OpenCPN/Général ») décompression : demande d'accord pour figer miniz (MIT) et le SDK LZMA (domaine public)
  dans `deps/`.
- (« OpenCPN/HydroBridge », couche fichiers) suggestions sur `OpenUtf8` : `MB_ERR_INVALID_CHARS` (refuser un
  chemin UTF-8 invalide au lieu de le remplacer par U+FFFD), chemins de plus de 260 caractères (`\\?\`), et
  fonctions qui manquent à PersonalDepth pour quitter son `FileUtil` : taille 64 bits, date de modification,
  `std::filesystem::path` depuis l'UTF-8, renommage qui remplace la cible.

## v0.1.1 et v0.1.0 — 2026-11-27

### 2026-11-27 — `v0.1.1` (T02b de HydroBridge) : champ absent et ordre des sondes (G4, G5)

Applique l'architecture v0.9 (§ 3.2, G4, G5) et le contrat C2 v0.4 (§ 6.5, précisions du 2026-11-27).
**Aucun changement de format** : les fichiers `v0.1.0` sont relus à l'identique (vérifié sur les 5 fichiers de
référence de `v0.1.0`, aux sondes non triées).

- **G4 — champ absent** : comportement déjà en place depuis `v0.1.0`, désormais écrit et essayé : bit du masque à 0 ⇒
  inconnu quels que soient les octets ; `fix` et `chan` rendus **255**, flottants NaN, `f_khz` 0. Essai : masque
  sans `fix` ni `chan`, octets 7 et 3 ⇒ 255 et 255 (C++ et Python).
- **G5 — ordre par flux** dans `HbjWriter::append` : `t` croissant ou égal par flux, dans le lot et par rapport à la
  dernière sonde écrite du flux ; flux entremêlés acceptés. Lot refusé en entier (rien n'est écrit), `err` donne le
  flux, l'indice dans le lot et les deux temps. Nouveau : `lastTime(stream)` pour filtrer avant d'écrire. Le
  lecteur ne contrôle pas l'ordre.
- `tools/hbj.py` : même refus à l'écriture (`ValueError`, **même message** que le C++), classe `Writer` par lots,
  `order_violations()`, commande **`check`** ; `write --lot N`. `from-truth` **trie les sondes par `t`** (export de
  post-traitement, § 6.5).
- **Données de référence régénérées** : la vérité terrain HydroSim n'est pas en ordre par sondeur (`dst810` écrit
  3 mesures par cycle de 200 ms, dont une 38,6 ms plus ancienne que la précédente : 20 reculs sur 300 lignes). Les
  `.hbj` et CSV de `tests/data/` sont refaits depuis le même `truth_depth.csv`, triés ; mêmes nombres (300 sondes,
  5 « douteux » ; 39 et 40 pour les cas limites) ; tous passent `hbj.py check`.
- Essais : `TestOrder` (égalité, entremêlés, recul dans un lot et d'un lot au suivant, fichier inchangé, `lastTime`,
  lecture d'un fichier non trié), `TestAbsent` ; lecture croisée : mêmes refus et mêmes motifs côté C++ et Python.
- Résultats locaux : Windows 32 bits et Linux x86_64 : 0 erreur, 0 avertissement, tous les essais réussis.

### 2026-11-27 — T02 de HydroBridge : amorce du dépôt (`util`, `model`), `v0.1.0`

Applique l'architecture générale v0.8 (§ 8.1, D9, D10, D12, G1–G3) et le contrat C2 v0.4 (§ 2, § 6).

- **`bathycore::util`** (`bathycore_util`) : `OpenUtf8`, `Seek64`, `Tell64`, repris à l'identique de
  `HydroBridge_pi/src/io/FileOpen` (seul l'espace de noms change). Essais : chemin accentué `Données été` ;
  `--gros` : fichier de 4 Gio + 64 Mio, repères relus autour de 2 et de 4 Gio.
- **`bathycore::model`** (`bathycore_model`, dépend de `util`) : `Sounding`, `HbjHeader`, `HbjWriter`
  (création, entête vidé tout de suite, `append` par lots contrôlés avant écriture, `flush`, `close`),
  `HbjReader` (contrôles de signature, version G3, tailles ; lecture par indice et par lots ; `refresh()` pour un
  journal en cours d'écriture). Codage octet par octet en petit-boutien. `fix` absent : 255 dans `Sounding`
  (0 dans le fichier) ; entête de taille non multiple de 8 refusé.
- **`tools/hbj.py`** : implémentation Python indépendante, écrite d'après le contrat (`dump`, `compare`, `write`,
  `from-truth`). `tools/make_refdata.py` : fichiers de référence reproductibles (`--check`).
  `tools/cross_check.py` : lecture croisée C++ ↔ Python (essai `cross_python`).
- **Données de référence** (`tests/data/`, simulées) : vérité terrain HydroSim (300 lignes), `ref_36`, `ref_52`,
  cas limites (tronqué, 60 octets, masque partiel, 32 octets et version 2 refusés). Le C++ écrit **les mêmes
  octets** que `hbj.py` pour le même contenu.
- CMake (cibles et alias, essais seulement en projet principal, `BATHYCORE_REQUIRE_PYTHON`), `build.ps1`,
  CI sur 6 plateformes (Windows x86 VS 2022 avec la `msvcp140.dll` d'OpenCPN 5.14 à empreinte contrôlée,
  Debian 12 x86_64 / i686 / arm64 / armhf, macOS universel ; fichier > 4 Gio sur i686 et Windows x86).

Résultats locaux : Windows 32 bits (MSVC 19.51, `msvcp140.dll` d'OpenCPN) et Linux x86_64 (WSL, GCC 12.2,
Python 3.14) : 0 erreur, **0 avertissement**, essais `util`, `model`, `cross_python` et `--gros` réussis.

Questions de cette version, fermées en `v0.1.1` : `fix` absent (G4), ordre des sondes (G5).
