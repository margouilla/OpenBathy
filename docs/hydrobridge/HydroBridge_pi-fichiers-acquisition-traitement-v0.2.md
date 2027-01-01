# HydroBridge_pi — Fichiers d'acquisition et de traitement (v0.2)

Statut : 2026-11-27, **en vigueur** (format écrit et relu par HydroBridge depuis T03, 2026-11-29). Remplace la v0.1 du même jour (conservée à côté). Complète le contrat
v0.4 (`HydroBridge_pi-modele-donnees-contrat-v0.4.md`, § 6) et l'architecture générale
(`OpenCPN-architecture-generale.md`, contrats C1 et C2, niveaux L0–L4).
Révision du 2026-11-27 : **MCAP retenu pour C1** (architecture D5 clos, essai `HydroBridge_pi-essai-mcap.md`) ;
règles MCAP (§ 2.0) ; repli « format maison » abandonné (§ 2.6) ; extension `.hbr.mcap`.

Changements depuis la v0.1 :
- brut au format **MCAP** (retenu, D5) plutôt qu'un binaire maison ;
- pas de découpage par ligne : les lignes sont des **événements** ; fichiers coupés par durée / taille ;
- **liaison directe** : le brut garde les octets du transport, pas les messages déjà interprétés par OpenCPN ;
- **base de temps** : horloge monotone + repères vers l'heure système et GNSS ;
- `.hbj` = **export** stable (C2), pas la table des résultats du projet ;
- projet de traitement ouvert aux **données extérieures** (niveaux L1 à L3) ;
- intégrité : CRC par bloc, empreinte SHA-256 des fichiers fermés ;
- pings sonar enregistrés dès qu'une source sonar en direct est configurée (§ 2.5).

## 1. Rôles (rappel)

- **Acquisition** (HydroBridge, plugin ou service autonome) : ouvre les connexions, écrit le brut, applique la
  recette « direct » (causale), envoie les sondes (C2) et renvoie le flux à OpenCPN.
- **Traitement** (en direct dans HydroBridge ; en post-traitement dans un module à part, architecture § 2) :
  lit le brut et les données extérieures, applique recettes et éditions, produit des sondes.
- HydroSim est un banc d'essai : il ne retraite pas ; il peut écrire des fichiers bruts de référence pour les
  tests de rejeu.

## 2. Fichier brut (C1) : un fichier MCAP par tranche de session

### 2.0 Règles MCAP (en vigueur depuis le 2026-11-27, architecture § 3, D5 et D9)
1. **`MCAP_PUBLIC` défini vide** avant toute inclusion de `mcap/*.hpp` (option de compilation
   `MCAP_PUBLIC=`) : aucun symbole MCAP exporté par le plugin ni par le service.
2. **Fichiers ouverts par notre propre couche** (`IWritable` / `IReadable`), jamais par `FileWriter` /
   `FileReader` / `McapWriter::open(nom)` / `McapReader::open(nom)` de la bibliothèque : chemins UTF-8 sous
   Windows (`_wfopen`), positions 64 bits (`_fseeki64`, `fseeko`). L'ouverture de fichiers vient de
   `bathycore/util` ; les adaptateurs MCAP (`HbFileWriter`, `HbFileReader`, repris de l'essai) restent dans
   HydroBridge tant qu'un seul dépôt les utilise.
Avec : bibliothèque MCAP C++ **2.2.0** (en-têtes figés dans `deps/`, changer de version = annonce dans
« Général »), `MCAP_COMPRESSION_NO_LZ4` et `MCAP_COMPRESSION_NO_ZSTD`, compression des options mise
explicitement à `None`, bloc fermé et vidé chaque seconde, messages écrits par `log_time` croissant.

### Pourquoi MCAP
- Conteneur de journaux en ajout seul, indépendant du format des messages, licence MIT, enregistré à l'IANA
  (`application/vnd.mcap`).
- Bibliothèque C++ **en en-têtes seuls** (`MCAP_IMPLEMENTATION` dans un seul `.cpp`) ; compressions lz4 / zstd
  désactivables (`MCAP_COMPRESSION_NO_LZ4`, `MCAP_COMPRESSION_NO_ZSTD`) ⇒ aucune dépendance en v0.
- Bibliothèques Python, Rust, Go… : un chercheur lit le fichier sans notre code ; HydroSim peut en écrire.
- Outil `mcap` : `info`, `cat`, `filter`, `merge`, `doctor`, et **`recover`**, qui relit un fichier tronqué par
  un arrêt brutal et en refait une copie valide (index et résumé reconstruits).
- Ce qui nous manquait : canaux, index par temps, pièces jointes, métadonnées, CRC par bloc.

Contrepartie : dépendance externe (en-têtes figés dans `deps/`, version notée) et format pensé pour la
robotique. L'essai de compilation (MSVC x86 avec la `msvcp140.dll` d'OpenCPN, Linux 4 architectures) l'a validé.

