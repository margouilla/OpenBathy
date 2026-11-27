# HydroBridge_pi — Modèle de données et contrat d'échange avec PersonalDepth (v0.4, brouillon)

Statut : brouillon du 2026-11-27, à valider ; rien d'implémenté côté plugin. Remplace la v0.3 du même jour
(conservée à côté). Applique les décisions D1 à D5 de l'architecture générale v0.3
(`OpenCPN-architecture-generale.md`, § 3.1, § 3.2, § 10). Documents liés : conception v0.3, fichiers
d'acquisition et de traitement v0.2. Points à trancher : voir la dernière partie.

Précisions du 2026-11-27 (architecture v0.9, G4 et G5, sans changement de format) : champ absent (§ 6.5) ; ordre des
sondes par flux dans le `.hbj` (§ 6.5) et dans les lots `SOUNDINGS` (§ 4) ; compteur `order_refused` dans
`STATUS.streams` (ajout mineur, `proto` 1.2).
Correction du 2026-11-27 (architecture v0.8, G3, sans nouvelle version) : règle de version du `.hbj` (§ 6.5).
Révision du 2026-11-27 (architecture v0.5) : points 5 (MCAP retenu, règles en vigueur), 12 (D7) et 13 (D8) fermés ;
format de la recette déplacé au point 16.

Ce document est le **contrat C2** (propriétaire : HydroBridge). Toute modification est annoncée dans la
discussion « OpenCPN/Général » avant d'être appliquée.

Changements depuis la v0.3 :
- § 2 : la sonde porte des **attributs de fond** facultatifs (`bi`, `e1`, `e2`, `chan`, `f_khz`) ; codes de voie ;
  nouveaux objets **produit d'imagerie** et **contact** (rangés dans la base C3, § 4 bis).
- § 2 bis : la qualité GNSS est lue sur les **connexions propres** de HydroBridge (liaison directe, architecture
  § 6), l'API d'OpenCPN restant un mode de secours.
- § 4 : `proto` **1.2** — colonnes d'attributs de fond dans `SOUNDINGS`, `chan` / `f_khz` par flux et liste des
  **produits** dans `STATUS` ; nouveaux messages **`HYDROBRIDGE_TILES_V1`** et **`HYDROBRIDGE_CONTACTS_V1`**.
- § 4 bis (nouveau) : écriture des produits dans des fichiers C3 propres à HydroBridge (règles D2).
- § 6 : `.hbj` entièrement spécifié — entête avec **taille d'enregistrement** et **masque des champs**,
  enregistrement de base de 36 octets + **extension de 16 octets** (52 octets), bits de qualité.
- § 7 : comportement attendu de PersonalDepth pour les attributs, les tuiles et les contacts.
- § 8 : points 2, 5, 10 et 11 tranchés ; nouveaux points 12 à 15.

