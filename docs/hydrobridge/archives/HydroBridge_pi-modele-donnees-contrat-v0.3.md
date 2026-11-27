# HydroBridge_pi — Modèle de données et contrat d'échange avec PersonalDepth (v0.3, brouillon)

Statut : brouillon du 2026-11-27, à valider ; rien d'implémenté côté plugin. Remplace la v0.2 du 2026-11-25
(conservée à côté). Complète `HydroBridge_pi-conception.md` (document cité mais absent du dossier du projet).
Points à trancher : voir la dernière partie.

Changements depuis la v0.2 :
- § 2 : l'observation de position porte la **qualité du fix** (méthode GNSS, statut, satellites utilisés) ;
  bit `estime` dans les drapeaux ; observation facultative du pilote automatique.
- § 2 bis (nouveau) : **qualité GNSS** — lecture par transport, correspondance avec l'état de l'observation,
  règle pour les sondes acquises à l'estime. Motivé par l'essai HydroSim du 2026-11-27 : OpenCPN 5.14.2 ne
  rejette pas une position à l'estime.
- § 4 : `SOUNDINGS` ajoute la colonne facultative `fix` ; `STATUS` donne la qualité courante de chaque source
  de position.
- § 5 : le mode `S` (simulateur) d'un récepteur marque la source comme simulée.
- § 8 : nouveaux points à trancher (9 à 11).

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

