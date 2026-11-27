# Architecture générale des projets OpenCPN (bathymétrie, marée, instruments)

> Copie de référence du 2026-11-27 (**v0.9**), prise dans le Projet claude.ai « OPENcpn »
> (`claude/OpenCPN-architecture-generale.md`). **Ne pas modifier ici** : la source est la discussion
> « OpenCPN/Général » ; remplacer cette copie quand une nouvelle version paraît.

Statut : **v0.9 du 2026-11-27** (discussion Général). Remplace la v0.8 du même jour.
v0.9 : `bathycore` v0.1.0 publié ; précisions C2 sur les champs absents et l'ordre des sondes (G4, G5).
v0.8 : `bathycore` public dès sa création, nom confirmé (G1) ; amorçage de `util` (G2) ; version du `.hbj` (G3).
v0.7 : essai MCAP complet (macOS) ; contournement `std::mutex` vérifié ; amorçage de `bathycore` par HydroBridge (D12).
v0.6 : chaîne de compilation Windows de référence (D10) ; copie de référence des documents (D11).
v0.5 : **MCAP retenu pour C1** (D5 clos) ; règles MCAP et convention d'ouverture des fichiers (§ 3, § 7).
v0.4 : retour HydroBridge (contrat v0.4, conception v0.3, essai MCAP) ; décisions D7 (version du format C3) et
D8 (contacts modifiés depuis PersonalDepth) ; § 9 point 6 fait.
v0.3 : Estran n'est pas un module de ce Projet (projet extérieur, § 8.2) ; règle de licence des plugins (§ 7, D6).
**Document de référence commun** : chaque discussion de module le lit avant de commencer et ne modifie pas seule
ce qu'il fixe (voir § 8). Dossier de tous les projets : `D:\Bathymetry\Projets\`.

Changements depuis la v0.1 (v0.2 : décisions D1 à D5, § 10) :
- C2 : colonnes facultatives d'**attributs de fond** (`proto` 1.2) ; enregistrement `.hbj` de taille annoncée ;
- C3 : la base comprend aussi l'**imagerie** (`.pdi`), la **couverture** et les **contacts** ; règles d'écriture
  par un autre module que PersonalDepth (§ 3.1) ;
- affichage : mosaïques, attributs de fond et contacts dans **PersonalDepth** ; échogramme dans **HydroBridge** ;
- code partagé : dépôt commun **`bathycore`** (nom provisoire) en sous-module git ;
- C1 : **MCAP**, sous réserve de l'essai de compilation (critères § 3) ;
- recouvrement relevé : le sonar latéral et les journaux d'écran sont déjà traités dans PersonalDepth (§ 10, D4).

## 1. Vision

Une chaîne libre (instruments non professionnels) qui va de l'instrument jusqu'à la carte :

```
Acquisition ──C1──▶ Traitement ──C2──▶ Base de données ──C3──▶ Affichage
  (brut)           (sondes,          (surfaces, imagerie,   (PersonalDepth,
                    imagerie)         contacts, sources)     à terme natif OpenCPN)
                     ▲
       données extérieures (ASCII SHOM, XYZ tiers, Litto3D, mosaïques GeoTIFF…)
```

À terme, l'idéal est que la base et l'affichage deviennent des fonctions **natives d'OpenCPN** (comme les cartes
marines) ; cela dépend des développeurs d'OpenCPN. On garde la porte ouverte en visant des **standards** (§ 5).

## 2. Principe : quatre fonctions, des bibliothèques, des enveloppes

- Les quatre fonctions (acquisition, traitement, base, affichage) sont des **bibliothèques C++17** sans
  wxWidgets, testées seules.
- Un **plugin n'est qu'une enveloppe** qui assemble une ou plusieurs bibliothèques. Le découpage en plugins est
  un choix de distribution, **réversible**, tant que les contrats C1–C3 sont respectés.
- **Une même fonction n'est codée qu'une fois** : deux enveloppes qui en ont besoin appellent la même
  bibliothèque (ex. l'import direct d'un `.sl3` dans PersonalDepth et le post-traitement HydroBridge, § 10 D4).
- Découpages envisagés : acq-trait-base + affichage ; acq + trait-base + affichage ; acq + trait + base +
  affichage ; acq-trait + base-affichage ; **acq + trait + base-affichage (cible retenue à terme)**.

Distribution retenue pour la suite (sans rien casser) :
| Enveloppe | Contient | État |
|---|---|---|
| HydroBridge_pi (+ service autonome) | acquisition + traitement **en direct** (recette causale) ; panneau échogramme | conception |
| Post-traitement (nom à trouver) | traitement : relecture du brut, éditions, données extérieures ; + ligne de commande | à venir |
| PersonalDepth_pi | base + affichage (bathymétrie, imagerie, contacts) + gestion des sources ; imports directs (XYZ, GeoTIFF, `.sl2`/`.sl3`) | bêta |

## 3. Les trois contrats

