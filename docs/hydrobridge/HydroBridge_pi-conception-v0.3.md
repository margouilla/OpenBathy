# HydroBridge_pi — Note de conception (v0.3)

Statut : 2026-11-27, à valider ; rien d'implémenté côté plugin. Remplace la v0.2 du même jour (conservée à côté).
Nom provisoire. Dossier : `D:\Bathymetry\Projets\OpenCPN_HydroBridge\` (documents dans `docs\`).
Documents liés : architecture générale v0.6 (`OpenCPN-architecture-generale.md`), contrat de données v0.4
(`HydroBridge_pi-modele-donnees-contrat-v0.4.md`), fichiers d'acquisition et de traitement v0.2
(`HydroBridge_pi-fichiers-acquisition-traitement-v0.2.md`), spécification HydroSim v0.8, essai MCAP
(`HydroBridge_pi-essai-mcap.md`).

Révision du 2026-11-27 (architecture v0.6, décisions D10 et D11) : `docs/` du dépôt `HydroBridge_pi` fait foi
(D11) ; § 12 : étape 2 faite (T01), `bathycore` en sous-module à l'étape 3 (T02).

Changements depuis la v0.2 (décisions D1 à D5 de « Général ») :
- § 4.1 : `hb-model` devient `bathycore/model` ; le sonar part de `bathycore/sonar` (code de PersonalDepth) ;
- § 7 réécrit : **point de départ = le code sonar de PersonalDepth** (`Tracks`, `SideScan`), ce qu'il fait, ce que
  HydroBridge y ajoute, ordre du transfert ;
- § 9 : produits écrits dans une base `.pdi` propre à HydroBridge, messages `TILES` / `CONTACTS` (contrat v0.4) ;
- § 12 réécrit : V0 commence par l'essai MCAP ; V2 = reprise du code sonar de PersonalDepth ;
- § 13 : points renvoyés à « Général » tranchés ; nouveaux points propres.

## 1. Rôle et périmètre

HydroBridge **enregistre** les données des instruments du bord (GNSS, compas, centrale d'attitude, sondeur,
sonar, célérimètre, pilote…) et les **traite en direct** pour fournir des sondes et des produits « à plat » aux
afficheurs (aujourd'hui PersonalDepth). Le post-traitement (relecture du brut, éditions, données extérieures)
relève du module de traitement (architecture § 2), qui utilise la même bibliothèque.

Périmètre : instruments **non professionnels** (plaisance, pêche, recherche à faible coût). L'hydrographie
professionnelle est hors champ.

## 2. Exigences

1. **Interopérabilité maximale** : le plus d'instruments possible et le plus d'informations de chacun ;
   nouvelles lectures ajoutables sans tout reprendre.
2. **Recevoir toutes les données communiquées** : liaison directe quand l'API d'OpenCPN modifie ou perd des
   données.
3. **Traitements poussés en direct et en post-traitement**, extensibles dans le temps.
4. **Connexions directes et fichiers d'instruments** (`.sl2`, `.sl3`, Humminbird, `.RSD`…).
5. **Sonar** : voies primaire, downscan et latérale prises en charge ; le downscan seulement **au niveau du fond**
   pour le traitement, la base et l'affichage (OpenCPN affiche « à plat », pas la colonne d'eau).
6. **Trois publics** : plaisance, pêche, recherche (cf. PINGMapper).
7. **Essais sans bateau** : HydroSim et fichiers témoins ; les sorties en mer valident les étapes.

## 3. État de l'art (2026-11-11, résumé)

- Tableaux de bord : Dashboard, Tactics, DashT, DashboardSK + NSK, Engine Dashboard.
- Acquisition : TwoCan (N2K sans passerelle), NMEA Converter, N2K natif d'OpenCPN.
- Sondeur / bathymétrie : survey_pi (prototype, marée jugée insatisfaisante par son auteur) ; sonar_pi
  (échogramme EchoZilla dans une fenêtre ancrable, projet mort).
- Hors OpenCPN : crowd-depth (Signal K, bathymétrie participative OHI).
- Recherche : PINGMapper / PINGVerter (Python) : Humminbird, Lowrance `.sl2` / `.sl3`, Garmin `.RSD`, Cerulean
  `.svlog`, JSF, XTF ; détection du fond, correction de gain (EGN), suppression de la colonne d'eau, mosaïques
  géoréférencées, classification des substrats. **Référence pour le sonar latéral** (licence à vérifier avant
  tout emprunt de code ; à défaut, réécriture d'après les publications).
- Aucune chaîne libre complète instrument → surface en direct. Contacter Rasbats (survey_pi) avant publication.

## 4. Architecture de HydroBridge

### 4.1 Bibliothèques (C++17, sans wxWidgets)
| Bibliothèque | Rôle |
|---|---|
| `hb-io` | connexions (série, UDP, TCP, WebSocket Signal K, SocketCAN), écriture du brut MCAP (règles : `MCAP_PUBLIC` vide, adaptateurs `HbFileWriter` / `HbFileReader` sur la couche de fichiers de `bathycore/util`), renvoi vers OpenCPN |
| `hb-decode` | décodeurs par encodage (NMEA 0183, N2K et passerelles, Signal K, protocoles sonar ouverts, journaux sonar) ; registre extensible |
| `hb-process` | traitements (recettes, causal / non causal), partagée avec le module de post-traitement (dans `bathycore` si le post-traitement a son propre dépôt, architecture § 9 point 3) |
| `bathycore/model` | modèle de données (observation, ping, sonde, recette), lecture / écriture `.hbj` — dépôt partagé, propriétaire HydroBridge (architecture § 8.1) |
| `bathycore/sonar` | journaux d'écran, mosaïque latérale, décalage sonde / GPS — repris de PersonalDepth (§ 7), propriétaire HydroBridge après le transfert |
| `bathycore/c3`, `vref`, `tide`, `geo`, `util` | base `.pdb` / `.pdi`, références verticales, marée, projections — propriétaire PersonalDepth ; HydroBridge s'en sert |

### 4.2 Enveloppes
- **Service autonome** (`hydrobridged`, PC ou Raspberry Pi) : ouvre les ports, enregistre, traite en direct,
  renvoie le flux à OpenCPN (UDP), publie sondes et produits. L'enregistrement survit à un plantage d'OpenCPN.
- **Plugin OpenCPN** : tableau de commande du service, ou cœur embarqué pour un montage simple ; affiche
  l'état des sources, la qualité GNSS, les sondes et, dans un panneau ancrable, l'échogramme (§ 7.4) ; publie
  les messages `HYDROBRIDGE_*_V1`.
- **Ligne de commande** (`hb`) : rejeu, conversion, inspection, export.

### 4.3 Liaison directe
- HydroBridge ouvre lui-même les connexions et devient **le multiplexeur du bord** (un port série ne s'ouvre
  qu'une fois) ; il renvoie le flux à OpenCPN, en évitant les boucles.
- Mode de secours `via = opencpn` : écoute de l'API de communication des greffons (moins fidèle : heure de
  réception, trames de passerelle, phrases fausses, filtres). L'écart est **mesuré** avec HydroSim
  (note fichiers v0.2, § 7).
- Qualité GNSS lue dans les messages bruts, jamais dans la position interprétée par OpenCPN (contrat § 2 bis).

## 5. Données

- Modèle : contrat v0.4 (observation, ping, sonde, recette, qualité GNSS, sources simulées).
- Niveaux : architecture § 4 (L0 brut → L4 surfaces). Pour l'imagerie : L0 pings, L1 pings décodés et datés,
  L2 fauchée géoréférencée par ping, L3 intensité corrigée, L4 mosaïque.
- Brut (C1) : MCAP, un canal par connexion, octets du transport, registre en pièce jointe, événements et repères
  de temps (note fichiers v0.2).
- Sondes (C2) : `.hbj` + messages, attributs de fond facultatifs (contrat v0.4).
- Imagerie, couverture, contacts : base `.pdi` de la session (C3, § 9).

## 6. Entrées

- **Direct** : NMEA 0183 (série, UDP, TCP), NMEA 2000 (Yacht Devices RAW, Actisense ASCII / NGT-1, SocketCAN),
  Signal K ; **sonars à protocole ouvert** diffusant leurs pings en direct (Cerulean Omniscan 450 SS, sondeurs
  Blue Robotics Ping — protocole Ping public) ; sondeurs propriétaires en octets bruts (`bytes`), décodés plus tard.
- **Journaux sonar des écrans** (Lowrance `.sl2` / `.sl3`, Humminbird `.DAT/.SON/.IDX`, Garmin `.RSD`, Cerulean
  `.svlog`, puis XTF / JSF) : **référencés** dans la session, recalés en temps sur la navigation de HydroBridge.
  C'est le cas général pour le sonar latéral de plaisance : les écrans ne diffusent pas leurs pings.
- **Journaux de bord** : NMEA texte, VDR, N2K brut (canboat), deltas Signal K.
- **Données extérieures** (L1 à L3) : par le module de post-traitement.
- Extensibilité sans recompiler : formats texte déclaratifs (`.pdfmt`), phrases NMEA propriétaires décrites dans
  un fichier, base de PGN canboat ; décodeurs binaires compilés dans un registre.

## 7. Sonar : primaire, downscan, latéral

### 7.1 Voies
| Voie (`chan`) | Fréquences usuelles | Géométrie | Ce qu'on en tire « à plat » |
|---|---|---|---|
| Primaire (0), secondaire (1) | 50 / 83 / 200 kHz | cône vertical | profondeur, intensité et dureté du fond (1er et 2e écho) |
| Downscan (2) | 455 / 800 kHz, 1,2 MHz | éventail fin transversal | profondeur, **intensité du fond** le long de la trace |
| Latéral (3, 4, 5) | 455 / 800 kHz, 1,2 MHz | éventails latéraux | **imagerie du fond**, ombres, contacts — pas de sondes |

| Fonction | Primaire / secondaire | Downscan | Latéral |
|---|---|---|---|
| Acquisition | pings + fond détecté par l'appareil | pings | pings |
| Traitement | fond, `bi`, `e1` / `e2` | **fond seulement** : profondeur, `bi` | fauchée géoréférencée, égalisation, mosaïque, contacts |
| Base (C3) | sondes ; attributs mis en grille par PersonalDepth | idem | mosaïque `.pdi`, couverture, contacts |
| Affichage carte (PersonalDepth) | profondeur, couches d'attributs | idem | mosaïque, contacts |
| Colonne d'eau | brut + panneau échogramme (HydroBridge) | brut + panneau échogramme | — |

### 7.2 Point de départ : le code sonar de PersonalDepth (architecture D4)

PersonalDepth importe déjà les journaux Lowrance / Simrad / B&G `.sl2` et `.sl3` (`src/core`, GPL v2+, auteur
unique) :

| Fichier | Ce qu'il fait |
|---|---|
| `Tracks.cpp` (`ReadSonarLogSamples`, `LoadTrack`) | profondeur sous le transducteur de chaque ping (pieds → m), position et heure ; **une seule voie** gardée (primaire, sinon downscan, sinon secondaire) ; pings d'une même position GPS réduits à leur médiane ; décalage vertical et hauteurs d'eau observées de l'import |
| `Tracks.cpp` (`EstimateTrackOffset`) | décalage sonde / antenne le long de la route par les **profondeurs** (lignes de sens opposés sur une pente, essai de −20 à 20 m par 0,5 m) |
| `SideScan.cpp` (`BuildSideScanMosaic`, `ImportSideScan`) | voie 5 (latéral) : hauteur au-dessus du fond lue sur l'image (premier écho, médiane glissante) sinon profondeur du journal ; **correction de portée oblique** (√(r² − h²)), colonne d'eau écartée, rééchantillonnage au sol ; position GPS interpolée dans le temps, route lissée ±1,5 s, cap tiré de la route sur ±5 m ; **rayures** (gain d'un ping) et **parasites** (médiane sur 3 pings) ; **égalisation** glissante ±150 pings par tranche de 1 m de distance au sol, coupure au plateau de bruit ; empreinte de chaque échantillon (pas de trous, virages élargis) ; recouvrements moyennés pondérés par le signal ; mosaïque en blocs de 128 × 128 pixels créés à la demande ; étirement 2–98 % ; versement dans la base `.pdi` |
| `SideScan.cpp` (`EstimateSideScanOffset`) | décalage sonde / antenne (avant et tribord) par corrélation de l'imagerie de lignes de sens opposés |
| `tests/test_core.cpp` | essais de la mosaïque, de l'import et du décalage |

Constats :
- **deux lecteurs `.sl2` / `.sl3` distincts** (`SlLayout` dans `Tracks.cpp`, `Layout` dans `SideScan.cpp`) : à
  réunir en un seul ;
- traitement **par lot** (fichier entier, mosaïque en mémoire puis versée) : bon pour le post-traitement, à adapter
  au direct ;
- navigation **du journal** seulement (GPS de l'écran arrondi au mètre, pas d'attitude) ;
- ni attributs de fond, ni contacts, ni échogramme, ni autres formats (Humminbird, `.RSD`).

### 7.3 Ce que HydroBridge ajoute

| Ajout | Détail | Étape |
|---|---|---|
| Lecteur unique | `bathycore/sonar/SonarLog` : trames, voies, pings (échantillons, portée, fréquence, réglages), profondeur, position, cap, heure ; itération **ping par ping** ; sert à `Tracks`, `SideScan`, aux attributs et à l'échogramme | V2 |
| Navigation de HydroBridge | position, cap, attitude, latences tirés du brut MCAP (recette) au lieu du GPS du journal, après **recalage temporel** journal ↔ navigation (corrélation des profondeurs, ou heure GNSS du journal) ; repli : navigation du journal comme aujourd'hui | V2 |
| Attributs de fond | `bi` (primaire, downscan), `e1` / `e2` (primaire) sur la fenêtre du fond détecté ; sondes C2 `proto` 1.2 | V2 |
| Sorties C3 propres | mosaïque écrite dans la base `.pdi` de la session (§ 9), messages `TILES` | V2 |
| Panneau échogramme | voies primaire / downscan / latérale en relecture, curseur temporel | V2 |
| Mosaïque en direct | version **incrémentale** de `BuildSideScanMosaic` : égalisation sur une fenêtre **passée** seulement (causale), puis reprise symétrique ±150 pings en post-traitement ; tuiles validées par lot | V3 |
| Sonars ouverts en direct | Cerulean Omniscan 450 SS, Blue Robotics Ping (protocole Ping public) | V3 |
| Contacts | repérés dans l'échogramme ou sur la mosaïque, taille par l'ombre, vignette ; messages `CONTACTS` | V3 |
| Autres journaux | Humminbird `.DAT/.SON/.IDX`, Garmin `.RSD`, puis XTF / JSF ; **référence** : lecteurs Python de HydroSim (`encoders/sonarlogs.py`, validés sur de vrais fichiers) et documentation de PINGMapper | V3 |

### 7.4 Ordre du transfert (sans rien casser chez PersonalDepth)
1. **PersonalDepth** (sa discussion) sort `c3`, `vref`, `tide`, `geo`, `util` dans `bathycore` (architecture § 8.1),
   tests inchangés.
2. **Transfert du sonar** : `Tracks` (partie journal sonar), `SideScan` et leurs essais passent dans
   `bathycore/sonar` **à l'identique** ; PersonalDepth appelle la bibliothèque ; ses essais doivent donner les mêmes
   résultats (mosaïque pixel pour pixel sur les fichiers de `tests/data`). La propriété passe à HydroBridge.
3. **HydroBridge** réunit les deux lecteurs en `SonarLog` et ajoute l'itération ping par ping, toujours avec les
   essais de PersonalDepth au vert ; puis les ajouts du § 7.3.
4. L'import direct d'un `.sl2` / `.sl3` dans PersonalDepth reste disponible (sans HydroBridge) et appelle la même
   bibliothèque.

### 7.5 Traitements sonar
- Recalage temporel journal ↔ navigation : corrélation des profondeurs du journal avec celles du brut, ou heure
  GNSS si le journal en a ; décalage et dérive notés dans la recette.
- Détection du fond : celle de PersonalDepth (premier écho, médiane glissante) comme base, contrôle de celle de
  l'appareil ; méthodes publiées à comparer (ex. Zheng et al. 2021, citée par PINGMapper).
- Attributs de fond : valeurs relatives (contrat v0.4, § 2) ; normalisation (profondeur, gain, réglages) = étape de
  recette nommée.
- Sonar latéral : chaîne de `SideScan` (§ 7.2), avec la navigation et l'attitude de HydroBridge quand elles
  existent ; trou au nadir comblé par le downscan si disponible (plus tard).
- Classification des fonds (plus tard, avec BathyCleanAI ou d'après PINGMapper) : couche d'imagerie C3.

### 7.6 Direct ou post-traitement
- Journaux d'écran (cas général en plaisance : les écrans ne diffusent pas leurs pings) : **post-traitement** ;
  HydroBridge enregistre la navigation et l'attitude pendant que l'écran enregistre le sonar.
- Sonars ouverts : fond et attributs **en direct** ; mosaïque en direct (V3) ; même panneau échogramme.

## 8. Traitements (catalogue de départ)

Interface commune ; chaque traitement déclare s'il est **causal** (direct) et ses niveaux d'entrée / sortie.
- Navigation : réassemblage N2K, qualité GNSS et estime, modèles d'horloge et latences, lissage de trace.
- Navire : bras de levier, attitude, tirant d'eau, enfoncement, pilonnement.
- Acoustique : célérité et réfraction, hypothèse d'empreinte (axe ou portée minimale du cône).
- Filtres : pics, médian, fenêtrage.
- Sonar : § 7.3.
- Réduction au ZH : facultative en fin de recette (contrat § 3) ; bibliothèque de marée commune.
- Référence : modules de HydroSim (`tide`, `vref`, `soundspeed`, `motion`, `geo`) portés en C++ et vérifiés
  contre la version Python sur les mêmes données.

## 9. Sorties

- **Sondes** (C2) : messages `SOUNDINGS` et `.hbj`, avec attributs de fond facultatifs (`proto` 1.2, contrat v0.4).
- **Imagerie latérale et contacts** : écrits dans **la base `.pdi` propre à la session** (format C3 de
  PersonalDepth, `bathycore/c3`, un seul écrivain, mode WAL), rattachée en lecture seule par PersonalDepth ;
  messages `TILES` et `CONTACTS` pour signaler les changements (contrat v0.4, § 4 et § 4 bis). Exports GeoTIFF
  (mosaïques) et GPX (contacts, à la demande).
- **Renvoi vers OpenCPN** : flux d'origine (navigation) ; phrases standard corrigées en option (DPT), sans boucle.
- **Exports** : CSV / Parquet (recherche), GeoTIFF, CSB de l'OHI (au choix de l'utilisateur).

## 10. Publics

| | Plaisance | Pêche | Recherche |
|---|---|---|---|
| Interface | assistant, réglages automatiques | échogramme, contacts, waypoints | configuration complète, contrôle qualité |
| Corrections | tirant d'eau, marée | idem + recalage des journaux sonar | bras de levier, attitude, célérité, latences |
| Produits | sondes vers PersonalDepth | + dureté du fond, mosaïque latérale, contacts | + recettes reproductibles, exports, classification |

## 11. Essais

- **HydroSim** : sets d'instruments, défauts, vérité terrain (`truth_nav`, `truth_depth`, réflectivité du fond
  pour l'imagerie latérale) ; journaux `.sl2` / `.sl3` / Humminbird / `.RSD` déjà validés dans ReefMaster.
- **Fichiers témoins réels** (`HydroSim\data\samples`, `DATAtest\4_Traces_sondeur`, `9_Reflectivite`) : `.sl3`
  Lowrance HDS, Humminbird 9xx et Solix (données d'essai de PING-Mapper) ; **comparaison à PINGMapper** sur les
  mêmes fichiers (fond détecté, mosaïque).
- **Essais de PersonalDepth** (`tests/test_core.cpp`, fichiers de `tests/data`) : mêmes résultats avant et après le
  transfert dans `bathycore/sonar`, puis à chaque évolution.
- Chemins de réception : direct vs API OpenCPN (note fichiers v0.2, § 7).
- Arrêt brutal, rejeu, compilation multiplateforme (dont OpenCPN 32 bits Windows).

## 12. Étapes

| Étape | Contenu |
|---|---|
| V0 | **1. essai MCAP** (fait le 2026-11-27 : réussi sous MSVC x86 avec la `msvcp140.dll` d'OpenCPN, Linux x86_64 / i686 / arm64 / armhf ; couche fichier propre UTF-8 / 64 bits, `MCAP_PUBLIC` vide) ; 2. dépôt `HydroBridge_pi` (CMake, CI, couche fichier MCAP `hb_io` ; fait en T01 le 2026-11-27) ; 3. `bathycore` en sous-module et `bathycore/model` : lecture / écriture `.hbj` (contrat v0.4, § 6) (**fait en T02** le 2026-11-27 : dépôt public `margouilla/bathycore` `v0.1.0`, `util` + `model`, lecture croisée avec `tools/hbj.py` ; `bathycore/c3` attend que PersonalDepth le sorte de son code) ; 4. brut MCAP (**fait en T03**) ; 5. NMEA 0183 direct (série / UDP / TCP) (**fait en T04** le 2026-11-29 : une connexion par fil, repères GNSS `ZDA` / `RMC`, perte / retour des sources ; note fichiers § 2.8) et renvoi vers OpenCPN (**fait en T04b** le 2026-11-30 : phrases telles que reçues en UDP vers `127.0.0.1:10111`, choix par connexion et par type, boucles refusées, file bornée ; A-VALIDER Q13, Q20) ; 6. ~~plugin minimal~~ → service WebSocket et direct (**fait en session 4** le 2026-11-29 : `hello` / `status` / `soundings` / `journal` / `session_end` / `fetch`, recette « direct » à un chemin par sondeur, client du direct de BathyView ; contrat C2 v0.6) ; 7. ligne de commande (rejeu, inspection, export CSV) (**faite en T06** le 2026-12-01 : `hydrobridge info`, `rejeu` hors ligne et `--servir`, `export` CSV ; A-VALIDER Q28 ; `ligne-de-commande.md`) ; **service autonome** avancé de V1 : exécutable `hydrobridge`, configuration par fichier, appairage et commandes (**fait en T05a** le 2026-11-30 ; A-VALIDER Q21 à Q25 ; `interface-commande.md`), page web (**faite en T05b** le 2026-11-30, A-VALIDER Q26) |
| V1 | NMEA 2000 (passerelles YD RAW, Actisense ASCII / NGT-1, SocketCAN), Signal K, qualité GNSS et estime, modèles d'horloge, corrections navire (**faites en T08** le 2026-12-02 pour NMEA 0183 : décalage du transducteur par rapport au GNSS, cap `HDT` / `THS` / `$PASHR` / `HDG` / route fond, assiette `$PASHR` / `XDR`, pilonnement `$PASHR` selon la variante ; recette « direct » 0.2, contrat C2 v0.8), NMEA 2000 par passerelle
(**fait en T09** le 2026-12-03 — T09a : YD RAW, Actisense ASCII, NGT-1, réglage `format` de la connexion,
fast-packet, repères 126992 / 129029, recette « direct » 0.3 — 128267, 129029 / 129025 / 129026, 127250, 127257,
127252 —, contrat C2 v0.9 ; T09b : format dans l'éditeur de connexion de la page, sondeurs `n2k/35`, état des
connexions NMEA 2000 (compteurs, appareils vus, adresse changée), sources nommées par PGN, connexions NMEA 2000
jamais renvoyées vers OpenCPN ; A-VALIDER Q36 ; SocketCAN : plus tard), modèles d'horloge et latences (**T10a fait**
le 2026-12-03 : modèle causal ajusté sur les repères GNSS, positions à l'heure de leur fix, sondes datées à l'heure
GNSS, réglages `latency_s` des sondeurs et des connexions, recette « direct » 0.4, contrat C2 v0.10 ; `info` et
`rejeu` montrent l'horloge ; A-VALIDER Q37 ; **T10b-1 fait** le 2026-12-03 : écart d'interpolation du cap, de
l'assiette et du pilonnement selon la cadence de la source (assiette à 1 Hz du HS75), recette « direct » 0.5, contrat
C2 v0.11 ; `rejeu --latence` ; écart mesuré entre deux chemins d'un même transducteur (information, jamais appliqué) ;
horloge, latences et écarts dans l'état WebSocket ; A-VALIDER Q38 ; **T10b-2 fait** le 2026-12-03 : lignes
« Horloge » et « Latences » et écarts entre chemins sur la carte *Direct*, champs « Latence (s) » des sondeurs et des
connexions), qualité GNSS et estime (**T11a fait** le 2026-12-04 : estime de HydroBridge quand le GNSS se tait
ou perd son fix, choix du récepteur par le meilleur fix, positions écartées — saut, position figée —, géométrie
faible, réglages `gnss.dr_max_s` et `gnss.k` du fichier, recette « direct » 0.6, contrat C2 v0.12 ; A-VALIDER Q39 a à
d ; **T11b fait** le 2026-12-04 : incertitude horizontale `thu` de chaque sonde — précision du fix, estime,
bras de levier —, recette « direct » 0.7, `.hbj` de 56 octets, colonne `thu` du message `soundings`, contrat C2
v0.13 ; état `live.gnss` et lignes GNSS de la carte *Direct* ; résumé GNSS de `info` et `rejeu` ; A-VALIDER Q39 e,
f ; recette 0.8 : RTK fixe 0,10 m et `thu` + vitesse × 0,02 s, colonne `thu_m` de l'export CSV, contrat C2
v0.14, A-VALIDER Q40 ; recette 0.9 : incertitude verticale `tvu` de chaque sonde, réglages `tvu` du fichier,
contrat C2 v0.15, A-VALIDER Q41 ; **T12 fait** le 2026-12-05 : lecture d'un serveur Signal K (client WebSocket,
une source par `$source`), sources ignorées par connexion, recette 0.10, contrat C2 v0.16, A-VALIDER Q42 ;
**T13 fait** le 2026-12-06 : SocketCAN, NMEA 2000 lu sur un bus CAN de Linux, essais sur bus virtuel `vcan`, essai
sur une vraie carte à faire, A-VALIDER Q43 ; recette 0.11 le 2026-12-07 : arrêts d'un serveur Signal K
redatés à la cadence des sources, contrat C2 v0.17, A-VALIDER Q44 a), recette
« direct », service autonome |
| V2 | **reprise du code sonar de PersonalDepth** (§ 7.4) : `bathycore/sonar` à l'identique, lecteur unique `SonarLog`, recalage journal ↔ navigation, mosaïque en post-traitement avec la navigation HydroBridge, attributs de fond (`proto` 1.2), base `.pdi` de session + `TILES`, panneau échogramme en relecture. **Plan et découpage** (tâche T14, 2026-12-07, `taches/T14-v2-sonar.md`) : T14a `libs/sonar` à l'identique, T14b lecteur unique `SonarLog`, T14c recalage journal ↔ navigation, T14d mosaïque avec la navigation de HydroBridge (GeoTIFF), T14e tuiles `tiles` rangées par BathyView (seul écrivain de la base : la « base `.pdi` de session » est la sienne, contrat C2 § 4 bis), T14f attributs de fond, T14g échogramme ; A-VALIDER Q46. **T14a fait** le 2026-12-07 : `libs/sonar` (`LogDepths`, `SideScan`), BathyView l'appelle, mosaïque identique pixel pour pixel (empreintes d'avant le déplacement), journaux HydroSim lus. **T14b fait** le 2026-12-07 : lecteur unique `SonarLog` (trame par trame, index par voie et par heure, tous les champs), mêmes valeurs que sllib, empreintes inchangées. **T14c fait** le 2026-12-07 : `libs/sonar/TimeAlign` (décalage et dérive de la montre de l'écran par les profondeurs, sinon la route, sinon l'heure du journal ; repli sur la navigation du journal avec avertissement), piste de navigation tirée du brut par la recette, commande `hydrobridge sonar` et recette « sonar » ; sur HydroSim, heure vraie retrouvée à 0,03 s au pire ; seuils en A-VALIDER Q47. **T14d fait** le 2026-12-07 : `libs/sonar/Navigation` (navigation des pings par interface : journal ou piste de HydroBridge, cap compas, roulis, tangage, bras de levier), `libs/geo` (tuiles Web Mercator reprises de BathyView, écrivain GeoTIFF 8 bits WGS84), `hydrobridge sonar --mosaique` (GeoTIFF `<journal>.mosaique.tif`, objet `mosaic` de la recette « sonar » 0.2) ; sur le set aux cibles de HydroSim, cibles à 0,7 m en moyenne de la mosaïque de la navigation vraie (3,9 m avec la navigation du journal), écart entre deux passages opposés ramené de 7 m à moins de 0,5 m ; forme de la commande, bras de levier, pas et noms en A-VALIDER Q48. **T14e fait** le 2026-12-09 : messages `tiles` et binaires joints (`libs/c2`), découpage commun en tuiles (`libs/geo` `TileRaster8`), mosaïques de la session annoncées dans `status.products` et servies par le service et `rejeu --servir` (après les sondes, `replay`, `final`), `fetch` d'une emprise et `resume.tiles` ; BathyView les range dans sa base d'imagerie (source « Direct » de la session, pyramide, redessin, conversion avec la session), résultat identique à l'import du GeoTIFF ; contrat C2 v0.18 (points 14 et 18) ; A-VALIDER Q50. **T14f fait** le 2026-12-09 : `libs/sonar/BottomAttributes` (fond lu sur l'image par l'algorithme de PersonalDepth, contrôlé par la profondeur de l'écran ; `bi`, `e1`, `e2` sur la voie primaire, `bi` sur la DownScan ; normalisation selon la profondeur nommée `depth_slope`), `hydrobridge sonar --sondes` (sondes des voies 0 et 2 placées avec la navigation de HydroBridge, `.sondes.hbj` de post-traitement, recette « sonar » 0.3), servies comme flux de la session par le service et `rejeu --servir` ; BathyView en tire les couches d'imagerie « Intensité du fond » et « Dureté du fond » (une par flux, moyenne par maille de 2 m, étirement 2 – 98 %), en direct et à l'import d'un `.hbj` ; sur le set de nature du fond de HydroSim, corrélation avec la dureté vraie 0,94 (`bi`) et 0,95 (`e1`) sur la voie primaire, 0,78 (`bi`) sur la DownScan ; contrat C2 v0.19 ; A-VALIDER Q51. **T14g fait** le 2026-12-10 : `libs/sonar/Echogram` (image d'une voie sur un intervalle de temps, maximum d'au plus 4 pings par colonne, fonds en traits fins, palettes grise, ambre et nuit) et `libs/util/Png` (PNG indexé) ; onglet « Échogramme » de la page de HydroBridge (bandes empilées par voie, barre de temps, glisser, zoom, flèches, curseur : heure GNSS recalée, position par la navigation de HydroBridge, profondeur, fréquence, portée), images et commandes servies par le service (`/echogram.png`, `sonar_logs`, `sonar_log`, `sonar_cursor`) ; écrans du registre (`displays`) et `--immersion` de `hydrobridge sonar`, recette « sonar » 0.4 ; écran de 1600 × 300 pixels rendu en moins de 10 ms sur PC ; A-VALIDER Q52. **Fin du plan T14** ; suite proposée : curseur partagé avec la carte de BathyView (§ 13 point 7). **T16 fait** le 2026-12-10 (`taches/T16-curseur.md`) : curseur partagé entre l'onglet « Échogramme » et la carte de BathyView — messages `cursor` (poussé aux abonnés, dernier curseur gardé) et `cursor_at` (ping le plus proche d'un point de la carte) du contrat C2 v0.20 dans `libs/c2`, recherche par `libs/sonar` `EchoNearestPosition` sur la route de chaque journal relu (position par la même fonction que le curseur), marqueur et menu du clic droit « Échogramme : ping le plus proche » dans BathyView, page qui suit un curseur venu de la carte, `cursor_clear` ; délai entre le clic et l'affichage ≈ 1 ms sur PC en boucle locale ; A-VALIDER Q53 |
| V3 | mosaïque en direct (égalisation causale), sonars ouverts en direct (Omniscan, Ping), contacts + `CONTACTS`, Humminbird / `.RSD` puis XTF / JSF, exports recherche, classification. **Plan et découpage** (tâche T19, 2026-12-11, `taches/T19-v3.md` ; numéros T17 / Q54 de la consigne déjà pris) : T19a mosaïque incrémentale dans `libs/sonar`, T19b mosaïque en direct dans le service (relecture d'un journal ping par ping, tuiles par le chemin de T14e), T19c protocole Ping (sondeur Ping, Omniscan 450), T19d sonars ouverts en direct, T19e contacts et messages `contacts`, T19f Humminbird et Garmin `.RSD`, T19g XTF et JSF, T19h exports recherche, T19i classification ; licences relevées (PINGMapper, PINGVerter MIT ; définitions du protocole Ping sans licence : rien n'en est copié) ; demandes HydroSim HS-1 (flux du protocole Ping simulé) et HS-2 (XTF / JSF) ; A-VALIDER Q56. **T19a fait** le 2026-12-11 : étapes de `BuildSideScanMosaic` partagées (`SideScanCore`, empreintes inchangées) et `LiveSideScan` (pings poussés un par un, égalisation sur 150 pings passés, retard de 13 pings, blocs réglés, mémoire bornée) ; fenêtre ± 150 identique bit pour bit au post-traitement ; fenêtre causale : écart moyen 9,6 niveaux sur 255 (95 % < 32) au journal HydroSim du set aux cibles ; 0,5 ms par ping sur PC. **T19b fait** le 2026-12-11 : mosaïque en direct dans le service (`service::SonarLive` : journal relu ping par ping au rythme du rejeu servi, `rejeu --servir --sonar <journal>`, navigation de HydroBridge recalée) ; tuiles des blocs changés recalculées en entier (`libs/sonar` `MosaicBlockTiles`), au plus un envoi par seconde, lots de 64, `rev` fixe, étirement figé sur 300 pings, `final`, remplacée par la mosaïque de post-traitement ; tuiles reçues identiques à `LiveSideScan` ; délai 3,2 s en moyenne, 5,9 tuiles/s (141 Kio/s) à 5 pings/s ; contrat C2 v0.21 ; BathyView inchangé ; A-VALIDER Q57. **T19f fait** le 2026-12-11 : journaux Humminbird (`.DAT` / `.SON` / `.IDX`, 9xx, Helix, Solix, Onix) et Garmin `.RSD` (CRC vérifiés) lus par `SonarLog` derrière la même interface ; `sonar`, échogramme, `rejeu --sonar` et BathyView (imagerie et traces) les acceptent ; sur les journaux simulés du set aux cibles : recalage à 3 ms près, mosaïque d'un passage à 0,6 m de celle de la navigation vraie ; A-VALIDER Q58. **T19c fait** le 2026-12-12 : protocole Ping de Blue Robotics dans `libs/sonar` (`PingProtocol` : trames « BR » découpées, somme vérifiée, octets perdus comptés ; Ping 1D `distance` / `profile`, Omniscan 450 SS `os_ping_params` / `os_mono_profile` → ping de sondeur et `LivePing` latéral) ; HydroBridge : connexion `ping1d` / `omniscan450` (série, UDP, TCP), trames brutes dans le MCAP (`ping-1d`, `ping-omniscan450`), état, `info` et `rejeu` ; copies HydroSim (HS-1) identiques champ par champ ; 100 % des trames intactes retrouvées dans un flux abîmé ; moins de 0,003 % d'un cœur ; A-VALIDER Q59. **T19d fait** le 2026-12-12 (cloud, branche `t19d`) : pings décodés dans la recette « direct » 0.12 (rejeu = direct), sondes du Ping 1D avec `bi`, `e1`, `e2` bruts, échogramme en direct dans la page (`LiveEchogram`, cœur de rendu partagé `RenderEchogramPings`), mosaïque en direct de l'Omniscan (`OpenSonar`, règles de T19b) ; sondes à −0,03 m de la mesure de l'appareil, épave à 0,44 m de la mosaïque à navigation vraie ; contrat C2 v0.22 ; A-VALIDER Q60 |

## 13. Points à trancher

**A. Renvoyés à « OpenCPN/Général »** :
1. ~~C2 : attributs de fond~~ → D1 (`proto` 1.2, contrat v0.4).
2. ~~C3 : imagerie, couverture, contacts~~ → D2 (base `.pdi` propre, `TILES`, `CONTACTS`).
3. ~~Rendu et échogramme~~ → D3 (rendu : PersonalDepth ; échogramme : HydroBridge).
4. ~~Code partagé~~ → D4 (`bathycore`, sonar repris de PersonalDepth).
5. ~~C1 : MCAP~~ → **fermé** (D5 clos, architecture v0.5 § 3) ; règles MCAP en vigueur.
8. ~~Version du format `.pdi`~~ → D7 ; ~~contacts modifiés depuis PersonalDepth~~ → D8 (surcouche dans sa base).
6. ~~Modification des contacts depuis PersonalDepth~~ → D8 (voir point 8).
7. ~~Message de curseur entre l'échogramme et la carte~~ → **fait en T16** (2026-12-10, contrat C2 v0.20,
   A-VALIDER Q53) : `cursor` de HydroBridge vers les abonnés (BathyView : marqueur sur la carte ; pages : suivi) et
   `cursor_at` de BathyView (menu du clic droit : ping le plus proche dans l'échogramme) ; depuis le 2026-12-18
   (contrat C2 v0.23, A-VALIDER Q66) aussi dans les sonars en direct et dans la fauchée d'un sonar latéral.

**B. Propres à HydroBridge** :
1. Nom définitif (vérifier les collisions avant publication).
2. Service autonome dès la V0 ou plugin seul d'abord (proposé : plugin seul en V0, service en V1).
3. Méthode de recalage temporel des journaux sonar (corrélation des profondeurs proposée).
4. Méthode de dureté (`e1` / `e2`) et fenêtre du fond.
5. Égalisation causale de la mosaïque en direct (taille de la fenêtre passée).
6. Licence de PINGMapper / PINGVerter et des décodeurs publics avant tout emprunt (les lecteurs de HydroSim sont du
   même auteur : réutilisables après publication sous GPL v2+, architecture § 7).
7. Qui fait le transfert de l'étape 2 du § 7.4 (proposé : HydroBridge, dans le dépôt `bathycore`, avec relecture
   dans la discussion PersonalDepth).
8. Dépôt `margouilla/HydroBridge_pi` privé pendant le développement ; **public au plus tard à la première version
   distribuée** (architecture v0.8, § 7 « plugins libres » et § 10). `bathycore` est public dès T02 (G1).
9. **Flux de sondes et chemins multiples** (constat T02b, 2026-11-27) : un même sondeur arrive souvent par plusieurs
   chemins (ex. DST810 : NMEA 0183 `DPT` / `DBT` à 2 Hz, latence 0,2 s ; NMEA 2000 PGN 128267 à 5 Hz, latence
   0,08 s). Mêlées dans un seul flux, ces mesures reculent dans le temps (vérité HydroSim : 20 reculs sur 300
   lignes) et seraient en double. **Proposé** : un flux C2 = un sondeur × un chemin × un message ; la recette
   « direct » choisit **un chemin par sondeur** (par défaut : PGN 128267, sinon `DPT`, sinon `DBT` ; réglable), les
   autres restent dans le brut seulement ; l'ordre G5 est alors naturel dans chaque flux. Deux chemins gardés
   ensemble = deux flux. ~~À appliquer en T04~~ : T04 n'écrit que le brut (tous les chemins y sont, un canal par
   connexion). **Appliqué en session 4** (2026-11-29) pour NMEA 0183 : `DPT`, sinon `DBT` (contrat C2 v0.6 § 3 bis) ;
   PGN 128267 en tête quand NMEA 2000 arrivera (V1).