### 2.1 Organisation
| Élément MCAP | Usage HydroBridge |
|---|---|
| Header `profile` | `hydrobridge` ; `library` = version de HydroBridge |
| Metadata `session` | identifiant de session, n° de fichier dans la session, version, poste, **simulé**, session HydroSim (`$PHBSIM`) |
| Attachment `registry.json` | registre des capteurs à l'ouverture : configuration HydroBridge (`hydrobridge-config/1`), seule forme dont le rejeu tire ses corrections (§ 2.7) |
| Channel par **connexion** | topic `/raw/<connexion>` ; `message_encoding` = format du transport (§ 2.2) ; métadonnées : transport (COM3 4800 8N1, UDP:10110…), `via` = `direct` ou `opencpn`, simulé |
| Message | un **message de transport** (une ligne NMEA, une trame de passerelle, un delta Signal K, un bloc d'octets) |
| Channel `/hb/events` (JSON) | début / fin de ligne, note de l'opérateur, changement de configuration (avec nouvelle pièce jointe `registry.json`), perte / retour d'une source, journal sonar référencé |
| Channel `/hb/clock` (JSON) | repères de temps (§ 3) |
| Chunks | un bloc par seconde (réglable), CRC, **sans compression** en v0 |

### 2.2 Encodages de message (`message_encoding`)
| Encodage | Contenu d'un message |
|---|---|
| `nmea0183` | une phrase telle que reçue, `$`/`!` jusqu'à `\r\n` compris, **y compris** si la somme de contrôle est fausse |
| `n2k-ydraw` | une ligne Yacht Devices RAW (une trame CAN) |
| `n2k-actisense-ascii` | une ligne Actisense N2K ASCII (un PGN) |
| `n2k-actisense-ngt1` | un message binaire NGT-1 (BST) tel que reçu, DLE/STX compris |
| `n2k-socketcan` | une trame CAN : identifiant 29 bits sur 4 octets gros-boutistes (3 bits hauts à 0), puis les 0 à 8 octets de données (4 à 12 octets) |
| `n2k-ocpn` | PGN + source + priorité + charge utile reçus par l'API d'OpenCPN (mode `via = opencpn`) |
| `signalk-delta` | un message JSON d'un serveur Signal K tel que reçu : delta, ou « hello » du serveur (un à chaque connexion) |
| `bytes` | octets lus tels quels, sans découpage connu (sondeurs propriétaires, format à décoder plus tard) |
| `ping-1d`, `ping-omniscan450` | (T19c) sonar au protocole Ping de Blue Robotics (Ping 1D, Omniscan 450 SS) : une trame entière telle que reçue, de `BR` à la somme de contrôle ; **ou** une suite d'octets hors trame (parasites, trame abîmée ou coupée), elle aussi telle que reçue : la suite des messages du canal redonne tout le flux |

On garde le **niveau transport** : les trames N2K ne sont pas réassemblées (fast-packet) dans le brut ; le
réassemblage est un traitement (L0 → L1). Les décodeurs se branchent sur l'encodage.

Écrits depuis T09 (réglage `format` de la connexion) : `n2k-ydraw` (une ligne, `\n` compris, telle que reçue),
`n2k-actisense-ascii` (une ligne), `n2k-actisense-ngt1` (une trame BST, de DLE STX à DLE ETX, octets 0x10 encore
doublés). Une ligne coupée en fin de datagramme est enregistrée telle quelle, sans `\n` : le décodeur la compte
illisible. Les octets hors trame (avant DLE STX, fins de ligne isolées) ne sont pas enregistrés ; ils sont comptés.
`signalk-delta` : écrit depuis T12 (connexion « signalk », A-VALIDER Q42 e) : chaque message texte reçu de la
WebSocket du serveur, tel quel (le `timestamp` des deltas n'est jamais utilisé : l'heure du message est sa
réception). `n2k-socketcan` : écrit depuis T13 (connexion « socketcan », A-VALIDER Q43) : chaque trame de données
à identifiant 29 bits lue sur le bus, convertie de la structure du noyau à l'octet près (trames 11 bits, distantes et
d'erreur filtrées par le noyau, jamais reçues). `n2k-ocpn` : pas encore écrit. `ping-1d` / `ping-omniscan450` :
écrits depuis T19c (réglage `format` `ping1d` / `omniscan450`) ; découpage de `libs/sonar` (`PingFramer`, somme de
contrôle vérifiée) ; le relecteur recompose le flux dans l'ordre des messages et le redécoupe (même résultat qu'en
direct) ; encodages ajoutés sans changer le reste du format (un lecteur plus ancien ignore ces canaux).

