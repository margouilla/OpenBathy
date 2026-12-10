# T14 — V2 : reprise du code sonar de PersonalDepth (plan et première étape)

Date : 2026-12-07. Applique : architecture OpenBathy (D4 : code partagé dans `libs/`, le code sonar de PersonalDepth
devient `libs/sonar` ; § 6.2), conception HydroBridge v0.3 (§ 7 sonar, § 9 sorties, § 12 étape V2 ; noms
`bathycore/…` de ce document = `libs/…` aujourd'hui), contrat C2 v0.17 (§ 2 colonnes `bi`, `e1`, `e2`, voies `chan` ;
§ 4.3 messages `tiles` ; § 6 masque `.hbj` bits 2 à 4 ; § 8 point 14). Fin de la V1 : 2026-12-07 (Q45 et détails
traduits, CI verte). Choix de la tâche : l'auteur, le 2026-12-07. Questions à l'auteur : `A-VALIDER.md` **Q46** (à
écrire par cette session).

**Une session Claude Code** pour : (1) l'inventaire et le plan de la V2 avec son découpage ; (2) les questions Q46 ;
(3) la première étape, **T14a**, purement technique (aucune question nécessaire). Les étapes suivantes se font dans
d'autres sessions, après les réponses à Q46.

## Pourquoi

HydroBridge enregistre la navigation, l'attitude et les sondes avec leur qualité (V1). La plupart des sondeurs de
plaisance (Lowrance, Simrad, B&G) ne diffusent pas leurs pings, mais les **enregistrent sur la carte mémoire de
l'écran** (`.sl2`, `.sl3`). La V2 relit ces journaux **après le levé** avec la navigation de HydroBridge, meilleure
que le GPS de l'écran (arrondi au mètre, sans attitude) : sondes recalées, mosaïque de sonar latéral, dureté du fond,
échogramme. BathyView sait déjà faire une mosaïque et importer un journal, mais avec la navigation du journal seule.

## Ce qui existe

- **Le code sonar est déjà dans OpenBathy** (copié avec BathyView le 2026-11-29, commit `0d80c78`) :
  - `plugins/bathyview/src/core/Tracks.cpp` / `.h` (583 lignes) : `ReadSonarLogSamples`, `LoadTrack`,
    `EstimateTrackOffset`, lecteur `SlLayout` ;
  - `plugins/bathyview/src/core/SideScan.cpp` / `.h` (901 lignes) : `BuildSideScanMosaic`, `ImportSideScan`,
    `EstimateSideScanOffset`, `IsSonarLogFile`, second lecteur `Layout` ;
  - essais : `tests/bathyview/test_core.cpp` (sonar latéral SL3 synthétique vers la ligne 296, décalage GPS / sonde
    vers la ligne 381).
  Seules différences avec PersonalDepth : la couche fichier (`bathycore::util::OpenUtf8`, `FileSize`, `Seek64`) et
  un transtypage. Le dernier commit de PersonalDepth (`688459d`, 2026-11-27) est antérieur à la copie : **rien à
  reporter**. Ce que fait ce code : conception § 7.2.
