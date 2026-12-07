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
