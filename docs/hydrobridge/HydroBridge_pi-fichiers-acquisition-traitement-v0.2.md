# HydroBridge_pi — Fichiers d'acquisition et de traitement (v0.2)

Statut : 2026-11-27, à valider. Remplace la v0.1 du même jour (conservée à côté). Complète le contrat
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
| Attachment `registry.json` | registre des capteurs à l'ouverture (schéma `hydrosim-set/1` ou registre HydroBridge, mêmes champs) |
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
| `n2k-socketcan` | une trame CAN (identifiant 29 bits + 0 à 8 octets) |
| `n2k-ocpn` | PGN + source + priorité + charge utile reçus par l'API d'OpenCPN (mode `via = opencpn`) |
| `signalk-delta` | un delta JSON |
| `bytes` | octets lus tels quels, sans découpage connu (sondeurs propriétaires, format à décoder plus tard) |

On garde le **niveau transport** : les trames N2K ne sont pas réassemblées (fast-packet) dans le brut ; le
réassemblage est un traitement (L0 → L1). Les décodeurs se branchent sur l'encodage.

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

## 3. Base de temps

- Chaque message est horodaté par une **horloge monotone** (`steady_clock`) au moment de la lecture sur le port
  (mode direct) ou de l'appel de l'écouteur (mode `opencpn`, qui inclut la gigue du fil principal).
- `/hb/clock` reçoit, à l'ouverture puis toutes les 10 s, un repère `{mono_ns, system_utc_ns}` ; et à chaque
  heure GNSS disponible (ZDA, RMC, PGN 126992 / 129029) un repère `{mono_ns, gnss_utc_ns, source}`.
- `log_time` = monotone + décalage fixé à l'ouverture (heure système) : stable dans le fichier même si
  l'horloge du PC est corrigée en cours de route.
- Le traitement reconstruit l'UTC à partir des repères GNSS (ajustement linéaire par morceaux) et en déduit les
  latences. HydroSim teste ce cas avec ses défauts « décaler une horloge » et « latence ».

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
3. Durée d'un bloc (1 s proposé) et de coupure des fichiers (60 min / 500 Mo proposés).
4. Fréquence des repères `/hb/clock` (10 s proposé) ; prise en charge du PPS plus tard.
5. Enregistrer en double le mode `via = opencpn` hors essais (non proposé).
6. Emplacement par défaut des sessions et des projets (ex. `Documents\HydroBridge\Sessions\`).