- **C1 — brut** : tout ce qui a été reçu, horodaté, avec le registre des capteurs. Jamais modifié après coup.
  **Format : MCAP** (profil `hydrobridge`, extension `.hbr.mcap`, note HydroBridge « fichiers » v0.2 § 2) —
  **retenu le 2026-11-27** après l'essai de compilation (`HydroBridge_pi-essai-mcap.md`) : MSVC x86 (Visual
  Studio 2026, `msvcp140.dll` d'OpenCPN 5.14), MinGW 32 bits, Linux x86_64 / i686 / arm64 / armhf ; écriture,
  relecture, fichier tronqué récupéré, lecture par l'outil `mcap` et par Python ; **macOS universel** (x86_64 +
  arm64) en CI. Tous les critères sont remplis. Bibliothèque **MCAP C++ 2.2.0** (MIT), en-têtes figés dans `deps/`, sans lz4 ni zstd ; changer de
  version = annonce ici. La compression des canaux, si elle vient, n'utilise que les compressions standard de
  MCAP (lz4, zstd), pour rester lisible sans notre code.
  Règles pour **tout module** qui lit ou écrit du MCAP :
  1. `MCAP_PUBLIC` défini **vide** : aucun symbole MCAP exporté depuis un plugin (pas de conflit entre plugins
     chargés dans le même OpenCPN) ;
  2. fichiers ouverts par **notre propre couche** (`IReadable` / `IWritable`), jamais par les lecteurs de
     fichiers fournis : chemins UTF-8 sous Windows, positions 64 bits (le lecteur fourni plafonne à 2 Go sur
     Linux 32 bits). Cette couche d'ouverture de fichiers est dans `bathycore/util` (§ 8.1) ; les adaptateurs
     MCAP restent dans HydroBridge tant qu'un seul dépôt les utilise.
- **C2 — sondes** : modèle de sonde du contrat HydroBridge (position, `z`, `zref` / `datum`, qualité, `fix`,
  incertitudes `tvu` / `thu`, drapeaux simulé / estime, provenance, recette) + **attributs de fond facultatifs**
  (`proto` 1.2, § 3.2). Fichier `.hbj` (export stable) + messages de plugin `HYDROBRIDGE_*_V1`.
- **C3 — base** : formats sur disque ouverts + bibliothèque de lecture **et d'écriture** (dans `bathycore`,
  § 8). Comprend : les surfaces (tuiles `.pdb`), l'**imagerie** (base `.pdi` : mosaïques de sonar latéral,
  réflectivité, couches d'attributs de fond), la **couverture** et les **contacts** (§ 3.1). Les afficheurs
  lisent la base **directement** (pas de messages entre plugins pour dessiner ; un message peut seulement
  signaler qu'une partie a changé).

Principe commun au traitement : **brut immuable + recette + éditions = résultat reproductible**.

### 3.1 C3 : imagerie, couverture, contacts

| Produit | Rangement | Contenu |
|---|---|---|
| Mosaïque d'imagerie | une image `.pdi` (format de l'imagerie de PersonalDepth) | valeurs 8 / 16 bits ou flottantes, **unité** (dB, niveau), valeur absente, étirement 2–98 %, pas du pixel, emprise, métadonnées (source, recette, voie, fréquence, date, **simulé**) |
| Couche d'attribut de fond | une image `.pdi` | intensité du fond (dB) ou indice de dureté, mise en grille par PersonalDepth à partir des sondes C2 (§ 3.2) |
| Couverture | métadonnée de l'image | polygone WGS84 (GeoJSON) de la zone couverte, pour lister et zoomer ; le détail reste dans les pixels absents |
| Contacts | table `contacts` d'un fichier `.pdi` | identifiant (UUID), t (µs UTC), lat, lon, nature (épave, roche, structure, autre), libellé, tailles estimées (m), origine (opérateur / détection), état (proposé / validé / rejeté), confiance, note, **vignette** (PNG + emprise), recette, **simulé** |

Règles d'écriture par un autre module que PersonalDepth (traitement en direct ou en post-traitement) :
1. Le traitement écrit **son propre fichier** (un `.pdi` par session ou par mosaïque) avec la bibliothèque C3 de
   `bathycore` ; il n'écrit jamais dans un fichier que PersonalDepth a créé. PersonalDepth l'ajoute à sa liste
   d'images (fichier « rattaché », ouvert en lecture seule) ; il peut ensuite l'intégrer à sa base.
2. Un fichier a **un seul écrivain** à la fois. En direct : SQLite en mode WAL (si `.pdi` est SQLite, à
   vérifier dans PersonalDepth), validation par lot de tuiles, lecture seule côté afficheur.
3. L'écrivain est sur la **machine d'OpenCPN** : si le service HydroBridge tourne sur un Raspberry Pi, c'est le
   plugin (tableau de commande) qui reçoit les produits et écrit le fichier local. Transport service → plugin :
   interne à HydroBridge.