### 2.3 Temps des messages
- `log_time` : heure de réception en **ns UTC**, calculée à partir de l'horloge monotone (§ 3) ; elle ne recule
  jamais et ne saute pas.
- `publish_time` = `log_time` (l'heure de l'instrument, s'il en donne une, est lue au décodage).
- `sequence` : compteur par canal (détection des pertes).
- Le contrat C2 reste en µs ; la conversion ns → µs se fait au traitement.

### 2.4 Découpage et noms
- Pas de coupure par ligne de levé (continuité des filtres, demi-tours utiles aux calibrations).
- Nouveau fichier toutes les **60 min ou 500 Mo** (réglable) ; même session, numéro croissant :
  `<AAAAMMJJ_hhmmss>_<session8>_<n°>.hbr.mcap`.
- Journaux sonar enregistrés par un écran (`.sl2`, `.sl3`, Humminbird, `.RSD`) : **référencés** (événement :
  chemin, SHA-256, décalage d'horloge mesuré), jamais recopiés.

### 2.5 Règles
- Ajout seul, jamais réécrit (même pour les corrections de configuration : § 4.4).
- Pings sonar (primaire, downscan, latéral) : **enregistrés** dès qu'une source sonar en direct est configurée
  (protocoles ouverts, conception v0.2 § 6), décimation réglable ; échogrammes fournis **en plus** par un sondeur
  NMEA : désactivés par défaut. Compression zstd envisageable pour ces canaux (quelques dizaines à une centaine
  de ko/s par voie).
- À la fermeture d'un fichier : résumé MCAP écrit, empreinte SHA-256 calculée et notée dans le projet.
- Arrêt brutal : au plus le dernier bloc (≈ 1 s) perdu ; `mcap recover` ou notre lecteur reconstruisent le reste.

### 2.6 ~~Repli : format maison~~
Abandonné (D5 clos le 2026-11-27).

### 2.7 Précisions de l'implémentation (T03, 2026-11-29 ; format inchangé)
Écrit par `hb::io::RawRecorder`, relu par `hb::io::RawReader` / `RawSessionReader` (`apps/hydrobridge/src/io/`).
- **Entête** : `profile` = `hydrobridge`, `library` = `HydroBridge/<version> mcap-cpp/2.2.0`.
- **Nom** : `<AAAAMMJJ_hhmmss>` = heure **UTC** d'ouverture du fichier ; `<session8>` = 8 premiers caractères de
  l'UUID de session (minuscules) ; `<n°>` sur 3 chiffres au moins, à partir de `001`. Exemple :
  `20261129_101500_3f2a0000_001.hbr.mcap`.
- **Métadonnée `session`** (dans chaque fichier) : `session` (UUID, 36 caractères minuscules), `file_index`
  (décimal, à partir de 1), `hb_version`, `simulated` (`true` / `false`), `hydrosim_session` (si donnée),
  `host_id` (le « poste » du § 2.1 : identifiant **anonyme** tiré une fois par installation, jamais le nom de la
  machine, A-VALIDER Q8 ; absent s'il n'est pas fourni).
- **Pièce jointe `registry.json`** (`application/json`) : registre en vigueur à l'ouverture de chaque fichier, puis
  une nouvelle à chaque `config_changed` (même `log_time` que l'événement). Contenu : la configuration de HydroBridge
  (forme de `hydrobridge.json`, champ `format` = `hydrobridge-config/1`), sans dossier des données, langue ni jeton.
  **Attention** : un registre d'une autre forme, dont un set HydroSim (`hydrosim-set/1`), est accepté sans erreur, mais
  le rejeu n'en tire **aucune correction** (bras de levier, latences, immersion). Un outil qui écrit un brut, comme
  HydroSim (son axe A8), y met donc une configuration HydroBridge avec les valeurs **déclarées** des capteurs, et
  garde la vérité terrain dans un fichier séparé.
- **Canaux** : `/hb/events` et `/hb/clock` en `json` sans schéma (`schema_id` 0) ; `/raw/<connexion>` (nom :
  lettres, chiffres, `_`, `-`, `.`), métadonnées `transport`, `via` (`direct` / `opencpn`), `simulated`
  (`true` / `false`). Tous les canaux sont redéclarés au début de chaque fichier. Une session simulée marque toutes
  ses connexions ; une connexion simulée est refusée dans une session réelle (§ 5 de l'architecture : pas de
  mélange sans demande explicite).
- **Temps** : `log_time` = horloge monotone + décalage pris à l'ouverture de la session (le même pour tous ses
  fichiers), pris sous le verrou d'écriture : croissant dans l'ordre du fichier (valeurs égales possibles).
  `sequence` : par canal, à partir de 1, **continue d'un fichier à l'autre** de la session (perte visible même à
  une coupure de fichier).
- **Repères `/hb/clock`** : `{"mono_ns":…,"system_utc_ns":…}` à l'ouverture de chaque fichier puis toutes les 10 s ;
  `mono_ns` = `steady_clock` (origine propre à la machine et à son démarrage).
- **Événements `/hb/events`** : un objet JSON par message, champ `type` :

  | `type` | Autres champs |
  |---|---|
  | `session_start` | `session`, `simulated` (premier fichier seulement) |
  | `session_end` | `files` (nombre de fichiers de la session) |
  | `line_start`, `line_end` | `line` (entier) |
  | `source_lost` | `connection`, `reason` (facultatif) |
  | `source_back` | `connection` |
  | `config_changed` | `attachment` = `registry.json` |
  | `note` | `text` (note de l'opérateur, UTF-8) |
  | `next_file` | `file_index` du fichier suivant (dernier message du fichier qui se ferme) |
  | `previous_file` | `file_index`, `name`, `size` (octets), `sha256` d'un fichier fermé de la session |

  `previous_file` est écrit dès que l'empreinte est calculée (relecture du fichier fermé, hors du verrou
  d'écriture) : en général dans le fichier suivant, parfois plus loin si les fichiers sont très courts ; tous sont
  notés au plus tard dans le dernier fichier. L'empreinte du dernier fichier est seulement rendue à l'appelant.
- **Blocs** : fermés chaque seconde (ou à 4 Mio), puis écrits sur le support (`fsync` / `_commit`) ; CRC des blocs,
  des pièces jointes et du résumé calculés, **vérifiés par `RawReader`** (la bibliothèque MCAP ne les contrôle
  pas). Résumé abîmé : fichier relu par balayage.
- **Découpage** : seuils contrôlés à chaque écriture et par le fil de service ; le seuil de taille compte ce qui
  est déjà écrit (le bloc en cours n'est pas compté : dépassement d'au plus une seconde de données).


### 2.8 Précisions de l'implémentation (T04, 2026-11-29 ; format inchangé)
Connexions NMEA 0183 directes : `hb::io::Acquisition`, `Connection`, `NmeaFramer`, `Transport`
(`apps/hydrobridge/src/io/`), heures GNSS lues par `hb::decode` (`src/decode/Nmea0183.*`).
- **Canaux** : une connexion = un fil = un canal `/raw/<connexion>`, `message_encoding` = `nmea0183`,
  `via` = `direct`. Métadonnée `transport` : `COM3 4800 8N1` (série), `UDP:0.0.0.0:10110` (adresse d'écoute et
  port), `TCP:192.168.4.1:10110` (hôte et port).
- **Découpage** d'un message `nmea0183` : de `$` ou `!` jusqu'au `
` compris, octets tels que reçus (`
` s'il
  est là, somme fausse comprise). Une phrase interrompue (nouveau `$` / `!` avant le `
`, fin d'un datagramme
  UDP, transport fermé) ou trop longue (1024 octets) est enregistrée telle quelle ; les octets hors phrase sont
  écartés. Les deux sont comptés dans l'état de la connexion, pas dans le brut.
- **`log_time`** d'une phrase : l'instant où son dernier octet est lu.
- **Repère GNSS** `/hb/clock` : `{"mono_ns":…,"gnss_utc_ns":…,"source":"<connexion>","sentence":"GPZDA"}`, écrit
  juste après la phrase dont il est tiré ; `mono_ns` est l'heure monotone de cette phrase (son `log_time` vaut
  `mono_ns` + décalage de la session) ; `sentence` = adresse de la phrase. Tiré de chaque `ZDA` et de chaque
  `RMC` de statut `A`, toute origine (`GP`, `GN`, `II`…), **somme juste seulement** ; année de `RMC` lue entre
  1980 et 2079. Les repères système `{mono_ns, system_utc_ns}` du § 2.7 continuent.
- **`source_lost`** : un événement par perte, motif (`reason`) parmi `silence` (rien reçu pendant le délai de
  silence), `port absent`, `port occupé`, `accès refusé`, `connexion refusée`, `connexion fermée`,
  `hôte injoignable`, `erreur de lecture`, `réglage refusé`. Une connexion qui n'a encore rien reçu est perdue elle
  aussi si son transport ne s'ouvre pas ou si le silence dure depuis l'ouverture. Le transport est rouvert
  périodiquement sans nouvel événement tant que la source reste perdue.
- **`source_back`** : écrit juste avant la première phrase reçue après une perte (pas pour la toute première
  phrase d'une connexion jamais perdue).
- Réglages par défaut (A-VALIDER Q11, Q12) : délai de silence 5 s, nouvel essai toutes les 2 s, série 4800 bauds
  8N1, UDP et TCP port 10110, écoute UDP sur toutes les interfaces.

## 3. Base de temps

- Chaque message est horodaté par une **horloge monotone** (`steady_clock`) au moment de la lecture sur le port
  (mode direct) ou de l'appel de l'écouteur (mode `opencpn`, qui inclut la gigue du fil principal).
- `/hb/clock` reçoit, à l'ouverture puis toutes les 10 s, un repère `{mono_ns, system_utc_ns}` ; et à chaque
  heure GNSS disponible (ZDA, RMC, PGN 126992 / 129029) un repère `{mono_ns, gnss_utc_ns, source}`.
- `log_time` = monotone + décalage fixé à l'ouverture (heure système) : stable dans le fichier même si
  l'horloge du PC est corrigée en cours de route.
- Le traitement reconstruit l'UTC à partir des repères GNSS (ajustement linéaire par morceaux) et en déduit les
  latences. HydroSim teste ce cas avec ses défauts « décaler une horloge » et « latence ».
- **Implémenté en T10** (2026-12-03, recette « direct » 0.4, contrat C2 v0.10 § 3 bis) : modèle causal par segments
  (enveloppe basse des écarts réception − heure GNSS sur 30 s, repère hors modèle écarté, saut confirmé par 3
  repères), latences réglées par sondeur et par connexion (aussi celle des repères). Les repères d'une passerelle
  NMEA 2000 portent en plus l'adresse source de l'appareil (`address`, ajout compatible) ; `hydrobridge info`
  passe les repères de `/hb/clock` dans le même modèle (source, écart PC − GNSS, sauts). Le modèle lissé sur toute
  la session (non causal) viendra avec le module de post-traitement.

## 4. Projet de traitement (`.hbp`, SQLite)

Propriété du **module de traitement** (format interne, pas un contrat). Schéma versionné dès la première
table ; chemins relatifs au projet ; fonction « relier » si des fichiers ont changé de place (retrouvés par
SHA-256).

### 4.1 Contenu
| Partie | Contenu |
|---|---|
| Sources | fichiers bruts (chemin relatif, SHA-256, session, période, simulé), journaux sonar référencés, **données extérieures** avec leur **niveau** (L1 à L3) et leur format (`.pdfmt`) |
| Configuration | registre des capteurs utilisé (copie de l'acquisition) + corrections tracées (§ 4.4) |
| Temps | modèles d'horloge par fichier / source, calculés depuis `/hb/clock` |
| Données d'appui | marée (stations, FES, hauteurs observées), profils de célérité, références verticales (BathyElli, RAF), chacune avec empreinte |
| Recettes | étapes ordonnées (nom, version, paramètres), niveau d'entrée et de sortie ; identifiant = empreinte du contenu |
| Éditions | sondes rejetées / rétablies, zones exclues ; auteur, date, motif ; annulables |
| Résultats | sondes par recette (modèle C2) ; **caches** recalculables |
| Exports | `.hbj`, CSV, et plus tard grilles ; recalculables |

Principe : **brut immuable + recette + éditions = résultat reproductible**.

### 4.2 Données extérieures
Une donnée tierce entre au niveau qui est le sien (architecture § 4) : XYZ + heure = L2 (réduction au ZH
possible), sondes SHOM au ZH = L3 (changement de référence, filtrage, qualité S-44, dédoublonnage). Les
étapes de recette qui précèdent son niveau ne s'appliquent pas.

### 4.3 Direct et post-traitement
- **Direct** : HydroBridge écrit le brut, applique la recette « direct », envoie les lots `SOUNDINGS`, écrit le
  `.hbj` de session et range les résultats dans le projet de la session.
- **Post-traitement** : on ouvre le projet, on choisit ou modifie une recette, on relit le brut ; nouveaux
  résultats et nouvel export `.hbj` (nouvelle recette ⇒ nouvel identifiant).

### 4.4 Corrections de configuration
Uniquement dans le projet : valeur d'origine, valeur corrigée, auteur, date, motif. Le fichier brut garde la
configuration telle qu'elle était à l'acquisition.

## 5. Journal de sondes `.hbj` (C2)

- **Export stable** de résultats, produit en direct (journal de session) et en post-traitement ; format du
  contrat v0.3 § 6. PersonalDepth (et tout afficheur) ne lit que `.hbj` et les messages, jamais le projet ni le
  brut.
- L'entête du `.hbj` porte l'identifiant de recette ; il renvoie au projet pour la traçabilité.

## 6. Réduction au ZH

Inchangé (contrat v0.3 § 3) : par défaut PersonalDepth réduit (`zref = surface`). Étape « marée » facultative
en fin de recette (`zref = datum`, fix 4 exigé). Une seule bibliothèque de marée pour les modules (architecture
§ 9, point 4).

## 7. Essais

- ~~Écriture / relecture MCAP, compilation multiplateforme~~ : fait (essai MCAP) ; macOS par la CI du dépôt ; essais
  de la couche fichier (chemins accentués, fichier > 2 Go en 32 bits) repris dans les tests du dépôt.
- **Comparaison des chemins** avec HydroSim : même flux reçu en direct et par l'API d'OpenCPN, enregistré dans deux
  canaux (`via = direct` / `via = opencpn`) d'un même fichier ⇒ mesure de ce que l'API modifie ou perd (heure,
  phrases fausses, trames de passerelle, filtres).
- Arrêt brutal simulé (processus tué) puis `mcap recover` / relecture.
- Rejeu d'un fichier brut produit par HydroSim (bibliothèque `mcap` Python) et comparaison à sa vérité terrain.

## 8. Points à trancher

1. ~~MCAP ou format maison~~ → **MCAP** (D5 clos), règles § 2.0.
2. ~~Extension~~ → `.hbr.mcap` (architecture § 3).
3. ~~Durée d'un bloc et de coupure des fichiers~~ → 1 s ; 60 min / 500 Mo (A-VALIDER Q7, 2026-11-29).
4. ~~Fréquence des repères `/hb/clock`~~ → 10 s (Q7) ; prise en charge du PPS plus tard.
5. Enregistrer en double le mode `via = opencpn` hors essais (non proposé).
6. Emplacement par défaut des sessions et des projets (ex. `Documents\HydroBridge\Sessions\`).
