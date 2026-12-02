# T08 — Corrections navire dans la recette « direct » et le rejeu (V1)

Date : 2026-12-01, revue le 2026-12-02 (HydroSim v0.9.2 : `$PASHR`, SBG Ellipse-D). Applique : architecture OpenBathy v0.1 (§ 3 « brut immuable + recette + éditions = résultat
reproductible » ; § 5 repère navire x avant, y tribord, z bas, simulé marqué jusqu'au bout ; § 6.2), conception
HydroBridge v0.3 (§ 8 « Navire : bras de levier, attitude, tirant d'eau, enfoncement, pilonnement » ; § 10
corrections par public ; § 12 V1 « corrections navire »), contrat C2 v0.7 (§ 1 repère et signes des angles ; § 2
« Sonde : position de l'empreinte (bras de levier et attitude appliqués) », « Recette : … configuration du navire » ;
§ 3 `zref = surface` « toutes corrections navire appliquées » ; § 3 bis recette « direct » ; § 8 points 6 et 8),
note fichiers v0.2 (§ 2.1 et § 2.7 `registry.json` ; § 4.4 corrections de configuration). S'appuie sur la session 4
(`DirectRecipe`), T05a / T05b (configuration `hydrobridge.json`, page web), T06 (`rejeu`, `RawSession`). Question
à l'auteur : `A-VALIDER.md` Q34.

**Commence par un plan** et attends la réponse à Q34 avant d'écrire du code. Réglages, noms de clés, textes,
valeurs par défaut, page web (§ 6.2 points 1 et 4) et capteur d'attitude pris en charge (point 2) passent par
l'auteur.

## Ce qui existe

- Recette « direct » 0.1 (contrat C2 § 3 bis) : position = antenne GNSS interpolée au temps de la sonde ;
  `z` = profondeur sous le transducteur + immersion réglée par sondeur (`sounders[].transducer_depth_m`), sinon
  décalage `DPT` positif, sinon « douteux ». Ni bras de levier, ni cap, ni assiette.
- `registry.json` du brut = configuration complète sans dossier ni langue : tout réglage ajouté à
  `hydrobridge.json` y est enregistré ; `rejeu` relit aujourd'hui seulement `sounders[].transducer_depth_m`.
- HydroSim **v0.9.2** (2026-12-02 ; spécification § 6 « Cap et attitude », « Variantes de `$PASHR` », § 7
  « Contenu exact de `truth_depth.csv` », § 10 point 1) : en NMEA 0183, cap `HDT` / `THS` / `HDG`, assiette `XDR`
  (`PTCH`, `ROLL`) et **`$PASHR`** (cap, roulis, tangage, **pilonnement**) en trois variantes (`pashr_variant` :
  `novatel`, `sbg`, `sbg_wassp`) ; pilonnement positif vers le bas en variante `sbg`, vers le haut sinon.
- **Capteur réel visé** : SBG Ellipse-D (Marine), fiche `sbg_ellipse_d_marine` : `GPGGA`, `GPRMC`, `GPZDA`,
  `GPVTG` (1 Hz), `GPHDT`, `GPROT`, `$PASHR` variante `sbg` (10 Hz) sur une même sortie ; ni `THS` ni `XDR` ;
  position donnée au point de montage de la centrale. Le HS75 réel n'a ni sortie NMEA 0183 ni pilonnement
  (NMEA 2000 seulement, PGN 127257 à 1 Hz) : tâche NMEA 2000.

## À faire (une session ; découpage de repli en fin de document)

1. **Décodage** (`apps/hydrobridge/src/decode/Nmea0183.*`), somme juste seulement : cap vrai `HDT`, `THS` (mode
   `A` / `E` seulement) ; cap magnétique `HDG` avec déclinaison donnée dans la phrase (sans déclinaison : non
   utilisé) ; route fond de `RMC` (et `VTG`) avec la vitesse ; assiette `XDR` (grandeur `A`, unité `D`, noms
   `PTCH` / `PITCH` et `ROLL`) ; **`$PASHR`** (cap vrai, roulis, tangage, pilonnement ; heure `hhmmss.ss` ou
   `hhmmss.sss`) selon la variante réglée sur la connexion (Q34 e) : `sbg` ⇒ signe du pilonnement changé, sans
   variante réglée ⇒ pilonnement ignoré ; champs « qualité GPS » et « statut » non utilisés (la qualité vient de
   GGA). Signes du contrat C2 § 1 (roulis + tribord vers le bas, tangage + étrave vers le haut, pilonnement + vers
   le haut). Exemples des documentations SBG et NovAtel (sommes comprises, spécification HydroSim § 6) relus par
   les essais. Autres phrases propriétaires : quand une capture réelle existera.
2. **Modèle du navire** (Q34 a) : position de chaque transducteur par rapport au point dont le GNSS donne la
   position (antenne, ou point de montage de la centrale) : avant, tribord, vertical vers le bas ; immersion
   statique du transducteur (réglage existant) ; le pilonnement reçu est celui de ce point. Décalages nuls par
   défaut ⇒ sondes identiques à la recette 0.1 (essai). Repère et signes : contrat C2 § 1.
3. **Recette « direct » 0.2** (`process/DirectRecipe`, causale) :
   - cap, roulis, tangage et pilonnement **interpolés au temps de la sonde** comme la
     position (jamais extrapolés, attente bornée), choix de la source comme pour le GNSS (première vue, remplacée
     si muette) ; sources de repli et cas sans cap ou sans assiette : Q34 c et d ;
   - **position de l'empreinte** = antenne + R(cap, tangage, roulis)·(décalage du transducteur), composantes nord /
     est converties en latitude / longitude sur l'ellipsoïde WGS84 (rayons de courbure locaux : erreur
     négligeable pour quelques dizaines de mètres) ; empreinte à la verticale du transducteur (hypothèse « portée
     minimale », contrat C2 § 8 point 8 : Q34 g) ;
   - **profondeur** `z` = profondeur sous le transducteur + immersion statique + variation d'immersion due à
     l'assiette (rotation du décalage autour du point de position GNSS) − pilonnement (positif vers le haut,
     § 1) ;
   - état et drapeaux inchangés sauf ce que Q34 c / d décide ; ordre G5 gardé ;
   - **identifiant** `direct-0.2-<empreinte>` ; la description JSON de la recette (entête `.hbj`) contient le
     navire (décalages, immersions) et les sources de cap / assiette retenues par réglage.