4. Message de signalement (propriété HydroBridge, ajout au C2) : `HYDROBRIDGE_TILES_V1`
   `{proto, session, file, seq, bbox, level}` à chaque lot écrit ; `HYDROBRIDGE_CONTACTS_V1` à chaque contact
   ajouté ou modifié. Sans ces messages, l'afficheur relit le fichier à l'ouverture ; rien n'est perdu.
5. Export **GeoTIFF** pour toute mosaïque (et import GeoTIFF déjà existant dans PersonalDepth : chemin de repli
   qui marche sans le plugin). Contacts : export **GPX** à la demande, pour en faire des waypoints OpenCPN
   (jamais automatique, pour ne pas doubler l'affichage).
6. Le schéma `.pdi` reste propriété de **PersonalDepth** ; les ajouts (unité, couverture, table `contacts`,
   fichier rattaché) sont faits par lui, avec numéro de version du format, puis annoncés ici.
7. **Versions du format C3** (D7) : `.pdb` et `.pdi` portent chacun une version `majeure.mineure` écrite dans le
   fichier. Mineure = ajout ignoré par un lecteur plus ancien ; majeure = lecteur plus ancien refuse proprement
   (message clair, pas de lecture partielle). PersonalDepth tient la description du format dans un document
   `PersonalDepth_pi-format-c3` et annonce ici chaque nouvelle version ; un écrivain extérieur (HydroBridge)
   écrit **exactement** une version annoncée, avec `bathycore/c3` à l'étiquette correspondante.
8. **Contacts modifiés depuis l'afficheur** (D8) : PersonalDepth ne modifie jamais le fichier de HydroBridge. Il
   range les modifications de l'utilisateur (état validé / rejeté, nature, libellé, note, position corrigée) dans
   **sa propre base**, en surcouche repérée par l'UUID du contact, avec auteur et date ; il peut aussi y créer
   des contacts (origine `operator`, provenance PersonalDepth). Affichage = contact du fichier + surcouche. Une
   modification dont le contact a disparu reste visible (« contact absent »). Le post-traitement peut importer ces
   modifications comme **éditions** de son projet (même principe : résultat + éditions). Les détections gardent le
   même UUID d'un traitement à l'autre quand c'est possible (règle propre au traitement).

### 3.2 C2 : attributs de fond (`proto` 1.2)

- `SOUNDINGS` : colonnes facultatives `bi` (intensité du fond, dB), `e1`, `e2` (énergies du 1er et du 2e écho,
  indices sans unité), `chan` (voie, codes du ping : primaire, secondaire, downscan) et `f_khz` (fréquence) ;
  `null` quand la valeur manque. `chan` et `f_khz` peuvent être donnés une seule fois par flux dans
  `STATUS.streams` s'ils sont constants.
- **Valeurs relatives, non étalonnées** : comparables seulement à appareil, voie, fréquence et réglages égaux.
  La normalisation appliquée (profondeur, gain, réglages) est une étape de la recette, nommée dans la recette.
- `.hbj` : l'entête annonce la **taille d'enregistrement** et un **masque des champs présents** ; tout lecteur se
  sert de cette taille (il saute ce qu'il ne connaît pas). Extension de 16 octets après les 36 octets actuels :
  `bi`, `e1`, `e2` (float32, NaN si absent), `f_khz` (uint16), `chan` (uint8), réservé (uint8). Mise en forme
  détaillée : contrat HydroBridge v0.4.
- **Version du `.hbj`** (G3) : le champ « version du format » de l'entête ne change que pour une modification
  incompatible ; un lecteur **refuse** un fichier de version inconnue (≠ 1 aujourd'hui), avec un message clair.
  Les ajouts compatibles passent **uniquement** par la taille d'enregistrement et le masque des champs (bits
  réservés ignorés). Même principe que les versions majeures de C3 (§ 3.1, règle 7).
- **Champ absent** (G4) : bit du masque à 0 ⇒ inconnu, quels que soient ses octets (0 pour `fix`, 255 pour
  `chan`). L'API de `bathycore/model` rend **255** pour un code inconnu (`fix`, `chan`) : un `fix` absent ne doit
  jamais être lu comme le code 0 « aucun fix ».
- **Ordre des sondes** (G5) : dans un même flux, `t` croissant ou égal ; les flux peuvent s'entremêler ; un
  lecteur qui veut l'ordre global trie lui-même. L'écrivain de `bathycore/model` **refuse** (erreur rendue à
  l'appelant, jamais d'abandon silencieux) une sonde plus ancienne que la précédente du même flux ; un export de
  post-traitement trie chaque flux avant d'écrire. En direct, la recette garantit cet ordre : une correction du
  modèle d'horloge ou de latence s'applique **progressivement** (sans retour en arrière de `t`), et une sonde
  refusée est comptée et signalée dans `STATUS`. Même règle proposée pour les lots `SOUNDINGS` d'un flux.
- PersonalDepth : les attributs ne vont **pas** dans les tuiles de profondeur `.pdb` ; ils sont mis en grille en
  couches d'imagerie (§ 3.1), affichées avec les réglages de l'imagerie.
- Le sonar latéral ne produit pas de sondes C2 (seulement de l'imagerie) ; sa hauteur au-dessus du fond sert au
  traitement.

## 4. Niveaux de données

| Niveau | Contenu | Exemples | Imagerie |
|---|---|---|---|
| L0 | messages bruts | `.hbr`, `.sl2` / `.sl3`, Humminbird `.DAT`, Garmin `.RSD` | pings |
| L1 | observations décodées, horodatées | journal NMEA relu | pings décodés et datés |
| L2 | sondes sous la surface, horodatées | XYZ + heure d'un plaisancier | fauchée géoréférencée par ping |
| L3 | sondes réduites à un zéro, qualifiées | ASCII SHOM, Litto3D en points, sondes de carte | intensité corrigée |
| L4 | surfaces et grilles | BAG, GeoTIFF, S-102, `.pdb` | mosaïque `.pdi`, GeoTIFF |

Chaque traitement déclare son niveau d'entrée et de sortie ; une **donnée extérieure entre à son niveau**
(traiter une sonde SHOM L3 = changer de référence verticale, filtrer, qualifier — S-44, date, organisme —,
dédoublonner ; une mosaïque GeoTIFF tierce entre en L4). À terme, la conversion de référence verticale et les
formats `.pdfmt` de l'import PersonalDepth rejoignent la bibliothèque de traitement.

## 5. Standards visés

- Surfaces : export **S-102** (OHI, HDF5, lu par GDAL), BAG, GeoTIFF — si OpenCPN lit un jour l'un d'eux,
  l'affichage natif vient sans effort. Aucun signe à ce jour qu'OpenCPN lise le S-102 (à surveiller).
- Imagerie : **GeoTIFF** ; contacts : **GPX** (waypoints) et GeoJSON.
- Qualité des sondes : classes **S-44** ; partage participatif : formats **CSB** de l'OHI (au choix de
  l'utilisateur).
- Grandeurs instrument : chemins **Signal K** quand ils existent.
- Brut : **MCAP** (§ 3).

## 6. Acquisition : liaison directe

- But : recevoir **toutes** les données communiquées. Si l'API de communication d'OpenCPN en modifie ou en perd,
  HydroBridge ouvre **ses propres connexions**. À mesurer avec HydroSim (comparer octet pour octet ce qu'il émet et
  ce que reçoit un écouteur de plugin) : heure de réception, trames CAN / messages de passerelle, phrases à
  somme de contrôle fausse, filtres des connexions.
- Conséquence : HydroBridge devient **le multiplexeur du bord** (un port série ne s'ouvre qu'une fois) et
  **renvoie** le flux à OpenCPN. Pour ne pas perdre navigation et enregistrement si le plugin se bloque, le cœur
  d'acquisition peut tourner en **service autonome** (PC ou Raspberry Pi, comme un serveur Signal K) ; le plugin
  est alors son tableau de commande. Montage simple : le même cœur dans le plugin.

## 7. Conventions communes à tous les modules

- **Temps** : µs depuis 1970 UTC dans les échanges (C2, C3) ; le brut C1 garde des ns (MCAP) ; horodatage par
  horloge monotone + repères vers l'heure système et GNSS (note fichiers HydroBridge § 3).
- **Fichiers** : tout module ouvre ses fichiers par la couche commune de `bathycore/util` (chemins UTF-8, y
  compris sous Windows ; tailles et positions 64 bits), quel que soit le format (`.hbr.mcap`, `.hbj`, `.pdb`,
  `.pdi`…).
- **Compilation Windows** (D10) : paquets publiés compilés par la **CI** (Visual Studio 2022, x86, comme
  OpenCPN) ; le poste (Visual Studio 2026) sert au développement. Un plugin ne doit pas exiger une
  `msvcp140.dll` plus récente que celle livrée avec OpenCPN : chaque paquet Windows est essayé chargé avec la
  `msvcp140.dll` de la plus ancienne version d'OpenCPN visée (5.14 aujourd'hui), et le code multitâche est
  compilé avec `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` (**vérifié** le 2026-11-27 : sans la macro, `std::mutex`
  plante, 0xC0000005, avec la DLL d'OpenCPN 5.14 ; avec, sans erreur). La CI contrôle l'empreinte de la
  `msvcp140.dll` utilisée.
- **Unités** SI dans les cœurs ; lat / lon en degrés décimaux WGS84 dans les échanges. Imagerie : unité
  toujours déclarée (dB, niveau) ; une valeur sans unité est un « niveau ».
- **Repère navire** : PR, x avant, y tribord, z bas ; roulis + tribord bas, tangage + étrave haute, cap vrai
  0–360° horaire ; pilonnement + vers le haut (à confirmer sur un HS75 réel).
- **Profondeur** positive vers le bas, **toujours** avec sa référence (`zref` / `datum`) ; références
  verticales : ZH (BathyElli), IGN69 (RAF20)… (note PersonalDepth « référence verticale »).
- **Simulé** : toute donnée issue de HydroSim reste marquée simulée jusqu'au bout de la chaîne — sondes,
  **imagerie, couverture, contacts** compris — et ne se mélange jamais aux sources réelles sans demande explicite.
- **Colonne d'eau** : jamais dans la base ni sur la carte ; elle reste dans le brut et dans le panneau
  échogramme.
- Licence **GPL v2+** ; auteur Marcaurelio Franzetti (margouilla) ; interface en français avec table de
  traduction ; documentation GitHub bilingue FR / EN ; outils open source ; partage des données au libre choix de
  l'utilisateur. Données de test (`DATAtest`) jamais sur GitHub.
- **Plugins OpenCPN et `bathycore` : libres d'utilisation**, code publié sous GPL v2+. Aucun code non libre
  ni dépendance non libre n'y entre ; du code venant d'un projet privé (§ 8.2) n'y entre qu'une fois publié sous
  GPL v2+.
- Messages entre plugins : `<MODULE>_<NOM>_V<majeure>` + champ `proto` ; ajout mineur = champs ignorés par les
  anciens lecteurs.

## 8. Modules, discussions et code partagé

Une discussion par module, dans ce Projet. Chacune lit ce document, travaille dans son périmètre et renvoie ici
toute décision qui touche un contrat, une convention ou un autre module.

| Module | Rôle | Dossier | Documents du module |
|---|---|---|---|
| **Général** | architecture, contrats C1–C3, niveaux, conventions, code partagé | `Projets\` | ce document |
| bathycore | code partagé (ci-dessous) | `bathycore\` (dépôt public `margouilla/bathycore`) | `bathycore-*` |
| HydroBridge_pi | acquisition + traitement en direct ; service autonome ; échogramme | `OpenCPN_HydroBridge\` (documents dans `docs\`) | `HydroBridge_pi-*` (conception v0.3, contrat v0.4, fichiers v0.2, essai MCAP) |
| Post-traitement | traitement L0→L3, éditions, données extérieures | à créer | — |
| PersonalDepth_pi | base + affichage | `OpenCPN_PersonnalDepth\` | `PersonalDepth_pi-*` |
| AtlasMaree | marée FES2022b corrigée localement, pour PersonalDepth | `AtlasMaree\` | `docs/conception.md` |
| Outils marée | `Tide\FES_Tide`, `Tide\Harmonic_Tide` | `Tide\` | — |
| HydroSim | banc d'essai (configurations d'instruments, vérité terrain) ; ne retraite pas ; code réutilisable comme référence (marée, références verticales, célérité, mouvements, géodésie) | `HydroSim\` | `docs/HydroSim-specification.md` |
| BathyCleanAI | outils d'IA de nettoyage bathymétrique (place dans la chaîne à préciser : traitement L2/L3) | `BathyCleanAI\` | — |
| DATAtest | données de test, rangées par type | `DATAtest\` | `README.md` |

Règles :
1. Ce qui est **dans ce document** (contrats, niveaux, conventions, découpage, code partagé) se décide dans la
   discussion **Général**, puis ce document est mis à jour (nouvelle version datée).
2. Chaque module garde ses documents **dans son dépôt git** (`docs/`) et dans ce Projet, préfixés par son nom
   (D11). **La copie du dépôt fait foi** ; celle du Projet en est le miroir, mise à jour à chaque changement. Les
   copies hors dépôt (`<module>\docs\`, dossiers d'essai) sont retirées ou remplacées par un renvoi. Exception :
   les notes qui citent des données à ne pas diffuser restent hors dépôt (dossier du module), et le disent en tête.
   Un document cite l'architecture générale avec la version qu'il applique (« architecture v0.6 ») ; une citation
   ancienne n'est pas une erreur tant que rien de ce qu'il dit n'a changé depuis.
3. Un contrat a **un seul propriétaire** : C1 et C2 → HydroBridge ; C3 → PersonalDepth ; tout changement est
   annoncé ici avant d'être appliqué.
4. Code partagé : dépôt `bathycore` (ci-dessous).

### 8.1 Code partagé : dépôt `bathycore`

- **Un dépôt GitHub à part**, **public dès sa création** (la CI des modules et les dépôts publics récupèrent le
  sous-module sans clé d'accès), GPL v2+, C++17 sans wxWidgets, avec ses tests et sa CI. Chaque module
  l'inclut en **sous-module git épinglé sur une étiquette** (`v0.x.y`) ; une mise à jour = changer d'étiquette,
  dans un commit à part. La CI des modules récupère les sous-modules.
- **Règle d'entrée** : une bibliothèque utilisée par au moins deux dépôts va dans `bathycore` ; utilisée par un
  seul, elle reste dans son dépôt.
- Contenu de départ et **propriétaire** de chaque partie (le propriétaire décide des changements, les autres
  proposent) :

| Partie | Contenu | Origine | Propriétaire |
|---|---|---|---|
| `model` | observation, ping, sonde, recette ; lecture / écriture `.hbj` (C2) | `hb-model` | HydroBridge |
| `c3` | lecture / écriture `.pdb` et `.pdi`, `TileCodec`, `WebMerc`, contacts | `src/core` de PersonalDepth | PersonalDepth |
| `vref` | références verticales (`VerticalRef`, grilles `.tac`, `.gtx`, BathyElli) | PersonalDepth | PersonalDepth |
| `tide` | marée (`TideFES`, `TideField`, atlas `.pdtide`) | PersonalDepth | PersonalDepth (en lien avec AtlasMaree) |
| `geo` | projections, géodésie | PersonalDepth (`Projection`) | PersonalDepth |
| `sonar` | lecture des journaux d'écran (`.sl2` / `.sl3`, puis Humminbird, `.RSD`), mosaïque latérale, décalage sonde / GPS | `SideScan` de PersonalDepth | HydroBridge (traitement), après le transfert |
| `util` | ouverture de fichiers (UTF-8, 64 bits) ; puis JSON, SHA-256, décompression | HydroBridge (fichiers), PersonalDepth (le reste) | Général |

- Ordre (D12) : **HydroBridge amorce le dépôt** avec `util` (couche d'ouverture de fichiers) et `model` (`.hbj`),
  étiquette `v0.1.0` ; PersonalDepth y verse ensuite `c3`, `vref`, `tide`, `geo` et le reste de `util` (sans
  changer son comportement, tests inchangés) et passe sur la couche de fichiers commune ; `sonar` vient après.
- Règles d'amorçage, pour que l'arrivée de PersonalDepth ne casse rien :
  - dépôt public `margouilla/bathycore`, dossier `D:\Bathymetry\Projets\bathycore\`, GPL v2+, code du seul
    auteur (§ 9, point 8 non tranché) ; nom vérifié sans collision (G1) ;
  - `util` amorcé avec l'**ouverture de fichiers seule** (`FileOpen`) ;
  - un dossier, un espace de noms (`bathycore::util`, `bathycore::model`…) et une cible CMake par partie ; aucune
    partie ne dépend d'une partie qui n'existe pas encore ; `util` ne dépend de rien ;
  - CI dès la première étiquette : Windows x86 (VS 2022, `msvcp140.dll` d'OpenCPN 5.14, macro `std::mutex`),
    Linux x86_64 / i686 / arm64 / armhf, macOS universel ; tests des chemins UTF-8 et des fichiers > 2 Go ;
  - pas de `JSON`, `SHA-256` ni décompression écrits par HydroBridge entre-temps : il les prend de PersonalDepth
    quand ils arrivent (une seule implémentation) ;
  - le changement d'une partie se fait par son propriétaire ; HydroBridge propose, PersonalDepth relit avant
    d'adopter la couche de fichiers.
- Une seule bibliothèque de marée pour tous les modules (§ 9, point 4 : partie code tranchée).

### 8.2 Projets extérieurs (hors de ce Projet)

- **Estran** (découvrement de l'estran, pêche à pied ; plugin et application mobile, dépôt privé) n'est **pas**
  un module de la chaîne OpenCPN. Ses réflexions et son code peuvent servir ici (rendu par tuiles du
  découvrement, marée au pixel, référence IGN69 / NM, préparation d'images en MBTiles) : ce qui est repris dans un
  plugin OpenCPN ou dans `bathycore` est d'abord publié sous GPL v2+ (règle § 7).
- Dans l'autre sens, Estran peut utiliser `bathycore` aux conditions de la GPL. Pour garder la liberté de
  licence d'Estran, le code de `bathycore` reste du seul auteur (ou contributions acceptées avec accord de
  double licence) : à décider avant la première contribution extérieure (§ 9, point 8).
- Les documents `Estran_pi-*` de ce Projet sont des références, pas des documents de module.

## 9. Points à trancher (discussion Général)

1. ~~Emplacement du code partagé~~ → tranché (D4, § 8.1).
2. ~~Format de C1~~ → MCAP retenu (D5, § 3).
3. Nom du module de post-traitement ; post-traitement en plugin, en application autonome, ou les deux ; même
   dépôt que HydroBridge ou dépôt à part (avec la règle d'entrée de `bathycore`, `hb-process` y irait dans le
   second cas).
4. Marée : la bibliothèque est commune à tous les modules (`bathycore/tide`) ; reste à fixer le rôle d'AtlasMaree (fournisseur
   d'atlas corrigés au format `.pdtide` ?).
5. Place de BathyCleanAI dans la chaîne (et classification des fonds : couche d'imagerie C3 ?).
6. ~~Rangement des documents HydroBridge~~ → fait le 2026-11-27 (`OpenCPN_HydroBridge\docs\`).
7. ~~Nom de `bathycore`~~ → retenu, sans collision (G1).
8. Contributions extérieures à `bathycore` : accord de double licence ou non (§ 8.2).

## 10. Journal des décisions

**2026-11-27 — renvois de HydroBridge (conception v0.2, liste 13.A)**

- **D1 — C2, attributs de fond.** Accepté en ajout mineur `proto` 1.2 (§ 3.2) : `bi`, `e1`, `e2`, `chan`,
  `f_khz`, facultatifs, valeurs relatives. `.hbj` : taille d'enregistrement et masque dans l'entête, extension de
  16 octets. À faire : HydroBridge, contrat v0.4 ; PersonalDepth, lecture et mise en grille en couche d'imagerie.
- **D2 — C3, imagerie, couverture, contacts.** Acceptés dans C3, dans le format d'imagerie **existant** de
  PersonalDepth (`.pdi`), pas dans les tuiles de profondeur. Le traitement écrit des tuiles, mais **dans ses
  propres fichiers**, avec la bibliothèque C3 commune, un seul écrivain, sur la machine d'OpenCPN (§ 3.1).
  À faire : PersonalDepth, version du format `.pdi` (unité, couverture, contacts, fichier rattaché, WAL) ;
  HydroBridge, messages `TILES` et `CONTACTS`.
- **D3 — rendu et échogramme.** Mosaïques et couches d'attributs : **PersonalDepth** (couche *Imagerie*
  existante : niveaux de gris / cuivre / sépia, inversion, noir / blanc, gamma, opacité, lissage, ordre des
  couches). Contacts : **PersonalDepth** (symbole par nature, libellé, vignette au clic, filtre par état ;
  export GPX). Pas d'afficheur dédié. Panneau **échogramme** : **HydroBridge**, car la colonne d'eau n'entre ni
  dans la base ni sur la carte et HydroBridge seul a les pings ; en relecture, même panneau (code réutilisable
  par le post-traitement). Plus tard, si utile : message de curseur entre l'échogramme et la carte
  (proposition HydroBridge à renvoyer ici).
- **D4 — code partagé.** Dépôt `bathycore` en sous-module épinglé (§ 8.1). **Recouvrement relevé** : PersonalDepth
  importe déjà les `.sl2` / `.sl3` (profondeurs, mosaïque latérale, égalisation, recouvrement des lignes,
  décalage sonde / GPS par lignes opposées). Ce code devient le point de départ de `bathycore/sonar` ; l'étape V2
  de HydroBridge le reprend au lieu de le réécrire, et l'import direct de PersonalDepth appelle la même
  bibliothèque. À faire : HydroBridge, revoir sa note de conception (§ 7, § 12) en conséquence.
- **D5 — C1, MCAP.** Retenu sous réserve de l'essai de compilation (critères § 3), mené dans HydroBridge en
  premier travail de la V0 ; repli : format maison. Le résultat est reporté ici.

**2026-11-27 — périmètre et licence**

- **D6 — Estran hors du Projet ; plugins libres.** Estran est un projet extérieur (§ 8.2) ; son code et ses
  réflexions peuvent être repris, publiés sous GPL v2+. Tous les plugins OpenCPN de la chaîne et `bathycore`
  sont libres d'utilisation (§ 7).

**2026-11-27 — retour HydroBridge (contrat v0.4, conception v0.3)**

- D1, D2 et D4 appliqués par HydroBridge (contrat v0.4 : `proto` 1.2, `.hbj` 36 / 52 octets avec masque, codes de
  voie, messages `TILES` et `CONTACTS`, base `.pdi` de session ; conception v0.3 : reprise du code sonar de
  PersonalDepth). Pris acte ; pas de changement de contrat ici.
- **D5 (suite).** Essai MCAP réussi sous Linux (4 architectures) et MinGW 32 bits ; MCAP reste **sous réserve**
  jusqu'à l'essai MSVC x86 (critère bloquant, chaîne d'OpenCPN) ; macOS par la CI.
- **D7 — version du format C3** (contrat v0.4, § 8 point 12). Versions `majeure.mineure` dans `.pdb` et `.pdi`,
  document de format tenu par PersonalDepth, annonce ici ; HydroBridge écrit une version annoncée (§ 3.1, règle 7).
  À faire : PersonalDepth, document `PersonalDepth_pi-format-c3` et première version `.pdi` avec unité,
  couverture, table `contacts`, base rattachée et mode WAL.
- **D8 — contacts modifiés depuis PersonalDepth** (point 13). Ni écriture dans le fichier de HydroBridge, ni
  commande vers HydroBridge : **surcouche dans la base de PersonalDepth**, repérée par l'UUID, reprise par le
  post-traitement comme éditions (§ 3.1, règle 8). Valable en v1 comme ensuite ; la règle « aucune commande de
  PersonalDepth vers HydroBridge » du contrat C2 est conservée. À faire : PersonalDepth, table de surcouche ;
  HydroBridge, point 13 du contrat à fermer par renvoi à D8.

**2026-11-27 — essai MCAP terminé**

- **D5 (clos) — C1 = MCAP.** Essai réussi avec la chaîne d'OpenCPN (MSVC x86, `msvcp140.dll` d'OpenCPN 5.14) et
  sous Linux (4 architectures) ; macOS par la CI. Règles communes : `MCAP_PUBLIC` vide, ouverture des fichiers
  par notre propre couche (§ 3). Le format maison de repli est abandonné.
  Règles **vérifiées sur le poste** (version 2 de l'essai, MSVC x86) : chemin accentué (`Données été`) écrit et
  relu, aucun symbole exporté ; restent 11 avertissements C4244 de la bibliothèque (conversions 64 → 32 bits de
  tailles bornées), acceptés.

- **D9 — ouverture des fichiers.** Généralisée en convention (§ 7) : une seule couche, dans `bathycore/util`,
  pour tous les formats et tous les modules. À faire : PersonalDepth, vérifier que ses lectures de `.pdb` /
  `.pdi` / XYZ passent déjà des chemins UTF-8 sous Windows et n'ont pas de limite à 2 Go, puis basculer sur la
  couche commune au moment de la sortie de `bathycore`.

**2026-11-27 — questions ouvertes de HydroBridge**

- **D10 — chaîne Windows.** L'essai du poste (VS 2026 avec la `msvcp140.dll` d'OpenCPN 5.14) **reste la référence
  de D5** : il a été fait dans les conditions d'un plugin chargé par OpenCPN. Pour les paquets : la CI (VS 2022)
  est la chaîne de production ; elle **rejoue l'essai MCAP** avec la `msvcp140.dll` d'OpenCPN 5.14, puis chaque
  plugin a son essai de chargement (§ 7). Écart entre poste et CI : à signaler ici s'il apparaît.
- **D11 — copie de référence des documents.** Le dépôt git du module fait foi (§ 8, règle 2) ; pour HydroBridge :
  les copies de `docs/` du dépôt, plus récentes, font foi ; `..\docs\` et `..\essais\mcap\LISEZMOI.md` sont
  remplacés par un renvoi (le rapport d'essai rejoint `docs/` du dépôt).

**2026-11-27 — fin de l'essai MCAP ; amorçage de `bathycore`**

- **D5** : macOS universel réussi en CI ; tous les critères du § 3 sont remplis.
- **D10** : appliqué dans la CI de HydroBridge (VS 2022, `msvcp140.dll` d'OpenCPN 5.14 à empreinte contrôlée) ;
  contournement `std::mutex` vérifié (§ 7).
- **D12 — amorçage de `bathycore` par HydroBridge.** Accepté : HydroBridge crée le dépôt avec `util` (sa couche
  d'ouverture de fichiers, essayée sur les 5 plateformes) et `model` (`.hbj`), sans attendre PersonalDepth, aux
  règles d'amorçage du § 8.1. `util` reste de propriété Général ; PersonalDepth y apporte JSON, SHA-256 et
  décompression, puis adopte la couche de fichiers. À faire : PersonalDepth, relire la couche avant d'y basculer.

**2026-11-27 — demandes HydroBridge pour T02 (après T01)**

- T01 pris en compte : dépôt `margouilla/HydroBridge_pi`, CI verte sur 5 plateformes, D10 et D11 appliqués. Le dépôt
  est **privé** pendant le développement ; il devient public au plus tard à la première version distribuée (règle
  § 7 : plugins libres, sources publiées avec les paquets).
- **G1 — accepté.** `bathycore` créé par HydroBridge dans `D:\Bathymetry\Projets\bathycore\`, dépôt GitHub
  **public dès T02** ; nom retenu (pas de collision) ; § 9 point 7 clos.
- **G2 — accepté** (précise D12). `util` amorcé avec `FileOpen` seul ; JSON, SHA-256 et décompression apportés par
  PersonalDepth ; `util` reste propriété de Général.
- **G3 — accepté.** Précision du contrat C2, § 6.5 : `.hbj` de version de format inconnue (≠ 1) refusé ;
  extensions par la taille d'enregistrement et le masque seulement (§ 3.2). À faire : HydroBridge, l'écrire dans
  le contrat (v0.4 → v0.5, ou correction sans nouvelle version si rien d'autre ne change).

**2026-11-27 — T02 fait ; précisions C2 avant `bathycore` v0.1.1**

- T02 pris en compte : `margouilla/bathycore` public, étiquette `v0.1.0` (`util` = ouverture de fichiers,
  `model` = `.hbj`), CI verte sur 6 plateformes (i686 compris, fichier > 4 Gio relu en 32 bits), lecture croisée
  C++ / Python indépendante aux octets identiques ; HydroBridge l'utilise en sous-module.
- **G4 — validé.** `fix` absent : 0 dans le fichier, 255 par l'API, comme `chan` (§ 3.2).
- **G5 — validé, avec une condition.** Ordre par flux, refus par l'écrivain (§ 3.2). Condition : en direct, la
  recette ne fait jamais reculer `t` dans un flux (corrections d'horloge progressives) et une sonde refusée n'est
  pas perdue en silence (compteur dans `STATUS`). Proposé : même règle pour `SOUNDINGS`. À faire : HydroBridge,
  contrat § 6.5 (et § 4 si la règle `SOUNDINGS` est reprise), puis `bathycore` `v0.1.1`.
