# HydroBridge_pi — Modèle de données et contrat d'échange avec PersonalDepth (v0.2, brouillon)

Statut : brouillon du 2026-11-25, à valider ; rien d'implémenté côté plugin. Remplace la v0 du 2026-11-11
(conservée à côté). Complète `HydroBridge_pi-conception.md` (document cité mais absent du dossier du projet).
Points à trancher : voir la dernière partie.

Changements depuis la v0 :
- § 2 : le registre des capteurs peut être importé d'un fichier de set HydroSim ; chaque capteur porte un drapeau `simulated`.
- § 4 : règles précises pour le drapeau `simulated` ; `STATUS` liste les sources ; les commentaires `//` des exemples sont signalés comme illustratifs.
- § 5 (nouveau) : sources simulées (HydroSim) : détection, isolement, vérité terrain.
- § 6 : l'entête du journal `.hbj` mémorise si la session est simulée et l'identifiant de session HydroSim.
- § 8 : nouveaux points à trancher.

## 1. Conventions générales
- **Temps** : entier 64 bits, microsecondes depuis 1970-01-01 UTC (pas de secondes intercalaires ; les temps GPS sont convertis à la lecture). Trois temps possibles par observation : instrument (s'il en donne un), réception (horloge du PC), corrigé (après latence).
- **Unités** : SI partout dans le cœur (m, s, rad, K, Pa, m/s). Exceptions dans le contrat JSON : latitude / longitude en degrés décimaux.
- **Position** : WGS84 (lat, lon, hauteur ellipsoïdale facultative).
- **Repère navire** : origine au point de référence (PR) ; x vers l'avant, y vers tribord, z vers le bas (convention hydrographique). Chaque capteur a son bras de levier (x, y, z) et ses angles de montage dans ce repère ; la flottaison est donnée par le z de la surface au PR (statique, puis dynamique avec enfoncement / pilonnement).
- **Angles** : roulis positif tribord vers le bas, tangage positif étrave vers le haut, cap vrai de 0 à 360° dans le sens horaire. **Pilonnement** : positif vers le haut (à confirmer sur un HS75 réel, voir § 8).
- **Profondeur** : positive vers le bas, toujours accompagnée de sa référence (voir § 3).

## 2. Modèle interne (cœur HydroBridge)

### Capteur (registre)
`SensorId` (entier) → nom, type (GNSS, sondeur, compas, centrale d'attitude, célérimètre, thermomètre…), fabricant / modèle si connus, transport (bus OpenCPN, COM3, UDP:10110, fichier…), identifiant sur le transport (talker NMEA, adresse source et instance N2K, source Signal K), bras de levier, angles de montage, latence connue, **`simulated`** (vrai si la source est simulée, voir § 5).

Le registre peut être **importé d'un fichier de set HydroSim** (`hydrosim-set/1`) : mêmes conventions de repère, mêmes champs (`mount.lever_arm_m`, `mount.angles_deg`, `transducer`, talker déduit du code de message, `address` / `instance` N2K, `lag_s`). Une seule saisie pour le simulateur et pour le plugin.

### Observation (valeur ponctuelle)
| Champ | Contenu |
|---|---|
| t_instr / t_recv / t | temps instrument (facultatif), réception, corrigé |
| sensor | SensorId |
| quantity | grandeur, nommée par le chemin Signal K quand il existe (`environment.depth.belowTransducer`, `navigation.position`, `navigation.attitude`, `environment.water.temperature`…), sinon chemin propre `hydrobridge.*` |
| value | scalaire, vecteur (position, attitude) ou structure ; SI |
| quality | état (valide, douteux, rejeté, interpolé) + incertitude facultative (écart-type) |
| flags | **simulé**, rejeu, corrigé… |
| raw | référence vers l'octet de départ dans l'archive brute |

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
| quality, flags | comme l'observation (dont **simulé**) |
| sensor, recipe | sondeur d'origine, identifiant de la recette de traitement |

Remarque : un sondeur à faisceau large mesure la **portée minimale** dans son cône, pas la portée sur l'axe. Sur fond en pente, l'empreinte réelle n'est donc pas sous l'axe ; la recette doit dire quelle hypothèse est appliquée (HydroSim écrit les deux dans sa vérité terrain pour mesurer l'écart).

### Recette
Liste ordonnée des traitements appliqués (nom, version, paramètres) + configuration du navire (bras de levier, tirant d'eau) ; identifiant = empreinte (hachage) du contenu. Enregistrée avec toute donnée traitée.

## 3. Qui réduit au zéro hydrographique ?
- Par défaut, **HydroBridge envoie des profondeurs sous la surface** (`zref = surface`) avec leur temps exact ; **PersonalDepth réduit au ZH** avec son module de marée (stations OpenCPN, FES2022, hauteurs observées). Même logique que crowd-depth : corrections navire à l'acquisition, marée en aval.
- Option : HydroBridge réduit lui-même (`zref = datum`, `datum` = « ZH », « IGN69 »…) quand il dispose d'une meilleure information (marégraphe en direct, GNSS RTK en hauteur ellipsoïdale). PersonalDepth n'applique alors aucune marée.
- PersonalDepth ne doit jamais deviner : sans `zref`, le message est refusé.

## 4. Contrat d'échange HydroBridge ↔ PersonalDepth

### Canaux
1. **Messages de plugin** (`SendPluginMessage` / `SetPluginMessage`), JSON UTF-8, envoyés depuis le fil principal (le fil d'acquisition passe par `CallAfter`). Lots toutes les 1 s par défaut (0,2 à 5 s réglable), au plus 2 000 sondes par message.
2. **Journal de session** (fichier) pour la persistance et les débits trop élevés pour les messages : PersonalDepth le relit à partir de la position annoncée.

### Versions
- Identifiant de message avec la version majeure : `HYDROBRIDGE_<NOM>_V1`.
- Champ `proto` (`"1.0"`) : les champs ajoutés dans une version mineure sont ignorés par un lecteur plus ancien ; un changement incompatible crée `_V2` (les deux peuvent coexister un temps).

### Messages
Les commentaires `//` des exemples sont illustratifs : ils ne figurent pas dans le JSON réel.

**`HYDROBRIDGE_HELLO_V1`** (tout plugin → HydroBridge) : demande d'état ; corps `{"proto":"1.0","from":"PersonalDepth","version":"0.1.0-beta.9"}`.

**`HYDROBRIDGE_STATUS_V1`** (HydroBridge → tous) : au démarrage, à chaque changement et en réponse à HELLO.
```json
{"proto":"1.0","hb_version":"0.1.0",
 "session":"3f2a…uuid","state":"live",            // idle | live | replay | simulation
 "simulated":false,                                // vrai si AU MOINS une source active est simulée
 "sources":[{"sensor":3,"name":"Sondeur proue (DPT, UDP:10110)","simulated":false}],
 "streams":[{"id":1,"kind":"soundings","sensor":"Sondeur proue (DPT, COM3)",
             "zref":"surface","rate_hz":5.0,"simulated":false}],
 "journal":{"path":"D:/…/2026-11-11_0930.hbj","records":12345}}
```

**`HYDROBRIDGE_SOUNDINGS_V1`** (HydroBridge → tous) : lot de sondes, en colonnes pour rester compact.
```json
{"proto":"1.0","session":"3f2a…","stream":1,"seq":4182,
 "zref":"surface","datum":null,"simulated":false,
 "t0":1794393000123456,                       // µs UTC
 "dt":[0,200000,400000],                       // µs depuis t0
 "lat":[48.38012,48.38015,48.38018],
 "lon":[-4.49231,-4.49229,-4.49227],
 "z":[12.43,12.40,12.38],
 "q":[0,0,1],                                   // 0 valide, 1 douteux, 2 rejeté
 "tvu":[0.15,0.15,0.20]}                         // facultatif
```
- `seq` croît de 1 par message et par session : un trou signale une perte (PersonalDepth complète alors depuis le journal).
- `simulated` d'un lot est vrai dès que l'une des sources ayant servi à calculer ces sondes (sondeur, position, attitude…) est simulée.
- `simulated:true` : PersonalDepth affiche « SIMULATION » et ne mélange jamais ces sondes aux sources réelles.

**`HYDROBRIDGE_JOURNAL_V1`** (HydroBridge → tous, toutes les ~5 s) : `{"session":"…","path":"…","records":N}` — nombre d'enregistrements complets écrits.

**`HYDROBRIDGE_SESSION_END_V1`** : fin d'enregistrement ; `{"session":"…","records":N,"recipe":"…"}`.

Aucune commande de PersonalDepth vers HydroBridge en v1 (hormis HELLO) : HydroBridge reste seul maître de l'acquisition.

## 5. Sources simulées (HydroSim)

Une trame NMEA ou un PGN ne dit pas d'où il vient ; HydroBridge marque donc une source comme simulée par l'un de ces moyens, dans cet ordre :
1. **Réglage de la connexion** dans HydroBridge : case « source simulée » (toujours prioritaire).
2. **Import d'un set HydroSim** : tous les capteurs importés sont simulés.
3. **Phrase propriétaire `$PHBSIM`** reçue sur une connexion NMEA 0183 :
   `$PHBSIM,1,<session>,<nom du set>,<t_sim>,<n°>*hh` (1 Hz). Dès qu'elle est vue, toute la connexion est marquée simulée pour le reste de la session ; `<session>` est recopié dans `STATUS` et dans le journal.
   Pour les flux NMEA 2000 (passerelles), seuls les moyens 1 et 2 s'appliquent ; les appareils simulés s'annoncent aussi avec la version de modèle « SIMULATED » dans le PGN 126996.

Conséquences :
- `state = "simulation"` quand toutes les sources actives sont simulées ; `simulated:true` dans `STATUS` et les lots dès qu'une seule l'est (cas mixte : par exemple un GNSS réel et un sondeur simulé).
- **Vérité terrain** : HydroSim écrit `truth_nav.csv` et `truth_depth.csv` (temps en µs UTC, empreinte réelle, fond sous la surface et sous le ZH, marée). Un outil de comparaison pourra apparier par temps les sondes du journal `.hbj` et ces fichiers pour chiffrer l'erreur de chaque étape de la recette.

## 6. Journal de session (`.hbj`)
- Fichier binaire en ajout seul, petit-boutien : entête (signature `HBJ1`, version, taille d'enregistrement, session, zref / datum, recette, **drapeau simulé, identifiant de session HydroSim s'il est connu**) puis enregistrements de taille fixe.
- Enregistrement « sonde » (36 octets) : t (int64 µs), lat, lon (double), z (float), tvu (float), quality / flags (uint16, dont le bit « simulé »), stream (uint16).
- Écrit par blocs avec `flush` périodique : après un plantage, le lecteur ignore le dernier enregistrement incomplet.
- La ligne de commande exporte en CSV (lisible par l'import « format personnalisé » de PersonalDepth) ; PersonalDepth peut aussi lire `.hbj` directement.
- L'archive brute (octets reçus de chaque source, horodatés) est un fichier séparé (`.hbr`, à définir), pour le post-traitement. HydroSim pourra produire ce format directement pour servir de référence de rejeu.

## 7. Côté PersonalDepth (comportement attendu, v1)
- Déclare `WANTS_PLUGIN_MESSAGING`, envoie HELLO à l'activation ; sans réponse, fonctionnement normal sans direct.
- Couche « direct » : sondes de la session affichées tout de suite (points colorés par la palette, trace), réduction au ZH par le module de marée si `zref = surface`.
- Mise en grille périodique dans une source temporaire « Direct » (classe dédiée), sans interpolation ou avec la règle des levés en lignes.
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