4. **Réglages** (`hydrobridge.json`, Q34 b) : lus strictement (clé inconnue, hors limites refusés, un message par
   erreur), écrits par `ConfigToJson`, donc enregistrés dans `registry.json` ; un changement pendant un
   enregistrement ouvre une nouvelle session (A-VALIDER Q23), qui enregistre les nouveaux réglages.
5. **Rejeu** (`cli/RawSession`, `rejeu`) : réglages du navire lus dans `registry.json` (dernière version avant
   chaque phrase, comme l'immersion) ; un brut sans ces clés (T03 à T07) est rejoué sans décalage ni assiette :
   mêmes sondes qu'avant T08 (essai sur la capture de T04). `info` montre le navire enregistré.
6. **Page web et état** (Q34 f) : réglages des sondeurs complétés, source de cap / assiette visible dans l'état ;
   textes traduits (`LangEn.inc`, `web/`), `tools/check_lang.py`. Message `status` : ajout compatible (protocole
   2.x, champs ignorés par BathyView) seulement si Q34 f le demande. BathyView n'est pas touché.
7. **Essais** (HydroSim rejoué, jamais `DATAtest`) :
   - set principal `tests/hydrobridge/data/set_t08.json` : celui de T04, appareil `hs75` remplacé par
     `{"id": "ellipse", "equipment_id": "sbg_ellipse_d_marine"}` (même `mount.lever_arm_m` [0,5 ; 0 ; −2,8],
     angles nuls ; sortie `gnss0183` ; messages `GPRMC`, `GPGGA`, `GPZDA`, `{"code": "GPHDT", "rate_hz": 10}`,
     `{"code": "PASHR", "rate_hz": 10}` ; `accuracy` du manuel : cap 0,2°, attitude 0,05°, pilonnement 0,05 m,
     fix 4, position 0,02 m ; variante `sbg` prise de la fiche) ; `simulation.truth_nav_rate_hz` = 10 ;
     décalage du DST810 par rapport à la centrale [1,0 ; 0,3 ; 3,8], immersion 0,6 m ;
   - set secondaire `set_t08_xdr.json` (le HS75 émet `THS` et `XDR`) pour essayer ces décodages de bout en bout :
     l'Ellipse-D ne les émet pas ; sans `$PASHR` (de rang meilleur, il masquerait `XDR`) ; la variante `novatel`
     est essayée sur l'exemple de la documentation NovAtel et dans les essais de la recette ;
   - captures `hydrosim_nmea0183_t08*.tsv` par `tools/make_nmea_capture.py --set …` (session HydroSim figée,
     version de HydroSim notée dans l'entête) ; vérité réduite (`truth_depth`, `truth_nav`) copiée du dossier
     d'exécution avant sa suppression ; reproductibles (`--check`) ; capture de T04 inchangée ;
   - **calcul indépendant** en Python (`tools/c2_expected.py`, mêmes règles, écrit sans relire le C++) : sondes
     attendues de la recette 0.2, comparées à celles de C++ (direct par `test_ws` et rejeu) ;
   - **comparaison à la vérité** de HydroSim : écart horizontal et vertical avant / après corrections, seuils
     écrits dans l'essai avec leur raison : empreinte de la vérité = **axe incliné** du faisceau, alors que la
     recette prend la verticale (Q34 g) ⇒ écart horizontal ≈ profondeur × tan(inclinaison) ; profondeur émise =
     portée minimale sur 9 rayons ; latence du sondeur (0,2 s) non corrigée (modèles d'horloge, V1) ; bruit des
     capteurs (pilonnement 0,05 m) ;
   - décalages nuls ⇒ sondes de la recette 0.1 identiques (capture de T04) ; `rejeu` = direct au bit 4 près ;
     réglages refusés (types, limites) ; simulé marqué jusqu'au bout.
8. **Documentation** : contrat C2 (§ 3 bis « recette direct 0.2 », § 8 points 6 et 8, v0.8) ; conception § 12
   (V1 « corrections navire » : fait pour NMEA 0183, pilonnement avec NMEA 2000) ; `interface-commande.md`
   (réglages) ; `ligne-de-commande.md` FR / EN (`info`, `rejeu`) ; `apps/hydrobridge/README.md` si besoin.

## Fin de tâche

- Windows x64 (`build.ps1 -Cible hydrobridge`) ; essais réussis ; 0 avertissement.
- BathyView non touché : pas d'essai WSL exigé (CLAUDE.md) ; si `libs/` change, BathyView recompilé et ses essais
  au vert, WSL Debian GCC puis Clang.
- CI verte ; `apps/hydrobridge/CHANGELOG.md` (« Non publié »), `docs/DECISIONS.md` ; commit et push.

## Hors champ

NMEA 2000 (cap PGN 127250, assiette 127257, pilonnement 127252 : tâche NMEA 2000, qui branchera ces grandeurs sur
la même recette ; le HS75 réel y viendra, sans pilonnement) ; signes de `XDR` et du `$PASHR` NovAtel / Trimble sur
un appareil réel (contrat C2 § 8 point 6 : capture avec une gîte connue) ; latences et modèles d'horloge ; enfoncement dynamique (squat) et tirant d'eau variable ;
célérité et réfraction ; angles de montage des capteurs (supposés alignés sur le navire) ; estimation automatique
des décalages (`EstimateTrackOffset` de PersonalDepth : V2) ; corrections tracées dans un projet `.hbp` (note
fichiers § 4.4 : post-traitement).

## Découpage de repli

Si la session ne suffit pas : **T08a** = points 1 à 5 et 7 (moteur, `hydrobridge.json` à la main, rejeu, essais,
contrat) ; **T08b** = point 6 (page web, état, textes) et la documentation qui en dépend. Chacune finit CI verte.