- **PersonalDepth** (`D:\Bathymetry\Projets\OpenCPN_PersonnalDepth`) : licence GPL v2, « ou toute version
  ultérieure » dans les en-têtes des sources (confirmé par l'auteur le 2026-12-07 ; compatible GPL v2+). **Gelé**
  (architecture : corrections graves seulement) : **ne pas le modifier**, il sert seulement de référence.
- `libs/` : `util`, `model` (`.hbj`, colonnes `bi`, `e1`, `e2` déjà prévues), `c2`, `net`. Pas encore de `libs/sonar`.
- HydroBridge : brut MCAP, recette « direct » 0.11, `rejeu` (même recette qu'en direct), `info`, `export`, page web.
- **HydroSim** (`D:\Bathymetry\Projets\HydroSim`, pas sous git, **ne pas le modifier** ; amélioration nécessaire ⇒
  demander à l'auteur) :
  - `hydrosim/encoders/sl2.py` (`Sl2Writer`, échogrammes synthétiques) ;
  - `hydrosim/encoders/sonarlogs.py` : `.sl2`, `.sl3`, Humminbird `.DAT`, Garmin `.RSD` ;
  - commande `sonarlog` (résumé d'un journal) ;
  - set `sets/essai_sl2.json`, qui écrit deux journaux pendant que les instruments NMEA tournent : `hds_pro.sl2`
    (profil HDS, 3200 octets par sondage, 2D + DownScan + latéral) et `elite.sl2` (Elite 4 CHIRP, 2D + DownScan) ;
  - vérité terrain : `truth_nav.csv` à 10 Hz, bathymétrie analytique.

  Un même passage donne donc à la fois le journal d'écran et le brut HydroBridge, avec la vérité : c'est la base
  des essais de recalage et de mosaïque.
- **Jamais `DATAtest`** dans le dépôt ni dans les essais. Un vrai journal de l'auteur n'entre dans le dépôt
  qu'avec son accord écrit (question Q46).

## Ce que la V2 doit livrer (conception § 7.3 et § 12)

1. `libs/sonar` repris **à l'identique** ; BathyView l'appelle.
2. **Lecteur unique** `SonarLog` (les deux lecteurs réunis), lecture **ping par ping** : voies, échantillons,
   portée, fréquence, réglages, profondeur, position, cap, heure.
3. **Recalage temporel journal ↔ navigation** : corrélation des profondeurs du journal avec celles du brut, ou heure
   GNSS du journal ; décalage et dérive notés dans la recette ; repli : navigation du journal comme aujourd'hui.
4. **Mosaïque en post-traitement** avec la navigation et l'attitude de HydroBridge, versée dans une base `.pdi` de
   session ; messages `tiles` du contrat C2.
5. **Attributs de fond** `bi` (voie primaire, DownScan) et `e1` / `e2` (primaire) sur la fenêtre du fond détecté ;
   sondes C2 avec ces colonnes.
6. **Panneau échogramme** en relecture : voies primaire, DownScan, latérale, curseur temporel.

## À faire dans cette session

### 1. Inventaire et plan

- Lire `docs/architecture.md`, la conception § 7, § 9 et § 12, le contrat C2 (§ 2, § 4.3, § 6), puis `Tracks` et
  `SideScan`.
- Écrire le plan de la V2 dans ce fichier (section « Plan », à ajouter) avec le **découpage** en étapes T14a, T14b…
  Chaque étape doit être faisable en une session, avec ses essais et son « fait quand ». Proposition de départ, à
  corriger après lecture :
  - **T14a** : `libs/sonar` à l'identique ;
  - **T14b** : lecteur unique `SonarLog`, ping par ping, vérifié contre `sonarlogs.py` sur des journaux HydroSim ;
  - **T14c** : recalage journal ↔ navigation, avec la vérité HydroSim ;
  - **T14d** : mosaïque avec la navigation HydroBridge, base `.pdi` de session, `tiles` ;
  - **T14e** : attributs de fond, colonnes `bi`, `e1`, `e2` ;
  - **T14f** : échogramme.
- Pour chaque étape, dire ce qui va dans `libs/`, dans HydroBridge et dans BathyView. Règle : une seule
  implémentation ; ce qui sert aux deux produits va dans `libs/`.

### 2. Questions à l'auteur : `A-VALIDER.md` Q46

Pour chaque question : options et recommandation (consignes § 6.2). Au moins :
- **Où se lance le post-traitement** : commande `hydrobridge` (par exemple `sonar <session> <journal>`), page web
  (envoi du fichier depuis la carte mémoire), dossier surveillé, ou BathyView (import qui demande à HydroBridge).
- **Où vit l'échogramme** : page web de HydroBridge (conception : « panneau HydroBridge »), BathyView ou les deux.
  Ce qu'il montre, comment on s'y déplace.
- **Ce que BathyView montre** de la mosaïque et des attributs (couche, réglages), et si son import direct d'un
  `.sl2` / `.sl3` sans HydroBridge reste tel quel (conception § 7.4 point 4 : oui).
- **Attributs de fond** : valeurs relatives (contrat), normalisation (profondeur, gain) visible ou non ; ce qui
  s'affiche.
- **Fichiers d'essai réels** : l'auteur a-t-il des journaux `.sl2` / `.sl3` **qu'il accepte de mettre dans le dépôt
  public** (vie privée : positions, dates) ? Sinon essais sur HydroSim seulement, et essais réels faits par l'auteur
  chez lui.
- **Matériel** : écran Lowrance / Simrad / B&G de l'auteur (modèle, voies, latéral ou non).

### 3. Faire T14a : `libs/sonar` à l'identique

Purement technique, sans changement de comportement. Ne pas attendre les réponses à Q46.
- Nouvelle bibliothèque `libs/sonar` : C++17 sans wxWidgets, symboles cachés, fichiers ouverts par `libs/util`.
  Elle reçoit `SideScan` et la **partie journal sonar** de `Tracks` (`ReadSonarLogSamples`, `SlLayout`,
  `EstimateTrackOffset` s'il ne dépend que du sonar).
- **Ce qui ne peut pas partir tout de suite** : si un morceau dépend de la base `.pdi`, de `Imagery` ou d'un autre
  code de BathyView, le laisser dans BathyView derrière une interface étroite, et noter dans DECISIONS ce qui reste
  à faire.
- BathyView appelle `libs/sonar` ; ses traductions (`LangTable.inc`, `LangTableRu.inc`) restent justes pour les
  messages déplacés.
- **Essais** :
  - les essais sonar de `tests/bathyview/test_core.cpp` donnent les **mêmes résultats** (mosaïque pixel pour pixel,
    décalages identiques) ; ce qui ne dépend que du sonar part dans `tests/libs/` ;
  - un essai de non-régression compare la mosaïque produite avant et après le déplacement, par une empreinte ;
  - en plus, si HydroSim produit déjà des journaux sans modification (set `essai_sl2.json`) : ouverture des
    journaux HydroSim et nombre de pings comparé à `sonarlog`. Les fichiers générés vont dans un dossier
    temporaire, ou dans `tests/libs/data` s'ils sont petits, marqués SIMULÉS.
- **Fait quand** :
  - BathyView et HydroBridge compilent ;
  - Windows x86 (BathyView, comme OpenCPN 5.14) et x64 (HydroBridge), WSL Debian GCC et Clang `-Wall -Wextra` :
    0 avertissement, tous les essais verts ;
  - CI verte ;
  - `docs/libs/` (page `sonar`), `plugins/bathyview/CHANGELOG.md` et `libs/CHANGELOG.md` (« Non publié ») et
    `docs/DECISIONS.md` à jour.

### 4. Fin de session

- Mettre à jour la conception § 12 (V2 : plan, T14a fait), ce fichier (plan, état) et `docs/DECISIONS.md`.
- Résumer à l'auteur : plan, questions Q46 à trancher, état de T14a.
- Ne rien publier (pas de version ni de paquet) sans son accord.

## Plan (écrit le 2026-12-07, session T14)

### Inventaire (après lecture)

- **Code sonar** : `Tracks` (partie journal : `ReadSonarLogSamples`, lecteur `SlLayout` ; reste : GPX, nuage,
  `EstimateTrackOffset`, `ApplyAntennaOffset`) et `SideScan` (lecteur `Layout`, `PickBottom`, `EstimateOffset`,
  `BuildSideScanMosaic`, `ImportSideScan`). Le traitement est **par lot** et la navigation est **celle du
  journal** (position Mercator Lowrance arrondie au mètre, interpolée dans le temps, route lissée, cap tiré de la
  route) : le calcul de la mosaïque (étapes 3 à 5 de `BuildSideScanMosaic`) est entrelacé avec cette navigation.
- **Dépendances BathyView** : `ImportSideScan` (base `BathyDb`, `PointCloud`, `Datum`) ; `EstimateTrackOffset`
  (triangulation `Triangulate` / delaunator de BathyView) ; `WebMerc` (tuiles WebMercator) et `GeoTiff`
  (lecture seulement : aucun écrivain GeoTIFF dans le dépôt).
- **Contrat C2** : colonnes `bi`, `e1`, `e2`, `chan`, `f_khz` déjà dans le `.hbj` (masque bits 2 à 6) et dans les
  messages `soundings` ; `tiles` et `contacts` décrits (§ 4.3, § 4.4) mais **pas encore codés** dans `libs/c2`.
- **Règle de la base** (architecture § 3, contrat C2 § 4 bis) : **BathyView est le seul écrivain** de la base ;
  HydroBridge n'ouvre jamais un `.pdi`. La conception § 9 (« mosaïque écrite dans la base `.pdi` de la session »
  par HydroBridge) est antérieure à cette règle : la mosaïque sort de HydroBridge en **tuiles `tiles`** (et en
  GeoTIFF), BathyView la range dans **sa** base comme source de la session (DECISIONS 2026-12-07).
- **HydroSim** (non modifié) : le set `essai_sl2.json` écrit bien deux journaux en même temps que les
  instruments NMEA / NMEA 2000 et la vérité (`truth_nav.csv`) — vérifié le 2026-12-07 (180 s : `hds_pro.sl2`
  voies 0, 1, 2, 5 ; `elite.sl2` voies 0, 2 ; 900 trames par voie). Ce qu'il ne simule pas, à vérifier en T14c :
  un décalage ou une dérive de l'horloge de l'écran (Q46 h).

### Principes

1. **Une seule implémentation** : tout le traitement sonar va dans `libs/sonar` (lecture, détection du fond,
   recalage, mosaïque, attributs, rendu de l'échogramme) ; HydroBridge y ajoute la navigation de son brut et
   l'interface ; BathyView y garde son import direct (sans HydroBridge, conception § 7.4 point 4) et la base.
2. La **navigation** entre dans `libs/sonar` par une **interface** (« position, cap, attitude à l'instant t ») :
   navigation du journal (comportement d'aujourd'hui, BathyView et repli) ou navigation de HydroBridge
   (post-traitement). Même mosaïque, même code.
3. **Non-régression** : les empreintes de `test_sonar` (T14a) restent identiques tant que la navigation du journal
   est utilisée ; un écart voulu est noté et ses nouvelles empreintes relevées.
4. Données d'essai : HydroSim (`essai_sl2.json`, vérité terrain), journaux synthétiques ; jamais `DATAtest` ;
   un vrai journal de l'auteur seulement avec son accord écrit (Q46 e).
5. Le post-traitement suit la règle « brut immuable + recette + éditions = résultat » : journal et brut MCAP
   jamais modifiés ; recette « sonar » (versions, recalage, réglages, empreinte) écrite avec chaque résultat.

### Découpage

| Étape | Contenu | `libs/` | HydroBridge | BathyView | Essais | Fait quand |
|---|---|---|---|---|---|---|
| **T14a** | `libs/sonar` à l'identique | `sonar` : `LogDepths`, `SideScan` (sauf `ImportSideScan`) | — (compile, essais `libs`) | appelle `libs/sonar` (`using`) ; garde `ImportSideScan`, GPX, `EstimateTrackOffset` | `sonar` : essais repris, empreintes d'avant le déplacement, journaux HydroSim, traductions | **fait le 2026-12-07** (état ci-dessous) |
| **T14b** | lecteur unique `SonarLog`, ping par ping | `sonar/SonarLog` : index des trames (toutes voies), itération ping par ping et accès par heure ; champs : voie, fréquence, portée haute / basse, échantillons, profondeur, position, vitesse, route, cap, heure absolue (date de la 1re trame + ms), température, réglages lus ; `.sl2` et `.sl3` (entête SL3 de taille variable) ; `ReadSonarLogSamples` et `BuildSideScanMosaic` réécrits dessus | — (pas encore d'interface) | aucun changement visible | comparaison trame par trame avec `sllib` (lecteur Python déjà installé avec HydroSim, celui de `hydrosim sonarlog`) sur des journaux HydroSim (outil `tools/sonarlog_check.py`, lancé si l'environnement HydroSim est là) ; **empreintes T14a inchangées** ; journaux tronqués, trames de taille fausse, voie inconnue (→ 255) | **fait le 2026-12-07** (état ci-dessous) |
| **T14c** | recalage journal ↔ navigation de HydroBridge | `sonar/TimeAlign` : décalage et dérive entre l'heure du journal et l'heure GNSS, par (1) l'heure du journal (date de la 1re trame), (2) corrélation des profondeurs du journal avec celles du brut (même transducteur vu par HydroBridge), (3) à défaut, corrélation des routes ; qualité du recalage ; repli : navigation du journal | piste de navigation tirée du brut par la recette (position au point de référence, cap, assiette, pilonnement, heure GNSS, qualité) ; commande de post-traitement selon **Q46 a** ; décalage et dérive écrits dans la recette « sonar » | — | HydroSim `essai_sl2.json` : journal + brut de la même exécution, vérité `truth_nav.csv` ; heure du journal décalée et dérivée artificiellement sur une **copie** (essai, sans toucher HydroSim, Q46 h) ; écart retrouvé < 0,05 s ; repli essayé (journal sans profondeur commune) | décalage retrouvé sur HydroSim ; repli et qualité visibles dans la recette et la sortie de la commande ; Q46 a et g appliquées ; **fait le 2026-12-07** (état ci-dessous) |
| **T14d** | mosaïque en post-traitement avec la navigation de HydroBridge | `sonar` : navigation par interface (journal ou HydroBridge), cap compas, bras de levier sonde / référence, roulis ; `libs/geo` (nouvelle) : tuiles WebMercator reprises de `WebMerc` de BathyView (une seule implémentation) ; écrivain GeoTIFF (niveaux 8 bits, emprise WGS84) | mosaïque de session calculée à la demande ; export GeoTIFF (contrat C2 § 4 bis point 4) | importe le GeoTIFF comme toute imagerie (existant) ; `WebMerc` pris dans `libs/geo` | HydroSim : position d'une cible ou d'un haut-fond du set retrouvée mieux qu'avec la navigation du journal (arrondi au mètre) ; empreintes T14a inchangées avec la navigation du journal ; GeoTIFF relu par le lecteur de BathyView | mosaïque recalée sur la vérité HydroSim, GeoTIFF importable dans BathyView |
| **T14e** | tuiles `tiles` vers BathyView (base `.pdi` de session) | `c2` : messages `tiles` et binaires joints (§ 4.3, § 4.4 : tuiles 256 × 256, 8 bits, zlib), `fetch` d'une emprise ; client du direct qui les reçoit | envoi de la mosaïque calculée (`"replay":true`, `final`) par le service ou la commande `--servir` ; `status.products` | range les tuiles dans **sa** base (source « session » de la mosaïque, simulée si besoin), pyramide, redessin ; convertie en source normale comme les sondes | `c2` : aller-retour, trou de `seq`, binaire inattendu ; `hydrobridge_ws` : mosaïque servie et relue identique ; `bathyview_core` : tuiles rangées = GeoTIFF importé | une mosaïque post-traitée apparaît dans BathyView sans import manuel ; contrat C2 point 14 et 18 tranchés (cadence, taille des lots) |
| **T14f** | attributs de fond `bi`, `e1`, `e2` | `sonar/BottomAttributes` : fenêtre autour du fond détecté (voie primaire : `bi`, `e1`, `e2` ; DownScan : `bi`), 2e écho vers deux fois la profondeur ; normalisation nommée (Q46 d) ; détection du fond de PersonalDepth comme base, contrôle par celle de l'appareil | sondes du journal (voies 0 et 2) positionnées avec sa navigation, écrites dans un `.hbj` de post-traitement avec `bi`, `e1`, `e2`, `chan`, `f_khz` (masque bits 2 à 6) et dans les messages `soundings` | couches d'attributs mises en grille à partir des sondes (contrat § 4 bis point 5), affichage selon **Q46 c** | HydroSim : la dureté du set (fond dur / meuble, si le set en a ; sinon synthétique) se retrouve dans `e1` / `e2` ; `.hbj` relu par `tools/hbj.py` (lecture croisée) | sondes avec attributs dans le `.hbj` et le direct rejoué ; couches visibles dans BathyView |
| **T14g** | échogramme en relecture | `sonar/Echogram` : colonnes d'un intervalle de temps pour une voie (rééchantillonnage, palette), fond détecté | lieu et commandes selon **Q46 b** (proposé : page web, panneau « Échogramme » ; images servies par l'interface de commande) | selon Q46 b (curseur sur la carte : message de curseur, conception § 13 A7) | rendu d'un journal HydroSim comparé à des images de référence ; essai de la page (`hydrobridge_page_js`) | panneau utilisable sur les journaux HydroSim, curseur temporel ; **fait le 2026-12-10** (état ci-dessous) |

**Prérequis HydroSim** (A-VALIDER Q46 j ; faits **dans une session Claude Code à part, sur HydroSim**, pas dans
une session OpenBathy) : **avant T14d**, cibles du sonar latéral (épave, roche, avec ombre) listées dans la
vérité ; **avant T14f**, nature du fond par ping dans la vérité (classe, rétrodiffusion à 45°, `hardness`) et un
set qui traverse deux classes de fond ; horloge de l'écran : seulement si les essais réels le demandent. La
session de T14d (et de T14f) commence par vérifier que c'est fait, sinon le rappelle à l'auteur et s'arrête.

Chaque étape : 0 avertissement (MSVC x86 et x64, WSL GCC et Clang), CI verte, `docs/libs/sonar.md`, journaux
« Non publié » et `DECISIONS.md` à jour. Traductions : dès que HydroBridge appelle `libs/sonar` (T14c), ses
tables `LangEn.inc` / `LangRu.inc` reçoivent les messages de `libs/sonar` et `tools/check_lang.py` lit aussi
`libs/sonar`. Ordre : T14b, puis T14c (après Q46 a, g, h), T14d, T14e, T14f (après Q46 c, d), T14g (après Q46 b) ;
T14f peut passer avant T14d si l'auteur préfère les attributs à la mosaïque.

## État

- **2026-12-07** : plan et découpage écrits (ci-dessus) ; questions **Q46** écrites dans `docs/A-VALIDER.md` ;
  **T14a fait** : `libs/sonar` (`bathycore::sonar`), BathyView l'appelle, essai `sonar`. Empreintes identiques à
  celles d'avant le déplacement sur MSVC x86, MSVC x64, GCC 14 et Clang 19 (WSL Debian) ; journaux HydroSim lus
  (30 pings par voie, comme `hydrosim sonarlog`). Voir `docs/libs/sonar.md`.
- **2026-12-07** : CI : 8 plateformes vertes (après contournement d'un faux avertissement de GCC 12 dans
  `sonar_synth.h`) ; macOS en attente d'une machine de GitHub, à revoir plus tard (au premier passage, macOS était
  vert sur le même code de `libs/sonar`). Q46 : **recommandations acceptées** par l'auteur (f, matériel, à donner) ;
  Q46 j (améliorations de HydroSim : vérité de la nature du fond, cibles du sonar latéral, horloge de l'écran)
  proposée, à valider, faite par l'auteur dans une session à part. Étape suivante : **T14b**.
- **2026-12-07** : modifications de HydroSim : **pas maintenant** (T14b et T14c n'en ont pas besoin) ; faites dans
  une session Claude Code à part, avant T14d (cibles) et avant T14f (nature du fond) ; voir « Prérequis HydroSim ».
- **2026-12-07** : Q46 f : pas de matériel chez l'auteur pour l'instant ; toute la V2 s'essaie sur HydroSim et des
  journaux synthétiques ; T14c traite les trois cas (écran qui envoie ou non sa profondeur sur le NMEA) ; essais
  réels plus tard (Q46 f reposée alors).
- **2026-12-07** : **T14b fait** : lecteur unique `SonarLog` (`libs/sonar/SonarLog.h`), trame par trame, index par
  voie et par heure, tous les champs ; `ReadSonarLogSamples` et `BuildSideScanMosaic` lisent par lui, les deux
  anciens lecteurs sont retirés. Empreintes T14a identiques (MSVC x86 et x64, GCC 14 et Clang 19 sous WSL) ;
  `sonar_sllib` : chaque champ identique à sllib sur 8 journaux HydroSim (SL2 versions 0 et 1, SL3, copies
  coupées). Seul changement visible : un `.sl3` à trame d'entête court (128 octets) n'arrête plus le sonar latéral.
  Écarts avec sllib documentés (fréquence SL2 à +53, noms des limites SL3) : `docs/libs/sonar.md`. CI verte
  (commit `458059c`) sauf macOS, pas démarré faute de machine GitHub (même cas que T14a), à revoir plus tard.
  Étape suivante : **T14c** (après Q46 a, g, h).
- **2026-12-07** : **T14c fait** : `libs/sonar/TimeAlign` (`AlignLogTime`, `ReadLogPings`), piste de navigation de
  la recette « direct » (`pollNav`, `service::ReplayNavigation`), commande `hydrobridge sonar` (`--decalage`,
  recette `<session>/sonar/<journal>.sonar.json`), textes traduits, `check_lang.py` étendu à `libs/sonar`. Essai
  `hydrobridge_sonar` sur une exécution HydroSim (`set_t14c.json`, 240 s : HS75, DST810, écran HDS qui envoie sa
  profondeur en NMEA 2000, écran Elite qui ne l'envoie pas) : profondeurs de l'écran ± 0,04 s, heure vraie
  retrouvée à 0,020 s (0,032 s sur une copie décalée de −12,345 s, 100 ppm) ; route ± 0,004 s, 0,0002 s (0,0024 s
  sur une copie décalée de +3,21 s, −300 ppm, dérive retrouvée à 15 ppm) ; le DST810 (1,5 m devant) est écarté
  (fenêtres en désaccord) ; repli (journal deux jours plus tard) et `--decalage` essayés ; position des pings avec
  la navigation recalée à 0,77 m de la vérité. Constat : la date d'un journal est tronquée à la seconde et
  HydroSim tire le 1er ping à une phase de 0 à 0,2 s : l'heure vraie des pings est notée par l'outil de capture,
  pas par HydroSim (non modifié). Seuils du recalage : A-VALIDER **Q47** (recommandations appliquées en attendant).
  0 avertissement (MSVC x86 et x64, GCC et Clang sous WSL), empreintes T14a inchangées, `sonar_sllib` vert.
  Étape suivante : **T14d** (mosaïque avec la navigation de HydroBridge), après les **cibles du sonar latéral**
  ajoutées à HydroSim dans une session à part (Q46 j 2).
- **2026-12-07** : CI de T14c (commit `0ed8350`) : **9 plateformes vertes, macOS compris** (Debian 12 et 13
  x86_64 et arm64, Debian 12 i686, Windows 32 et 64 bits, macOS universel).
- **2026-12-07** : **T14d fait**. Prérequis HydroSim vérifiés (0.9.3 : cibles du latéral et `truth_targets.csv`,
  `truth_sidescan.csv`). Données : NMEA 2000 (YD RAW) choisi, HydroBridge le lisant ; copie réduite du set aux
  cibles (`tools/make_t14d_data.py`, 2,2 Mo). `libs/sonar/Navigation` (navigation des pings par interface : journal,
  comportement d'avant, ou piste de HydroBridge à l'heure recalée ; cap compas, roulis, tangage, bras de levier) ;
  `libs/geo` (tuiles Web Mercator déplacées de BathyView, écrivain GeoTIFF) ; `hydrobridge sonar --mosaique`
  (GeoTIFF, recette 0.2). Essai `hydrobridge_sonar_mosaic` : déplacement des cibles par rapport à la mosaïque de la
  navigation vraie, épave et roche vues de côté : **HydroBridge 0,72 m** en moyenne (0,1 à 1,3 m), **journal
  3,95 m** (3,5 à 4,4 m vers l'avant : positions de l'écran en retard), journal avec le décalage estimé par
  BathyView 11 à 13 m (estimation fausse sur ce set) ; écart entre les passages opposés : roche_B −0,05 m (journal
  7,08 m), bloc_C +0,42 m (journal 7,26 m) ; copie du journal décalée de −7,25 s et +200 ppm : même résultat à
  0,3 m près ; par ping, transducteur à 0,72 m (bruit GNSS du set 0,6 m) contre 3,87 m, portée oblique de l'écho
  juste (médiane −0,01 m). Empreintes T14a inchangées, `sonar_sllib` et essais de BathyView verts, GeoTIFF relu par
  le lecteur de BathyView (emprise, taille, chaque pixel). 0 avertissement dans notre code (MSVC x86 et x64, GCC et
  Clang sous WSL ; seuls restent ceux de l'API d'OpenCPN téléchargée, exclue). Questions : A-VALIDER **Q48**
  (forme de la commande, bras de levier, pas, bras de levier inconnu, noms). Étape suivante : **T14e** (tuiles
  vers BathyView) ; rien à faire dans HydroSim avant T14e ; **avant T14f**, la nature du fond doit être ajoutée à
  HydroSim (Q46 j 1), dans une session à part.
- **2026-12-09** : CI de T14d (commit `eab6366`) : **9 plateformes vertes, macOS compris** (Debian 12 et 13
  x86_64 et arm64, armhf, Debian 12 i686, Windows 32 et 64 bits, macOS universel).
- **2026-12-09** : Q48 : **recommandations acceptées** par l'auteur ; rien à changer. Entrée « écran » du registre
  (bras de levier du transducteur de chaque écran, réglée dans la page web) à faire avec **T14g**. T14d clos.
- **2026-12-09** : **T14e fait** (sans rien changer à HydroSim ni à PersonalDepth). `libs/c2` : messages `tiles`
  (au plus 64 tuiles), binaires joints (entête de 8 octets, tuile zlib contrôlée), `status.products`, `fetch` de
  tuiles avec emprise, `resume.tiles` ; client du direct : trou de `seq` → `fetch` de l'emprise, binaire inattendu
  ou incomplet → reconnexion. `libs/geo` : relecture stricte de nos GeoTIFF, découpage en tuiles du niveau natif
  (`TileRaster8`, règle de l'import d'imagerie de BathyView, qui prend maintenant ces fonctions ici). `libs/net` :
  `WsServer::sendAll`. HydroBridge : mosaïques du dossier `sonar` de la session (recette de la même session,
  empreinte vérifiée) servies par le service (dossier relu toutes les 5 s) et par `rejeu --servir` (après les
  sondes, `replay`, `final`). BathyView : tuiles rangées dans la base `.pdi` (source « Direct » de la session,
  trous comblés, pyramide, redessin), mosaïque recalculée → source remplacée, conversion avec la session ; la
  pyramide d'une source « Direct » de profondeurs gardait mal les tuiles sœurs : corrigé. Essais : `c2`, `geo`,
  `hydrobridge_sonar_tiles` (set T14d de HydroSim : 126 tuiles servies identiques au GeoTIFF, fetch d'un quart
  de l'emprise : 37 tuiles), `bathyview_core` (tuiles reçues en lots mêlés = import du GeoTIFF au pixel près).
  Débit (PC) : 3,56 Mio compressés pour 7,88 Mio, compression 0,40 s, boucle locale 0,06 s, décompression 0,03 s.
  Contrat C2 v0.18 (points 14 et 18). Questions visibles : A-VALIDER **Q50** (recommandations appliquées).
  Étape suivante : **T14f** (attributs de fond), **après** l'ajout de la nature du fond à HydroSim (Q46 j 1), dans
  une session à part.
- **2026-12-09** : CI de T14e (commits `fc7ea74`, `c314128` : essai `geo` corrigé pour i686, comparaison en quanta
  entiers sous x87) : **9 plateformes vertes, macOS compris** (run 48364345197). T14e clos en attendant Q50.
- **2026-12-09** : Q50 : recommandations acceptées par l'auteur (commit `df7777c`) ; f 2 appliqué avec T14f : l'import
  d'imagerie de BathyView ne cherche plus de fond quand le GeoTIFF déclare `GDAL_NODATA` ; l'essai T14e compare les
  tuiles reçues à l'import par défaut (sans `noBackground`).
- **2026-12-09** : **T14f fait** (sans rien changer à HydroSim, à ses sets ni à PersonalDepth). Prérequis vérifié :
  HydroSim 0.9.4, `truth_seabed.csv`, set `essai_fond_sl.json` (vase / roche). `libs/sonar/BottomAttributes` :
  fond lu sur l'image du ping (saut de PersonalDepth, `PickStepIndex`, partagé avec la mosaïque, puis front à
  mi-hauteur), écarté s'il s'éloigne de la profondeur de l'écran de plus de max(0,3 m ; 10 %) ; `bi` (moyenne de
  l'amplitude sur 0,10 m, dB), `e1` (énergie sur 0,20 m moins le plancher de la colonne d'eau), `e2` (amplitude
  du 2e écho vers deux fois le fond moins celle juste avant, au carré ; absent hors de l'image), DownScan : `bi`
  seul ; normalisation `depth_slope` (pente en dB par décade de profondeur, mesurée par blocs de 30 pings,
  appliquée si plus de 3 σ ; valeurs brutes recalculables). `hydrobridge sonar --sondes` : sondes des voies 0 et 2
  (profondeur de l'écran + immersion et bras de levier du sondeur du registre qui a servi au recalage − pilonnement,
  composante verticale de l'assiette comme la recette « direct »), `.sondes.hbj` (masque bits 2 à 6, flux 3000 à
  4095), recette 0.3 (objet `soundings`) ; servies comme flux de la session (`status.streams`, `fetch`, `resume`,
  poussées aux abonnés de « soundings » ; en rejeu servi, après la session). BathyView : couches d'imagerie
  « Intensité du fond » (`bi`) et « Dureté du fond » (10·log10 `e1`), une par flux, moyenne par maille de 2 m,
  étirement 2 – 98 %, en direct et à l'import d'un `.hbj`, converties avec la session. Données d'essai :
  `tools/make_t14f_data.py` (copie réduite du set, journal .sl2 primaire 1024 et DownScan 512 échantillons,
  1,1 Mo). **Mesures** (essai `hydrobridge_sonar_soundings`, 615 pings par voie, 332 sur vase, 283 sur roche) :
  corrélation avec la dureté vraie **0,939 (`bi`) et 0,949 (`e1`) sur la voie primaire**, **0,781 (`bi`) sur la
  DownScan** ; séparation des classes 5,4 σ, 6,0 σ et 2,5 σ ; pings mal classés au seuil médian 4, 0 et 60 sur 615 ;
  `e2` mesuré sur 32 des 39 pings où le double écho est dans l'échelle (vase peu profonde), jamais ailleurs ;
  journal complet (1 920 échantillons, `.sl2` et `.sl3`) : 0,96 et 0,97 (primaire), 0,84 et 0,85 (DownScan).
  Position des sondes à l'empreinte vraie : 0,95 m en médiane (bruit GNSS du set 0,6 m) ; profondeur −0,17 m en
  médiane (premier retour du faisceau de 20° sur les pentes des hauts-fonds). `.hbj` relu par `tools/hbj.py` et
  son export CSV par `tools/check_csv.py`. Empreintes T14a inchangées. Questions visibles : A-VALIDER **Q51**.
  Étape suivante : **T14g** (échogramme en relecture, Q46 b).
- **2026-12-09** : CI de T14f (commit `e5e6c60`) : **9 plateformes vertes, macOS compris** (run 48398572625). T14f
  clos en attendant Q51.
- **2026-12-09** : Q51 : **recommandations acceptées** par l'auteur ; rien à changer. T14f clos. Étape suivante :
  **T14g** (échogramme en relecture, page web, Q46 b 1), avec l'entrée « écran » du registre (Q48) et l'immersion
  du transducteur (Q51 i) ; aucun prérequis HydroSim.
- **2026-12-10** : **T14g fait** (échogramme en relecture, Q46 b 1 ; Q48, Q51 i). `libs/sonar/Echogram`
  (`RenderEchogram` : colonnes d'un intervalle de temps pour une voie, maximum d'au plus 4 pings par colonne, ping
  le plus proche en vue rapprochée, fond de l'écran plein et fond lu sur l'image en pointillé, latéral bâbord
  négatif ; image en indices, palettes grise, ambre et nuit) ; `libs/util/Png` (PNG indexé). Service
  (`service/Echogram`, `service/SonarRecipe`) : sessions du dossier des données qui ont des recettes « sonar »,
  journaux retrouvés par `log.path` (recette 0.4), images `GET /echogram.png` (cache 32 Mio, 4 journaux ouverts),
  commandes `sonar_logs`, `sonar_log`, `sonar_cursor` en lecture libre, navigation de HydroBridge lue dans un fil
  pour la position du curseur. Page : onglet « Échogramme » (bandes empilées, barre de temps, glisser, molette ou
  pincement, flèches, clic = curseur ; nuit suivie), section « Écrans » des réglages. Registre `displays` ;
  `hydrobridge sonar` : écran (`--ecran`, sinon lié au sondeur du recalage, sinon le seul), `--immersion`, `--config`.
  **Mesures** (PC, MSVC x64, journal HydroSim de 3 min 25, 615 pings par voie) : écran de 1600 × 300 pixels, journal
  entier : rendu 9 ms, PNG 7 ms, 145 Ko ; 10 s : 2 ms, 3 ms, 16 Ko ; empreintes des images identiques sur les deux
  familles d'arrondis ; page essayée dans Edge sans fenêtre (bandes, curseur, nuit, latéral, réglages). Essais :
  `sonar` (journal synthétique et HydroSim), `hydrobridge_echogram` ; trois contrôles de version des essais T14d /
  T14f passés à 0.4 ; empreintes T14a inchangées. Questions visibles : A-VALIDER **Q52**. **Fin du plan T14.**
  Suite proposée : curseur partagé entre l'échogramme et la carte de BathyView (conception § 13 point 7, Q52 k).
- **2026-12-10** : CI de T14g (commit `0b0211c`) : **9 plateformes vertes** (run 48528005584 ; le run précédent
  échouait sur Windows 64 bits : MSVC 2022 refusait une chaîne brute dans `CHECK`, essai corrigé). T14g clos en
  attendant Q52.
- **2026-12-10** : Q52 : **recommandations acceptées** par l'auteur ; rien à changer. T14g clos, **plan T14 terminé**.