Remarque : un sondeur à faisceau large mesure la **portée minimale** dans son cône, pas la portée sur l'axe. Sur fond en pente, l'empreinte réelle n'est donc pas sous l'axe ; la recette doit dire quelle hypothèse est appliquée (HydroSim écrit les deux dans sa vérité terrain pour mesurer l'écart).

### Recette
Liste ordonnée des traitements appliqués (nom, version, paramètres) + configuration du navire (bras de levier, tirant d'eau) ; identifiant = empreinte (hachage) du contenu. Enregistrée avec toute donnée traitée.

## 2 bis. Qualité GNSS

**Constat (essai HydroSim du 2026-11-27, OpenCPN 5.14.2).** Pendant 90 s d'estime annoncée correctement sur
les trois chemins (0183 direct : RMC `V … E`, GGA qualité 6 ; NMEA 2000 : PGN 129029 méthode 6 ; passerelle
convertisseuse : mêmes phrases en talker II), OpenCPN a continué d'afficher et de faire avancer le bateau, sans
alarme. Sa position interne (`position-fix`, `basic-nav-data`) ne garde ni le statut, ni le mode, ni la
méthode. Son nombre de satellites est trompeur en NMEA 2000 (17 = satellites en vue du 129540, alors que le
129029 annonce 0 satellite utilisé).

**Règle.** HydroBridge ne prend **pas** la position déjà interprétée par OpenCPN (`SetPositionFixEx`) pour
positionner les sondes : il lit lui-même les messages bruts (écoute des phrases et PGN de l'API de
communication des greffons, ou ses propres connexions), pour garder la qualité du fix.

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
2. **Journal de session** (fichier) pour la persistance et les débits trop élevés pour les messages : PersonalDepth le relit à partir de la position annoncée.

### Versions
- Identifiant de message avec la version majeure : `HYDROBRIDGE_<NOM>_V1`.
- Champ `proto` (`"1.0"`) : les champs ajoutés dans une version mineure sont ignorés par un lecteur plus ancien ; un changement incompatible crée `_V2` (les deux peuvent coexister un temps). La colonne `fix` et le bloc `gnss` de `STATUS` sont des ajouts mineurs (`proto` « 1.1 »).

### Messages
Les commentaires `//` des exemples sont illustratifs : ils ne figurent pas dans le JSON réel.

**`HYDROBRIDGE_HELLO_V1`** (tout plugin → HydroBridge) : demande d'état ; corps `{"proto":"1.1","from":"PersonalDepth","version":"0.1.0-beta.9"}`.

**`HYDROBRIDGE_STATUS_V1`** (HydroBridge → tous) : au démarrage, à chaque changement (dont un changement de qualité du fix) et en réponse à HELLO.
```json
{"proto":"1.1","hb_version":"0.1.0",
 "session":"3f2a…uuid","state":"live",            // idle | live | replay | simulation
 "simulated":false,                                // vrai si AU MOINS une source active est simulée
 "sources":[{"sensor":3,"name":"Sondeur proue (DPT, UDP:10110)","simulated":false}],
 "gnss":[{"sensor":1,"fix":4,"valid":true,"sats_used":15,"hdop":0.7,"dr_since":null}],
 "streams":[{"id":1,"kind":"soundings","sensor":"Sondeur proue (DPT, COM3)",
             "zref":"surface","rate_hz":5.0,"simulated":false}],
 "journal":{"path":"D:/…/2026-11-11_0930.hbj","records":12345}}
```

**`HYDROBRIDGE_SOUNDINGS_V1`** (HydroBridge → tous) : lot de sondes, en colonnes pour rester compact.
```json
{"proto":"1.1","session":"3f2a…","stream":1,"seq":4182,
 "zref":"surface","datum":null,"simulated":false,
 "t0":1794393000123456,                       // µs UTC
 "dt":[0,200000,400000],                       // µs depuis t0
 "lat":[48.38012,48.38015,48.38018],
 "lon":[-4.49231,-4.49229,-4.49227],
 "z":[12.43,12.40,12.38],
 "q":[0,0,1],                                   // 0 valide, 1 douteux, 2 rejeté
 "fix":[4,4,6],                                 // facultatif (proto 1.1) : code § 2 bis
 "tvu":[0.15,0.15,0.20]}                         // facultatif
```
- `seq` croît de 1 par message et par session : un trou signale une perte (PersonalDepth complète alors depuis le journal).
- `simulated` d'un lot est vrai dès que l'une des sources ayant servi à calculer ces sondes (sondeur, position, attitude…) est simulée.
- `simulated:true` : PersonalDepth affiche « SIMULATION » et ne mélange jamais ces sondes aux sources réelles.
- Les sondes « rejeté » sont envoyées (pour l'affichage et le contrôle) ; PersonalDepth ne les met pas en grille.

**`HYDROBRIDGE_JOURNAL_V1`** (HydroBridge → tous, toutes les ~5 s) : `{"session":"…","path":"…","records":N}` — nombre d'enregistrements complets écrits.

**`HYDROBRIDGE_SESSION_END_V1`** : fin d'enregistrement ; `{"session":"…","records":N,"recipe":"…"}`.

Aucune commande de PersonalDepth vers HydroBridge en v1 (hormis HELLO) : HydroBridge reste seul maître de l'acquisition.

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
- Fichier binaire en ajout seul, petit-boutien : entête (signature `HBJ1`, version, taille d'enregistrement, session, zref / datum, recette, **drapeau simulé, identifiant de session HydroSim s'il est connu**) puis enregistrements de taille fixe.
- Enregistrement « sonde » (36 octets) : t (int64 µs), lat, lon (double), z (float), tvu (float), quality / flags (uint16, dont les bits « simulé » et « estime »), stream (uint16, dont 4 bits hauts = code `fix`, ce qui limite à 4 096 flux).
- Écrit par blocs avec `flush` périodique : après un plantage, le lecteur ignore le dernier enregistrement incomplet.
- La ligne de commande exporte en CSV (lisible par l'import « format personnalisé » de PersonalDepth) ; PersonalDepth peut aussi lire `.hbj` directement.
- L'archive brute (octets reçus de chaque source, horodatés) est un fichier séparé (`.hbr`, à définir), pour le post-traitement. HydroSim pourra produire ce format directement pour servir de référence de rejeu.

## 7. Côté PersonalDepth (comportement attendu, v1)
- Déclare `WANTS_PLUGIN_MESSAGING`, envoie HELLO à l'activation ; sans réponse, fonctionnement normal sans direct.
- Couche « direct » : sondes de la session affichées tout de suite (points colorés par la palette, trace), réduction au ZH par le module de marée si `zref = surface`. Sondes « douteux » et « rejeté » dessinées autrement (contour, gris) ; bandeau « GNSS À L'ESTIME » quand `STATUS.gnss` l'annonce.
- Mise en grille périodique dans une source temporaire « Direct » (classe dédiée), sans interpolation ou avec la règle des levés en lignes ; seules les sondes « valide » (et « douteux » si l'utilisateur le choisit) y entrent.
- En fin de session : proposer de convertir la session en source normale par l'import habituel (relecture du journal, analyse du levé, interpolation, priorités). **Refuser** la conversion en source normale d'une session simulée, sauf demande explicite (elle reste marquée simulée).

## 8. Points à trancher
1. Réduction au ZH : par défaut côté PersonalDepth (proposé), option côté HydroBridge.
2. Journal binaire `.hbj` (proposé) plutôt qu'un journal texte.
3. JSON en colonnes et lots de 1 s (proposé) ; plafond de 2 000 sondes par message.
4. Préfixe des messages `HYDROBRIDGE_` (à changer si le nom change).
5. Format de l'archive brute `.hbr` et de la recette.
6. Signe du pilonnement (PGN 127252, XDR) : confirmer avec une capture d'un appareil réel.
7. Le fichier de set HydroSim comme format d'échange du registre des capteurs (proposé) ou un format propre à HydroBridge.
8. Hypothèse d'empreinte du sondeur (axe ou portée minimale du cône) dans la recette par défaut.
9. Estime : `dr_max_s` = 10 s et `k` = 0,05 par défaut (proposé), ou rejet immédiat de toute sonde à l'estime.
10. Code `fix` dans les 4 bits hauts de `stream` du `.hbj` (proposé) ou passage à un enregistrement de 40 octets.
11. Accès aux messages bruts : API de communication des greffons d'OpenCPN (proposé, une seule configuration
    des connexions) ou connexions propres à HydroBridge (indépendant d'OpenCPN, mais configuration en double).
