# HydroBridge_pi — Note de conception (v0.2)

Statut : 2026-11-27, à valider ; rien d'implémenté côté plugin. Remplace la note du 2026-11-11 (v0.1).
Nom provisoire. Dossier : `D:\Bathymetry\Projets\OpenCPN_HydroBridge\` (documents dans `docs\`).
Documents liés : architecture générale (`OpenCPN-architecture-generale.md`), contrat de données v0.3
(`HydroBridge_pi-modele-donnees-contrat-v0.3.md`), fichiers d'acquisition et de traitement v0.2
(`HydroBridge_pi-fichiers-acquisition-traitement-v0.2.md`), spécification HydroSim v0.8.

Changements depuis la v0.1 :
- place de HydroBridge dans l'architecture générale (acquisition + traitement en direct) ;
- **liaison directe** aux instruments, HydroBridge multiplexeur du bord, **service autonome** possible ;
- émulation confiée à **HydroSim** (banc d'essai séparé) ;
- brut au format MCAP, base de temps, projet de traitement, `.hbj` en export (note fichiers v0.2) ;
- **sonar** : voies primaire, downscan et latérale (sidescan), de l'acquisition à l'affichage (§ 7) ;
- étapes revues.

Points qui touchent un contrat ou un autre module (§ 12, liste A) : **à renvoyer à « OpenCPN/Général »**.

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
| `hb-io` | connexions (série, UDP, TCP, WebSocket Signal K, SocketCAN), écriture du brut MCAP, renvoi vers OpenCPN |
| `hb-decode` | décodeurs par encodage (NMEA 0183, N2K et passerelles, Signal K, protocoles sonar ouverts, journaux sonar) ; registre extensible |
| `hb-process` | traitements (recettes, causal / non causal), partagée avec le module de post-traitement |
| `hb-model` | modèle de données (observation, ping, sonde, produit de fond, imagerie) — candidat au code partagé (architecture § 9) |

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

- Modèle : contrat v0.3 (observation, ping, sonde, recette, qualité GNSS, sources simulées).
- Niveaux : architecture § 4 (L0 brut → L4 surfaces). Pour l'imagerie : L0 pings, L1 pings décodés et datés,
  L2 fauchée géoréférencée par ping, L3 intensité corrigée, L4 mosaïque.
- Brut (C1) : MCAP, un canal par connexion, octets du transport, registre en pièce jointe, événements et repères
  de temps (note fichiers v0.2).
- Sondes (C2) : `.hbj` + messages ; extension proposée pour les attributs de fond (§ 9).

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
| Voie | Fréquences usuelles | Géométrie | Ce qu'on en tire « à plat » |
|---|---|---|---|
| Primaire (2D, CHIRP) | 50 / 83 / 200 kHz | cône vertical | profondeur (fond détecté), intensité et dureté du fond (1er et 2e écho) |
| Downscan | 455 / 800 kHz, 1,2 MHz (MEGA) | éventail fin transversal, sous le bateau | profondeur, **intensité du fond** le long de la trace |
| Latéral (sidescan) bâbord / tribord | 455 / 800 kHz, 1,2 MHz | éventails latéraux | **imagerie du fond** (réflectivité) sur une fauchée, ombres, contacts |

### 7.2 Prise en charge par fonction
| Fonction | Primaire | Downscan | Latéral |
|---|---|---|---|
| Acquisition | pings + fond détecté par l'appareil | pings | pings |
| Traitement | fond, intensité / dureté | **fond seulement** : profondeur, intensité du fond | fauchée géoréférencée, correction de gain, mosaïque, contacts |
| Base | sondes + attributs de fond | sondes + attributs de fond | mosaïque (raster), couverture, contacts |
| Affichage carte | profondeur, dureté | profondeur, intensité du fond | mosaïque, contacts |
| Colonne d'eau | enregistrée ; panneau échogramme | enregistrée ; panneau échogramme | — |

La colonne d'eau (poissons, végétation, thermocline) n'est jamais affichée **sur la carte** ; elle reste dans le
brut et dans un panneau échogramme ancrable (comme sonar_pi), et peut servir au post-traitement.

### 7.3 Traitements sonar
- **Recalage temporel** journal sonar ↔ navigation HydroBridge : décalage d'horloge mesuré (corrélation des
  profondeurs, ou heure GNSS si le journal en a), dérive éventuelle.
- **Détection du fond** sur la voie primaire ou downscan (contrôle de celle de l'appareil ; méthodes publiées,
  ex. Zheng et al. 2021 citée par PINGMapper) ; sonde = profondeur + position + attitude (contrat C2).
- **Attributs de fond** : intensité du fond (downscan, primaire) ; dureté / rugosité par les 1er et 2e échos
  (principe de la discrimination acoustique des fonds) ; normalisés par profondeur, fréquence, réglages.
- **Sonar latéral** : suppression de la colonne d'eau et correction de portée oblique (altitude = profondeur
  détectée), géoréférencement de chaque échantillon (position, cap, roulis, bras de levier ; transducteur de coque,
  pas de déport de poisson remorqué en v1), correction de gain (EGN, réglages de l'appareil), ombres, filtrage de
  vitesse et de giration, **mosaïque** (règle de recouvrement : plus proche du nadir ou meilleur angle, résolution
  réglable), trou au nadir comblé par le downscan si disponible.
- **Contacts** : points repérés par l'opérateur ou détectés (épave, roche, structure), avec vignette d'image,
  taille estimée par l'ombre.
- **Classification des fonds** (plus tard, avec BathyCleanAI ou d'après PINGMapper) : produit raster de type de
  fond.

### 7.4 En direct ou en post-traitement
- Sources sonar ouvertes en direct : fond et attributs de fond **en direct** ; mosaïque latérale en direct par
  tuiles (débit : quelques dizaines à une centaine de ko/s par voie), à valider à l'essai.
- Journaux d'écran : **post-traitement** (l'écran enregistre, HydroBridge enregistre la navigation et l'attitude).
- Panneau échogramme : en direct pour les sources ouvertes, en relecture pour les journaux.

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

- **Sondes** (C2) : messages `SOUNDINGS` et `.hbj`. **Proposé** (ajout mineur, `proto` 1.2) : colonnes
  facultatives d'attributs de fond (`bi` intensité du fond en dB, `e1`, `e2`, voie / fréquence).
- **Imagerie latérale** : mosaïque raster (intensité 8 ou 16 bits, géoréférencée) + couverture + contacts.
  **Proposé** : écrite par le traitement directement dans le format de la base (tuiles), les afficheurs la lisant
  comme les surfaces (C3) ; messages seulement pour signaler les tuiles mises à jour. Export GeoTIFF.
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
- Chemins de réception : direct vs API OpenCPN (note fichiers v0.2, § 7).
- Arrêt brutal, rejeu, compilation multiplateforme (dont OpenCPN 32 bits Windows).

## 12. Étapes

| Étape | Contenu |
|---|---|
| V0 | bibliothèques, brut MCAP (essai de compilation d'abord), NMEA 0183 direct (série / UDP / TCP), renvoi vers OpenCPN, service + plugin minimal, ligne de commande (rejeu, inspection), contrat C2 avec PersonalDepth |
| V1 | NMEA 2000 (passerelles), Signal K, qualité GNSS, modèles d'horloge, corrections navire, recette « direct », `.hbj` |
| V2 | journaux sonar (`.sl2`, `.sl3`, Humminbird, `.RSD`) : recalage, fond, attributs de fond (primaire, downscan), panneau échogramme en relecture ; mosaïque latérale en post-traitement |
| V3 | sonars ouverts en direct (Omniscan, Ping), mosaïque en direct, contacts, XTF / JSF, exports recherche, classification |

## 13. Points à trancher

**A. À renvoyer à « OpenCPN/Général »** (contrats, autres modules) :
1. C2 : colonnes d'attributs de fond dans `SOUNDINGS` et `.hbj` (`proto` 1.2).
2. C3 : nouveaux produits dans la base — mosaïque d'imagerie (raster d'intensité), couverture, contacts ;
   écriture des tuiles par le traitement.
3. Affichage : rendu des mosaïques (niveaux de gris / palette cuivre, gamma, transparence) et des contacts
   dans PersonalDepth ou un afficheur dédié ; panneau échogramme (HydroBridge ou afficheur ?).
4. Emplacement du code partagé (`hb-model`, marée, références verticales).
5. Format C1 : MCAP après essai de compilation.

**B. Propres à HydroBridge** :
1. Nom définitif (vérifier les collisions avant publication).
2. Service autonome dès la V0 ou plugin seul d'abord.
3. Méthode de recalage temporel des journaux sonar.
4. Algorithme de détection du fond de référence ; méthode de dureté (E1 / E2).
5. Règle de recouvrement de la mosaïque et résolution par défaut.
6. Licence de PINGMapper / PINGVerter et des décodeurs publics avant tout emprunt.