## 1. Conventions générales
- **Temps** : entier 64 bits, microsecondes depuis 1970-01-01 UTC (pas de secondes intercalaires ; les temps GPS sont convertis à la lecture). Trois temps possibles par observation : instrument (s'il en donne un), réception (horloge du PC), corrigé (après latence).
- **Unités** : SI partout dans le cœur (m, s, rad, K, Pa, m/s). Exceptions dans le contrat JSON : latitude / longitude en degrés décimaux.
- **Position** : WGS84 (lat, lon, hauteur ellipsoïdale facultative).
- **Repère navire** : origine au point de référence (PR) ; x vers l'avant, y vers tribord, z vers le bas (convention hydrographique). Chaque capteur a son bras de levier (x, y, z) et ses angles de montage dans ce repère ; la flottaison est donnée par le z de la surface au PR (statique, puis dynamique avec enfoncement / pilonnement).
- **Angles** : roulis positif tribord vers le bas, tangage positif étrave vers le haut, cap vrai de 0 à 360° dans le sens horaire. **Pilonnement** : positif vers le haut (à confirmer sur un HS75 réel, voir § 8). **Angle de barre** : positif à tribord (à confirmer).
- **Profondeur** : positive vers le bas, toujours accompagnée de sa référence (voir § 3).

## 2. Modèle interne (cœur HydroBridge)

### Capteur (registre)
`SensorId` (entier) → nom, type (GNSS, sondeur, compas, centrale d'attitude, célérimètre, thermomètre, pilote…), fabricant / modèle si connus, transport (bus OpenCPN, COM3, UDP:10110, fichier…), identifiant sur le transport (talker NMEA, adresse source et instance N2K, source Signal K), bras de levier, angles de montage, latence connue, **`simulated`** (vrai si la source est simulée, voir § 5).

Le registre peut être **importé d'un fichier de set HydroSim** (`hydrosim-set/1`) : mêmes conventions de repère, mêmes champs (`mount.lever_arm_m`, `mount.angles_deg`, `transducer`, talker déduit du code de message, `address` / `instance` N2K, `lag_s`). Une seule saisie pour le simulateur et pour le plugin.

### Observation (valeur ponctuelle)
| Champ | Contenu |
|---|---|
| t_instr / t_recv / t | temps instrument (facultatif), réception, corrigé |
| sensor | SensorId |
| quantity | grandeur, nommée par le chemin Signal K quand il existe (`environment.depth.belowTransducer`, `navigation.position`, `navigation.attitude`, `environment.water.temperature`…), sinon chemin propre `hydrobridge.*` |
| value | scalaire, vecteur (position, attitude) ou structure ; SI |
| quality | état (valide, douteux, rejeté, interpolé) + incertitude facultative (écart-type) |
| flags | **simulé**, **estime**, rejeu, corrigé… |
| raw | référence vers l'octet de départ dans l'archive brute |

Pour `navigation.position`, la valeur porte en plus la **qualité du fix** (voir § 2 bis) :
`fix` (code 0 à 8, ci-dessous), `valid` (statut annoncé par le récepteur), `sats_used`, `hdop`,
`dr_since` (temps du début de l'estime en cours, sinon absent).

Observation facultative **pilote automatique** (`steering.autopilot.state` : standby, auto, wind, route ;
`steering.autopilot.target.headingTrue` ; `steering.rudderAngle`), lue des PGN 127237, 127245 et des PGN
propriétaires 65340 (Navico) et 65379 (Raymarine), de la phrase RSA ou de Signal K. Elle ne modifie pas la
qualité des sondes ; elle sert à repérer les lignes tenues au pilote et les décrochages.

### Ping / échogramme (sondeurs avec données brutes : sl2/sl3, Humminbird, RSD…)
Temps, capteur, canal (primaire, secondaire, downscan, latéral bâbord / tribord), fréquence, portée min / max ou pas d'échantillonnage, échantillons (8 bits pour .sl2/.sl3 d'après la rétro-ingénierie publique ; 16 bits possibles pour d'autres formats), fond détecté par l'instrument, réglages (gain, puissance) si connus.

### Sonde (produit final du traitement)
| Champ | Contenu |
|---|---|
| t | temps corrigé de l'émission |
| lat, lon | position de l'empreinte (bras de levier et attitude appliqués) |
| z | profondeur (m, positive vers le bas) |
| zref | `surface` (sous la surface instantanée, toutes corrections navire appliquées) ou `datum` (réduite à un zéro, nommé dans `datum`) |
| tvu / thu | incertitudes verticale / horizontale estimées (m), facultatives |
| fix | code de qualité du fix de la position utilisée (§ 2 bis) |
| quality, flags | comme l'observation (dont **simulé** et **estime**) ; une sonde prend l'état le plus mauvais de ses sources |
| sensor, recipe | sondeur d'origine, identifiant de la recette de traitement |
| bi | intensité du fond (dB), facultative |
| e1, e2 | énergies du 1er et du 2e écho du fond (indices sans unité), facultatives |
| chan | voie du ping qui a donné la sonde (codes ci-dessous) |
| f_khz | fréquence de la voie (kHz) |

**Codes de voie** (`chan`) : 0 primaire (2D), 1 secondaire (2D, autre fréquence), 2 downscan, 3 latéral bâbord,
4 latéral tribord, 5 latéral combiné, 255 inconnue. Les sondes C2 ne viennent que des voies 0 à 2 : le sonar
latéral ne produit pas de sondes, seulement de l'imagerie (sa hauteur au-dessus du fond sert au traitement).
Correspondance Lowrance `.sl2` / `.sl3` (numéro de voie du journal) : 0 → 0, 1 → 1, 2 → 2, 3 → 3, 4 → 4, 5 → 5 ;
les autres numéros (ex. 9, 3D des `.sl3`) → 255 ; les autres formats ont leur table dans le décodeur.

**Attributs de fond : valeurs relatives, non étalonnées.** Elles ne se comparent qu'à appareil, voie, fréquence et
réglages égaux. La normalisation appliquée (profondeur, gain, réglages de l'appareil) est une étape de la recette,
nommée dans la recette. Les attributs ne changent pas la qualité de la sonde.

Remarque : un sondeur à faisceau large mesure la **portée minimale** dans son cône, pas la portée sur l'axe. Sur fond en pente, l'empreinte réelle n'est donc pas sous l'axe ; la recette doit dire quelle hypothèse est appliquée (HydroSim écrit les deux dans sa vérité terrain pour mesurer l'écart).

### Recette
Liste ordonnée des traitements appliqués (nom, version, paramètres) + configuration du navire (bras de levier, tirant d'eau) ; identifiant = empreinte (hachage) du contenu. Enregistrée avec toute donnée traitée.

### Produit d'imagerie (rangé dans la base C3)
Mosaïque de sonar latéral ou couche d'attribut de fond, écrite par HydroBridge dans **sa propre base `.pdi`**
(§ 4 bis) : nature (`mosaic`, `bottom_intensity`, `hardness`), voie(s) et fréquence, unité (`dB` ou `niveau`),
valeur absente, étirement 2–98 %, pas du pixel, emprise, couverture (polygone GeoJSON WGS84), session, recette,
date, **simulé**. Le format des fichiers et des tuiles est celui de PersonalDepth (`bathycore/c3`).

### Contact (rangé dans la base C3)
| Champ | Contenu |
|---|---|
| id | UUID |
| t | µs UTC (ping où le contact est repéré) |
| lat, lon | position (WGS84) |
| kind | `wreck` (épave), `rock` (roche), `structure`, `other` |
| label, note | texte libre |
| size_m | longueur, largeur, hauteur estimées (m ; hauteur par l'ombre), chacune facultative |
| origin | `operator` (repéré à la main) ou `detection` |
| state | `proposed`, `validated`, `rejected` |
| confidence | 0 à 1 (détection), facultative |
| thumb | vignette PNG + emprise (dans le fichier, pas dans les messages) |
| session, recipe, simulated | provenance |

## 2 bis. Qualité GNSS

**Constat (essai HydroSim du 2026-11-27, OpenCPN 5.14.2).** Pendant 90 s d'estime annoncée correctement sur
les trois chemins (0183 direct : RMC `V … E`, GGA qualité 6 ; NMEA 2000 : PGN 129029 méthode 6 ; passerelle
convertisseuse : mêmes phrases en talker II), OpenCPN a continué d'afficher et de faire avancer le bateau, sans
alarme. Sa position interne (`position-fix`, `basic-nav-data`) ne garde ni le statut, ni le mode, ni la
méthode. Son nombre de satellites est trompeur en NMEA 2000 (17 = satellites en vue du 129540, alors que le
129029 annonce 0 satellite utilisé).

**Règle.** HydroBridge ne prend **pas** la position déjà interprétée par OpenCPN (`SetPositionFixEx`) pour
positionner les sondes : il lit lui-même les messages bruts sur **ses propres connexions** (liaison directe,
architecture § 6), pour garder la qualité du fix ; l'écoute des phrases et PGN de l'API de communication des
greffons n'est qu'un mode de secours (`via = opencpn`).

**Code `fix`** (codes de qualité GGA ; même numérotation que la méthode du PGN 129029) :

| Code | Méthode | 0183 : mode RMC / GLL / VTG / GNS | 0183 : statut RMC / GLL | Signal K `methodQuality` | État de l'observation |
|---|---|---|---|---|---|
| 0 | aucun fix | N | V | no GPS | rejeté (pas de position) |
| 1 | GNSS autonome | A | A | GNSS Fix | valide |
| 2 | DGNSS | D | A | DGNSS fix | valide |
| 3 | GNSS précis | P | A | Precise GNSS | valide |
| 4 | RTK fixe | R | A | RTK fixed integer | valide |
| 5 | RTK flottant | F | A | RTK float | valide |
| 6 | estime | E | V | Estimated (DR) mode | douteux, puis rejeté (ci-dessous) |
| 7 | saisie manuelle | M | V | Manual input | rejeté |
| 8 | simulateur | S | V | Simulator mode | valide, **source marquée simulée** (§ 5) |

Lecture par transport :
- **NMEA 0183** : qualité de GGA si présente (la plus précise), sinon mode RMC / GLL / VTG. Un statut `V`
  force au moins « douteux », même avec un mode valide. Les anciens récepteurs (NMEA 0183 < 2.3) n'ont pas de
  mode : statut `A` ⇒ code 1, `V` ⇒ code 0. La table OpenCPN met `D` pour le RTK ; `R` / `F` (NMEA 0183 v4)
  sont lus comme 4 / 5. Satellites utilisés : champ 7 de GGA ou GSA ; **jamais** le nombre de GSV.
- **NMEA 2000** : méthode du 129029 (4 bits) ; satellites utilisés du 129029 (pas du 129540). Le champ
  « integrity » est ignoré (souvent 0, ex. Maretron). 129025 n'a pas de qualité : il prend celle du dernier
  129029 de la même source, et devient « douteux » si ce 129029 a plus de 3 s.
- **Signal K** : `navigation.gnss.methodQuality` (chaîne ci-dessus), `navigation.gnss.satellites`.

**Estime.** Le premier message à l'estime fixe `dr_since`. Les sondes restent « douteux » tant que
l'estime dure moins de `dr_max_s` (réglage, 10 s par défaut) ; au-delà, « rejeté ». Leur `thu` croît avec la
durée : `thu = thu_fix + k·SOG·(t − dr_since)` (`k` réglable, 0,05 par défaut, soit 5 % de la distance
parcourue). Le bit `estime` reste posé sur ces sondes même si l'utilisateur force leur état.

**RTK.** Le passage fixe → flottant (4 → 5) ne change pas l'état mais l'incertitude (`thu`, et `tvu` si la
réduction utilise la hauteur ellipsoïdale, § 3).

## 3. Qui réduit au zéro hydrographique ?
- Par défaut, **HydroBridge envoie des profondeurs sous la surface** (`zref = surface`) avec leur temps exact ; **PersonalDepth réduit au ZH** avec son module de marée (stations OpenCPN, FES2022, hauteurs observées). Même logique que crowd-depth : corrections navire à l'acquisition, marée en aval.
- Option : HydroBridge réduit lui-même (`zref = datum`, `datum` = « ZH », « IGN69 »…) quand il dispose d'une meilleure information (marégraphe en direct, GNSS RTK en hauteur ellipsoïdale). PersonalDepth n'applique alors aucune marée. Cette option exige un fix 4 (RTK fixe) ; en 5 la réduction est faite mais la sonde passe « douteux » ; en dessous, retour à `zref = surface`.
- PersonalDepth ne doit jamais deviner : sans `zref`, le message est refusé.

## 4. Contrat d'échange HydroBridge ↔ PersonalDepth

### Canaux
1. **Messages de plugin** (`SendPluginMessage` / `SetPluginMessage`), JSON UTF-8, envoyés depuis le fil principal (le fil d'acquisition passe par `CallAfter`). Lots toutes les 1 s par défaut (0,2 à 5 s réglable), au plus 2 000 sondes par message.
2. **Journal de session** (fichier `.hbj`, § 6) pour la persistance et les débits trop élevés pour les messages : PersonalDepth le relit à partir de la position annoncée.
3. **Fichiers de la base C3** (`.pdi`) écrits par HydroBridge pour l'imagerie et les contacts (§ 4 bis) : les messages `TILES` et `CONTACTS` signalent seulement ce qui a changé ; on ne dessine jamais à partir d'un message.

### Versions
- Identifiant de message avec la version majeure : `HYDROBRIDGE_<NOM>_V1`.
- Champ `proto` (`"1.0"`) : les champs ajoutés dans une version mineure sont ignorés par un lecteur plus ancien ; un changement incompatible crée `_V2` (les deux peuvent coexister un temps). La colonne `fix` et le bloc `gnss` de `STATUS` sont des ajouts mineurs (`proto` « 1.1 ») ; les attributs de fond, `streams[].chan` / `f_khz`, `STATUS.products` et les messages `TILES` / `CONTACTS` sont des ajouts mineurs (`proto` « 1.2 »). Un lecteur 1.1 ignore les colonnes et les messages qu'il ne connaît pas.

### Messages
Les commentaires `//` des exemples sont illustratifs : ils ne figurent pas dans le JSON réel.

**`HYDROBRIDGE_HELLO_V1`** (tout plugin → HydroBridge) : demande d'état ; corps `{"proto":"1.2","from":"PersonalDepth","version":"0.1.0-beta.9"}`.

**`HYDROBRIDGE_STATUS_V1`** (HydroBridge → tous) : au démarrage, à chaque changement (dont un changement de qualité du fix, et une hausse de `order_refused`, au plus une fois toutes les 5 s) et en réponse à HELLO.
```json
{"proto":"1.2","hb_version":"0.1.0",
 "session":"3f2a…uuid","state":"live",            // idle | live | replay | simulation
 "simulated":false,                                // vrai si AU MOINS une source active est simulée
 "sources":[{"sensor":3,"name":"Sondeur proue (DPT, UDP:10110)","simulated":false}],
 "gnss":[{"sensor":1,"fix":4,"valid":true,"sats_used":15,"hdop":0.7,"dr_since":null}],
 "streams":[{"id":1,"kind":"soundings","sensor":"Sondeur proue (DPT, COM3)",
             "zref":"surface","rate_hz":5.0,"simulated":false,
             "chan":0,"f_khz":200,                  // facultatifs (proto 1.2) : si constants pour le flux
             "order_refused":0}],                   // proto 1.2 (G5) : sondes refusées pour ordre, depuis le début de session
 "products":[{"base":"D:/…/Sessions/2026-11-27_0930_3f2a/imagerie",   // proto 1.2
              "kind":"mosaic","chan":5,"f_khz":455,"unit":"niveau","simulated":false},
             {"base":"D:/…/Sessions/2026-11-27_0930_3f2a/imagerie",
              "kind":"contacts","simulated":false}],
 "journal":{"path":"D:/…/2026-11-11_0930.hbj","records":12345}}
```

**`HYDROBRIDGE_SOUNDINGS_V1`** (HydroBridge → tous) : lot de sondes, en colonnes pour rester compact.
```json
{"proto":"1.2","session":"3f2a…","stream":1,"seq":4182,
 "zref":"surface","datum":null,"simulated":false,
 "t0":1794393000123456,                       // µs UTC
 "dt":[0,200000,400000],                       // µs depuis t0
 "lat":[48.38012,48.38015,48.38018],
 "lon":[-4.49231,-4.49229,-4.49227],
 "z":[12.43,12.40,12.38],
 "q":[0,0,1],                                   // 0 valide, 1 douteux, 2 rejeté
 "fix":[4,4,6],                                 // facultatif (proto 1.1) : code § 2 bis
 "tvu":[0.15,0.15,0.20],                        // facultatif
 "bi":[-21.4,-21.9,null],                       // facultatif (proto 1.2) : intensité du fond, dB
 "e1":[0.62,0.60,null],"e2":[0.18,0.17,null],   // facultatifs (proto 1.2) : 1er et 2e écho
 "chan":[0,0,0],"f_khz":[200,200,200]}          // facultatifs si donnés par flux dans STATUS
```
- `seq` croît de 1 par message et par session : un trou signale une perte (PersonalDepth complète alors depuis le journal).
- **Ordre** (G5, même règle que le `.hbj`, § 6.5) : dans un lot, `dt` est croissant ou égal ; d'un lot au suivant du
  même flux, le premier `t` n'est jamais antérieur au dernier `t` du lot précédent. Les flux sont indépendants.
  HydroBridge n'envoie pas une sonde qui violerait cet ordre : il la compte dans `STATUS.streams[].order_refused`.
- `simulated` d'un lot est vrai dès que l'une des sources ayant servi à calculer ces sondes (sondeur, position, attitude…) est simulée.
- `simulated:true` : PersonalDepth affiche « SIMULATION » et ne mélange jamais ces sondes aux sources réelles.
- Les sondes « rejeté » sont envoyées (pour l'affichage et le contrôle) ; PersonalDepth ne les met pas en grille.
- Colonnes facultatives : absentes = inconnues pour tout le lot ; `null` = inconnue pour cette sonde. Toutes les
  colonnes présentes ont la même longueur que `z`. `chan` / `f_khz` d'une colonne priment sur ceux du flux.

**`HYDROBRIDGE_JOURNAL_V1`** (HydroBridge → tous, toutes les ~5 s) : `{"session":"…","path":"…","records":N}` — nombre d'enregistrements complets écrits.

**`HYDROBRIDGE_SESSION_END_V1`** : fin d'enregistrement ; `{"session":"…","records":N,"recipe":"…"}`.

**`HYDROBRIDGE_TILES_V1`** (HydroBridge → tous, `proto` 1.2) : un lot de tuiles d'imagerie vient d'être validé
dans une base `.pdi` de HydroBridge (au plus un message par seconde et par base).
```json
{"proto":"1.2","session":"3f2a…","seq":57,
 "base":"D:/…/Sessions/2026-11-27_0930_3f2a/imagerie",   // dossier de la base .pdi (lecture seule pour l'afficheur)
 "source":1,                                              // identifiant de la source dans cette base
 "kind":"mosaic",                                         // mosaic | bottom_intensity | hardness
 "cells":["…nom de cellule….pdi"],                        // fichiers touchés (noms du format C3)
 "bbox":[-4.4950,48.3790,-4.4870,48.3830],                // ouest, sud, est, nord (WGS84) de la partie changée
 "level":19,                                              // niveau natif écrit ; la pyramide au-dessus est à jour
 "final":false,                                           // vrai : la source ne changera plus (fin de mosaïque)
 "simulated":false}
```
- `seq` croît de 1 par base et par session ; un trou ⇒ l'afficheur relit toute l'emprise de la source.
- Sans ces messages (plugin absent, démarrage tardif), l'afficheur relit la base à l'ouverture : rien n'est perdu.
- Les champs `base`, `session`, `seq`, `bbox`, `level` sont obligatoires ; les autres facultatifs.

**`HYDROBRIDGE_CONTACTS_V1`** (HydroBridge → tous, `proto` 1.2) : contacts ajoutés, modifiés ou retirés dans la
table `contacts` d'une base `.pdi` de HydroBridge.
```json
{"proto":"1.2","session":"3f2a…","seq":4,
 "base":"D:/…/Sessions/2026-11-27_0930_3f2a/imagerie",
 "op":"upsert",                                           // upsert | delete
 "contacts":[{"id":"9b1c…uuid","t":1794393012400000,"lat":48.38101,"lon":-4.49077,
              "kind":"wreck","label":"Épave ?","size_m":[14.0,4.5,2.1],
              "origin":"operator","state":"proposed","confidence":null,
              "thumb":true,"simulated":false}]}
```
- Le message donne de quoi afficher tout de suite ; la référence reste la table du fichier (vignette comprise).
- `delete` ne porte que `id` ; un contact « rejected » n'est pas retiré (il reste visible si l'afficheur le permet).
- Les validations / rejets faits dans PersonalDepth restent dans **sa** base (surcouche par UUID, D8) ; ils ne
  reviennent pas à HydroBridge par message.
- `seq` : comme `TILES`, compteur propre aux contacts de la base.

Aucune commande de PersonalDepth vers HydroBridge en v1 (hormis HELLO) : HydroBridge reste seul maître de l'acquisition.

## 4 bis. Produits écrits dans la base C3 (imagerie, couverture, contacts)

Application des règles D2 de l'architecture générale (§ 3.1) :
1. HydroBridge écrit **sa propre base `.pdi`** par session (dossier `imagerie` de la session) avec la bibliothèque
   `bathycore/c3` ; il n'écrit jamais dans une base créée par PersonalDepth. PersonalDepth la **rattache** en
   lecture seule (annoncée par `STATUS.products`) et peut ensuite l'intégrer à sa propre base.
2. **Un seul écrivain** par base : HydroBridge (plugin) sur la machine d'OpenCPN. SQLite en mode WAL ; validation
   par lot de tuiles, puis message `TILES`.
3. Service autonome sur une autre machine (Raspberry Pi) : il transmet les produits au plugin, qui écrit la base
   locale (transport interne à HydroBridge, hors contrat).
4. Mosaïque en direct : tuiles au niveau natif écrites au fil des pings (plus souvent par lot d'une seconde), pyramide
   recalculée sur l'emprise changée avant le message ; `final` à la fin de la session ou de la mosaïque.
5. Couches d'attributs de fond : **pas** écrites par HydroBridge en v1 — PersonalDepth les met en grille à partir des
   sondes C2 (architecture § 3.2). HydroBridge peut en écrire plus tard en post-traitement (`kind` prévu).
6. Exports : GeoTIFF pour toute mosaïque ; GPX des contacts à la demande (jamais automatique).
7. Tout est marqué **simulé** si une source simulée y a contribué (sondeur, position, attitude).
8. Le schéma `.pdi` (unité, couverture, table `contacts`, base rattachée) est fixé par **PersonalDepth** ; ce
   contrat n'en reprend que ce qui est nécessaire aux messages. Version du format exigée par HydroBridge : à
   annoncer par PersonalDepth (§ 8, point 12).

## 5. Sources simulées (HydroSim)

Une trame NMEA ou un PGN ne dit pas d'où il vient ; HydroBridge marque donc une source comme simulée par l'un de ces moyens, dans cet ordre :
1. **Réglage de la connexion** dans HydroBridge : case « source simulée » (toujours prioritaire).
2. **Import d'un set HydroSim** : tous les capteurs importés sont simulés.
3. **Phrase propriétaire `$PHBSIM`** reçue sur une connexion NMEA 0183 :
   `$PHBSIM,1,<session>,<nom du set>,<t_sim>,<n°>*hh` (1 Hz). Dès qu'elle est vue, toute la connexion est marquée simulée pour le reste de la session ; `<session>` est recopié dans `STATUS` et dans le journal.
   Pour les flux NMEA 2000 (passerelles), seuls les moyens 1, 2 et 4 s'appliquent ; les appareils simulés s'annoncent aussi avec la version de modèle « SIMULATED » dans le PGN 126996.
4. **Mode simulateur du récepteur** (code `fix` 8 : mode `S`, méthode 8, « Simulator mode ») : la source de position est marquée simulée tant qu'elle l'annonce.

Conséquences :
- `state = "simulation"` quand toutes les sources actives sont simulées ; `simulated:true` dans `STATUS` et les lots dès qu'une seule l'est (cas mixte : par exemple un GNSS réel et un sondeur simulé).
- **Vérité terrain** : HydroSim écrit `truth_nav.csv` et `truth_depth.csv` (temps en µs UTC, empreinte réelle, fond sous la surface et sous le ZH, marée), et `faults.csv` (défauts injectés, dont les périodes d'estime `gnss_dr`). Un outil de comparaison pourra apparier par temps les sondes du journal `.hbj` et ces fichiers pour chiffrer l'erreur de chaque étape de la recette, et vérifier que les sondes acquises à l'estime ont bien été marquées.

## 6. Journal de session (`.hbj`)

Fichier binaire **petit-boutien**, en ajout seul : un entête, puis des enregistrements de taille fixe annoncée
par l'entête. Produit en direct (journal de session) et en post-traitement (export d'une recette). Les afficheurs ne
lisent que ce fichier et les messages, jamais le projet de traitement ni le brut.

### 6.1 Entête
| Décalage | Type | Champ |
|---|---|---|
| 0 | char[4] | signature `HBJ1` |
| 4 | uint16 | version du format (1) |
| 6 | uint16 | **taille d'un enregistrement** (octets) : 36 ou 52 en v1 |
| 8 | uint32 | taille de l'entête (début du premier enregistrement, multiple de 8) |
| 12 | uint32 | **masque des champs présents** (§ 6.3) |
| 16 | uint16 | drapeaux : bit 0 simulé, bit 1 `zref = datum` |
| 18 | uint16 | réservé (0) |
| 20 | uint8[16] | identifiant de session (UUID) |
| 36 | uint32 | taille du bloc JSON qui suit |
| 40 | UTF-8 | bloc JSON : `{"hb_version", "proto", "datum", "recipe", "hydrosim_session", "created_us", "streams":[{"id","sensor","chan","f_khz","zref"}]}` ; puis octets nuls jusqu'à la taille de l'entête |

### 6.2 Enregistrement
| Décalage | Type | Champ |
|---|---|---|
| 0 | int64 | t (µs UTC) |
| 8 | double | lat (degrés) |
| 16 | double | lon (degrés) |
| 24 | float32 | z (m, positive vers le bas) |
| 28 | float32 | tvu (m), NaN si absente |
| 32 | uint16 | qualité et drapeaux (§ 6.4) |
| 34 | uint16 | 12 bits bas : flux (`stream`, 0 à 4 095) ; 4 bits hauts : code `fix` (§ 2 bis) |
| **36** | float32 | `bi` (dB), NaN si absent |
| 40 | float32 | `e1`, NaN si absent |
| 44 | float32 | `e2`, NaN si absent |
| 48 | uint16 | `f_khz`, 0 si inconnue |
| 50 | uint8 | `chan`, 255 si inconnue |
| 51 | uint8 | réservé (0) |

Les octets 36 à 51 (extension de 16 octets) n'existent que si la taille d'enregistrement vaut 52 ou plus.

### 6.3 Masque des champs (`uint32`)
bit 0 `tvu` · bit 1 `fix` · bit 2 `bi` · bit 3 `e1` · bit 4 `e2` · bit 5 `f_khz` · bit 6 `chan` ·
bits 7 à 31 réservés. Les champs t, lat, lon, z, qualité et flux sont toujours présents. Un champ dont le bit est à
0 est inconnu même si ses octets existent.

### 6.4 Qualité et drapeaux (`uint16`, octet 32)
bits 0–1 état (0 valide, 1 douteux, 2 rejeté, 3 interpolé) · bit 2 simulé · bit 3 estime · bit 4 rejeu ·
bit 5 édité (état forcé par l'utilisateur) · bits 6 à 15 réservés.

### 6.5 Règles de lecture et d'écriture
- **Version du format** (G3, architecture § 3.2) : elle ne change que pour une modification **incompatible** ; un
  lecteur **refuse** un fichier de version inconnue (≠ 1 aujourd'hui) avec un message clair, sans lecture partielle.
  Les ajouts compatibles passent **uniquement** par la taille d'enregistrement et le masque des champs.
- **Champ absent** (G4, architecture § 3.2) : un champ dont le bit du masque est à 0 est **inconnu, quels que soient
  ses octets** (l'écrivain y met 0 pour `fix`, 255 pour `chan`, NaN pour les flottants). L'API de `bathycore/model`
  rend **255** pour un code inconnu (`fix` : `kFixUnknown` ; `chan`) : un `fix` absent n'est jamais lu comme le code 0
  « aucun fix ». Un écrivain refuse un `fix` > 15 quand le bit est à 1.
- **Ordre des sondes** (G5, architecture § 3.2) : dans un même flux (`stream`), les sondes sont écrites par `t`
  **croissant ou égal** ; des flux différents peuvent s'entremêler. Un lecteur qui a besoin de l'ordre global trie
  lui-même, ou lit flux par flux. L'écrivain de `bathycore/model` **refuse** une sonde plus ancienne que la précédente
  du même flux : erreur rendue à l'appelant, jamais d'abandon silencieux. Un **export de post-traitement trie chaque
  flux** avant d'écrire. **En direct**, la recette garantit l'ordre : une correction du modèle d'horloge ou de
  latence s'applique **progressivement**, sans faire reculer `t` dans un flux ; une sonde refusée malgré tout n'est
  ni écrite ni envoyée, elle est **comptée** (`STATUS.streams[].order_refused`, § 4) et reste récupérable par le
  post-traitement à partir du brut.
- Tout lecteur avance de **la taille d'enregistrement de l'entête** et ignore les octets qu'il ne connaît pas ;
  il ignore les bits réservés. Une taille plus petite que 36 ⇒ fichier refusé.
- Nombre d'enregistrements = ⌊(taille du fichier − taille de l'entête) / taille d'enregistrement⌋ : après un arrêt
  brutal, le dernier enregistrement incomplet est ignoré.
- Écriture par blocs avec `flush` toutes les secondes ; l'entête est écrit une fois, à la création, et n'est
  plus modifié (le nombre d'enregistrements n'y figure pas).
- Un écrivain qui n'a pas d'attributs de fond écrit des enregistrements de 36 octets (masque bits 2 à 6 à 0).
- Lecture et écriture : `bathycore/model` (une seule implémentation pour HydroBridge et PersonalDepth).
- La ligne de commande exporte en CSV (lisible par l'import « format personnalisé » de PersonalDepth).
- L'archive brute (C1) est un fichier séparé au format **MCAP** (`.hbr.mcap`, retenu, architecture D5), pour le
  post-traitement ; elle suit les **règles MCAP** de l'architecture (§ 3) : `MCAP_PUBLIC` vide, ouverture par notre
  propre couche de fichiers (note fichiers v0.2, § 2.0). HydroSim pourra en produire pour servir de référence de rejeu.
- Le `.hbj` lui-même est ouvert par la même couche (`bathycore/util` : chemins UTF-8 sous Windows, positions 64 bits,
  convention D9).

## 7. Côté PersonalDepth (comportement attendu, v1)
- Déclare `WANTS_PLUGIN_MESSAGING`, envoie HELLO à l'activation ; sans réponse, fonctionnement normal sans direct.
- Couche « direct » : sondes de la session affichées tout de suite (points colorés par la palette, trace), réduction au ZH par le module de marée si `zref = surface`. Sondes « douteux » et « rejeté » dessinées autrement (contour, gris) ; bandeau « GNSS À L'ESTIME » quand `STATUS.gnss` l'annonce.
- Mise en grille périodique dans une source temporaire « Direct » (classe dédiée), sans interpolation ou avec la règle des levés en lignes ; seules les sondes « valide » (et « douteux » si l'utilisateur le choisit) y entrent.
- **Attributs de fond** (`proto` 1.2) : lus dans `SOUNDINGS` et `.hbj` ; **pas** mis dans les tuiles de profondeur
  `.pdb` ; mis en grille en couches d'imagerie (intensité du fond, dureté) séparées par appareil, voie et fréquence,
  affichées avec les réglages de la couche *Imagerie*.
- **Imagerie et contacts** : à `STATUS.products`, rattacher la base annoncée (lecture seule) ; à chaque `TILES`,
  relire les tuiles de l'emprise ; à chaque `CONTACTS`, mettre à jour l'affichage (symbole par nature, libellé,
  vignette au clic lue dans le fichier, filtre par état) ; export GPX à la demande.
- En fin de session : proposer de convertir la session en source normale par l'import habituel (relecture du journal, analyse du levé, interpolation, priorités). **Refuser** la conversion en source normale d'une session simulée, sauf demande explicite (elle reste marquée simulée).

## 8. Points à trancher
1. Réduction au ZH : par défaut côté PersonalDepth (proposé), option côté HydroBridge.
2. ~~Journal binaire `.hbj`~~ → retenu (§ 6).
3. JSON en colonnes et lots de 1 s (proposé) ; plafond de 2 000 sondes par message.
4. Préfixe des messages `HYDROBRIDGE_` (à changer si le nom change).
5. ~~Format de l'archive brute~~ → **fermé : MCAP** (architecture D5 clos) ; essai réussi le 2026-11-27 sous Windows
   32 bits (MSVC x86, `msvcp140.dll` d'OpenCPN), Linux x86_64 / i686 / arm64 / armhf (`HydroBridge_pi-essai-mcap.md`) ;
   règles en vigueur : `MCAP_PUBLIC` vide, ouverture par notre propre couche (§ 6.5).
6. Signe du pilonnement (PGN 127252, XDR) : confirmer avec une capture d'un appareil réel.
7. Le fichier de set HydroSim comme format d'échange du registre des capteurs (proposé) ou un format propre à HydroBridge.
8. Hypothèse d'empreinte du sondeur (axe ou portée minimale du cône) dans la recette par défaut.
9. Estime : `dr_max_s` = 10 s et `k` = 0,05 par défaut (proposé), ou rejet immédiat de toute sonde à l'estime.
10. ~~Code `fix` dans `stream`~~ → gardé dans les 4 bits hauts (§ 6.2) ; l'enregistrement s'allonge par
    l'extension annoncée dans l'entête.
11. ~~Accès aux messages bruts~~ → connexions propres (liaison directe, architecture § 6) ; API en secours.
12. ~~Version du format `.pdi`~~ → **fermé par D7** : versions `majeure.mineure` dans `.pdb` et `.pdi`, document de
    format tenu par PersonalDepth (`PersonalDepth_pi-format-c3`) ; HydroBridge écrit une version annoncée.
13. ~~Modification des contacts depuis PersonalDepth~~ → **fermé par D8** : surcouche dans la base de PersonalDepth,
    repérée par l'UUID du contact, reprise par le post-traitement comme éditions ; ni écriture dans le fichier de
    HydroBridge, ni commande vers HydroBridge.
14. Fréquence des messages `TILES` (au plus 1 / s par base, proposé) et taille des lots de tuiles.
15. Codes de voie (`chan`) : table du § 2 à confirmer pour Humminbird et Garmin (décodeurs).
16. Format de la recette (liste des étapes, paramètres, empreinte) : à définir (conception v0.3, § 13).
17. ~~Ordre des sondes, champ absent~~ → **fermés par G4 et G5** (architecture v0.9, § 3.2) : § 4 et § 6.5 ; écrivain
    de `bathycore/model` `v0.1.1`.
