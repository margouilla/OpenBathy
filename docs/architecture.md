# OpenBathy — architecture et organisation (v0.2)

Statut : **v0.2 du 2026-12-12** — reprend les décisions de l'auteur du 2026-11-28 au 2026-12-11 (sort de
PersonalDepth, noms provisoires et publication, OpenCPN 5.14 minimum, intégration à OpenCPN visée à long terme,
HydroSim) et l'état des produits au 2026-12-12. La v0.1 du 2026-11-28 (premier document d'OpenBathy, issu de la
réorganisation) est dans l'historique git. Elle remplaçait l'ancienne « architecture générale OpenCPN » (versions
v0.1 à v0.15 des 27 et 28 novembre 2026), dont le dernier état est gardé dans
`OpenBathy-archive-ancienne-architecture.md` (détail des décisions D1 à D14).
Copie de référence : `docs/architecture.md` dans le dépôt `margouilla/OpenBathy` ; le document du Projet Claude
Desktop en est le miroir.

## 1. But

Une chaîne libre (instruments non professionnels : plaisance, pêche, recherche à faible coût) qui va de
l'instrument jusqu'à la carte dans OpenCPN :

```
Instruments ──▶ HydroBridge (application) ──réseau local / fichiers──▶ BathyView (plugin OpenCPN)
                 acquisition + traitement                               constitution de la base + affichage
                 (direct et post-traitement)                            ▲
                                                 données extérieures ────┘ (SHOM, XYZ, Litto3D, GeoTIFF, .sl3…)
HydroSim (logiciel indépendant) ──▶ alimente les essais de HydroBridge
```

**But à long terme** : que BathyView devienne une **fonction intégrée à OpenCPN** (comme les cartes ENC), et non
plus un plugin. À proposer aux développeurs d'OpenCPN le moment venu ; d'ici là BathyView reste un plugin, et le
code de la base et de l'affichage est gardé aussi indépendant que possible de l'API des plugins (bibliothèques de
`libs/`, sans wxWidgets) pour faciliter ce passage.

## 2. Les produits

**Noms provisoires** : BathyView, HydroBridge et OpenBathy sont des noms de travail ; les noms définitifs seront
choisis plus tard **avec la communauté des utilisateurs**. Aucune publication publique (release, paquet dans le
catalogue d'OpenCPN, annonce) avant ce choix ; le dépôt reste public (code, CI). Les **testeurs** sont servis par
**import manuel des paquets d'essai** (artefacts de la CI, guide du testeur).
Exception (2026-12-31) : les développeurs d'OpenCPN peuvent être contactés avant ce choix, sous les noms provisoires,
signalés comme tels. Restent interdits jusque-là : version publiée, paquet au catalogue, annonce aux utilisateurs.

| Produit | Nature | Contient | État (2026-12-12) |
|---|---|---|---|
| **HydroBridge** | **application autonome** (pas un plugin) : service + page web + ligne de commande ; PC ou Raspberry Pi, 64 bits | acquisition (connexions propres, multiplexeur du bord, brut MCAP), traitement en direct et en post-traitement, échogramme, renvoi de la navigation à OpenCPN (UDP) | **V0, V1, V2, V3 faites** (détail ci-dessous) ; non publié, paquets d'essai seulement |
| **BathyView** (nom provisoire) | **seul plugin OpenCPN** (OpenCPN **5.14 minimum**) | constitution de la base (imports, mise en grille, interpolation, fusion, priorités, gestion des sources) + affichage (bathymétrie, imagerie, contacts, direct reçu de HydroBridge, état des sources, bandeau « GNSS à l'estime ») | **0.1.0 non publiée**, en développement : partie de PersonalDepth (2026-11-28), passée sur `libs/`, reçoit le direct de HydroBridge ; paquets d'essai seulement |
| **PersonalDepth_pi** | ancien plugin | — | **gelé** : aucune correction, tout se corrige dans BathyView ; **supprimé définitivement** (pas archivé) quand BathyView l'aura remplacé |
| **HydroSim** | logiciel indépendant | banc d'essai (sets d'instruments, défauts, vérité terrain) | indépendant ; évolue pour les besoins des essais de HydroBridge (§ 6.1) |

### 2.1 État de HydroBridge

Étapes de la conception (`docs/hydrobridge/HydroBridge_pi-conception-v0.3.md` § 12) ; détail dans
`apps/hydrobridge/CHANGELOG.md` et `docs/DECISIONS.md`.

- **V0 — faite** (2026-11-27 au 2026-12-01) : essai MCAP, brut MCAP (C1), `.hbj`, NMEA 0183 direct (série, UDP,
  TCP), renvoi de la navigation vers OpenCPN, service WebSocket et direct (contrat C2), service autonome (exécutable,
  configuration, appairage), page web locale, ligne de commande (`info`, `rejeu`, `export` CSV), session entière
  servie à BathyView.
- **V1 — faite** (2026-12-02 au 2026-12-07) : corrections navire (bras de levier, cap, assiette, pilonnement),
  NMEA 2000 (passerelles YD RAW, Actisense ASCII / NGT-1, SocketCAN sous Linux), Signal K, modèle d'horloge et
  latences, qualité GNSS et estime, incertitudes `thu` / `tvu` de chaque sonde, mode nuit et langues de la page.
  Essais sur HydroSim ; SocketCAN reste à essayer sur une vraie carte.
- **V2 — faite** (2026-12-07 au 2026-12-10) : code sonar de PersonalDepth repris dans `libs/sonar` (lecteur unique
  `SonarLog`), recalage journal ↔ navigation, mosaïque du sonar latéral avec la navigation de HydroBridge (GeoTIFF,
  tuiles rangées par BathyView), attributs de fond (`bi`, `e1`, `e2` ; couches « Intensité » et « Dureté du fond »),
  échogramme en relecture dans la page, curseur partagé échogramme ↔ carte de BathyView. Pas de matériel sonar :
  développée et essayée sur HydroSim et des journaux synthétiques.
- **V3 — faite** (2026-12-11 au 2026-12-25, tâches T19a à T19k) : T19a mosaïque incrémentale, T19b mosaïque en
  direct, T19f journaux Humminbird et Garmin `.RSD`, T19c protocole Ping (Ping 1D, Omniscan 450 SS : connexion, brut,
  état), T19g journaux XTF et EdgeTech JSF (HydroBridge `sonar`, import d'imagerie de BathyView), T19d sonars ouverts en direct (sondes, échogramme,
  mosaïque), T19j affichage de l'échogramme (plusieurs journaux sur un axe du temps GNSS, zoom de la profondeur), T19e contacts (repérés dans l'échogramme, rangés et validés dans BathyView) et sa suite (loupe zoomable, contour de l'objet : A-VALIDER Q70),
  T19h exports recherche (CSV, GeoTIFF, GPX, GeoJSON, recettes, CSB de l'OHI : fichiers seulement, rien n'est envoyé ;
  A-VALIDER Q71), T19k contact demandé depuis la carte de BathyView et recherche d'objets (suggestions, aide au repérage ;
  A-VALIDER Q72), T19i classes de fond non supervisées, nommées par l'utilisateur, couche « Nature du fond » (données
  simulées seulement ; A-VALIDER Q73, présentation de la légende : Q74, texture du latéral : Q75).

### 2.2 État de BathyView

Version 0.1.0, non publiée (`plugins/bathyview/CHANGELOG.md`) : comportement de PersonalDepth repris avec nouveau nom
et nouveaux identifiants (coexistence possible), code commun de `libs/` (une seule implémentation, sommes de contrôle
vérifiées), 0 avertissement ; direct de HydroBridge (onglet « Direct », sondes rangées en source « Direct »,
conversion en source normale, import des `.hbj`, `thu` / `tvu`) ; imagerie reçue de HydroBridge (mosaïques, couches
de fond) ; curseur de l'échogramme sur la carte ; couleurs jour, crépuscule et nuit d'OpenCPN (A-VALIDER Q76) ; journaux `.sl2` / `.sl3`, Humminbird et Garmin ; très gros fichiers
XYZ à mémoire bornée ; chargement sous macOS corrigé. API des plugins **1.21** : OpenCPN 5.12 refuse le paquet, tout
5.14.x l'accepte.

### 2.3 Interface de HydroBridge (décidée)

- le service offre **une seule interface de commande réseau** (JSON par WebSocket : état, configuration, sondes,
  pings, produits) ; toute interface en est un client ;
- **d'abord une page web locale** servie par le service (en mer, depuis PC, tablette ou téléphone ; Raspberry Pi
  sans écran) — faite ;
- post-traitement **d'abord en ligne de commande**, résultat vu dans BathyView — fait ;
- **application de bureau** : décidée quand l'édition des sondes arrive ;
- **plus tard (idée gardée)** : un panneau de pilotage de HydroBridge dans OpenCPN, client de la même interface.

Le découpage reste réversible : les fonctions sont des bibliothèques communes (§ 4).

## 3. Échanges et formats

- **Brut (C1)** : MCAP (`.hbr.mcap`), retenu le 2026-11-27, essai réussi sur toutes les plateformes (MCAP C++
  2.2.0, sans lz4 ni zstd ; `MCAP_PUBLIC` vide ; fichiers ouverts par notre couche). Jamais modifié après coup.
  Contient aussi les flux sonar tels que reçus (protocole Ping).
- **Sondes (C2)** : modèle de sonde (position, `z`, `zref` / `datum`, qualité, `fix`, `tvu` / `thu`, simulé /
  estime, attributs de fond facultatifs `bi`, `e1`, `e2`, `chan`, `f_khz`, recette). Fichier `.hbj` (entête avec
  version, taille d'enregistrement et masque ; ordre croissant par flux ; champ absent = inconnu). En direct :
  **messages JSON sur le réseau local** (HydroBridge → BathyView : `status`, `soundings`, `tiles`, `contacts`,
  `cursor`…). Détail : [`contrat-C2.md`](contrat-C2.md) v0.25 (WebSocket, protocole 2.0, types ajoutés compatibles) ;
  commandes de la page web : [`hydrobridge/interface-commande.md`](hydrobridge/interface-commande.md) (protocole 2.1).
- **Base (C3)** : tuiles `.pdb` (surfaces), `.pdi` (imagerie, couches d'attributs de fond, couverture,
  contacts). **BathyView est le seul écrivain de la base**, y compris pour la mosaïque en direct reçue de
  HydroBridge ; HydroBridge n'écrit jamais dans la base. Les modifications de contacts par l'utilisateur sont
  rangées en surcouche (UUID), de même que les éditions des sondes (polygones rejeter / rétablir,
  `BathyView_edits.json`, réappliquées à chaque réimport, T20) ; les sondes rejetées (filtre ou édition) restent dans
  la base, à part (table `rejected`). Formats versionnés `majeure.mineure` ; version majeure inconnue refusée. Les
  identifiants de format hérités de PersonalDepth (`meta.format`, extensions) sont gardés : les bases existantes
  restent lisibles.
- Principe du traitement : **brut immuable + recette + éditions = résultat reproductible**.
- Niveaux de données : L0 brut, L1 décodé, L2 sondes sous la surface, L3 sondes réduites et qualifiées,
  L4 surfaces et mosaïques ; une donnée extérieure entre à son niveau.
- Standards visés : S-102 / BAG / GeoTIFF (surfaces), GeoTIFF (imagerie), GPX / GeoJSON (contacts), S-44
  (qualité), CSB de l'OHI (fichiers seulement, jamais envoyés par HydroBridge ; partage au choix de l'utilisateur),
  chemins Signal K (grandeurs).

Ces formats ne sont plus des « contrats entre discussions » : ils se décident et se changent dans la même
session de développement, notés au journal (§ 6).

## 4. Code

Un **seul dépôt** public `margouilla/OpenBathy` :
```
OpenBathy/
  CLAUDE.md          règles de travail (courtes) ; renvoie à docs/
  libs/              bibliothèques C++17 sans wxWidgets : util, model, net (WebSocket), c2 (messages et client
                     du direct), geo (tuiles, GeoTIFF), sonar ; à venir : c3, vref, tide, process…
  apps/hydrobridge/  service, page web, ligne de commande
  plugins/bathyview/ plugin OpenCPN
  deps/              code tiers figé (MCAP, miniz, SDK LZMA, SQLite, CivetWeb), avec licences, versions, empreintes
  docs/              architecture.md, DECISIONS.md, A-VALIDER.md, conceptions, guides FR / EN
  tests/  tools/
```
- Ce qui existait est repris **avec son historique** (fait le 2026-11-28) : `bathycore` (→ `libs/`, `deps/`),
  `HydroBridge_pi` (→ `apps/hydrobridge/`), PersonalDepth (→ `plugins/bathyview/` et `libs/`). Plus de sous-module
  ni d'étiquettes entre bibliothèques : une seule version du dépôt, une seule CI (17 plateformes).
- Règles techniques gardées (détail dans `OpenBathy-archive-ancienne-architecture.md`) : symboles cachés partout ;
  fichiers ouverts par `libs/util` (chemins UTF-8, positions 64 bits) ; sommes de contrôle vérifiées par défaut ;
  code tiers copié sans modification ; 0 avertissement dans notre code ; une seule implémentation de chaque
  fonction ; messages en français, traduction par table propre à chaque produit.
- Compilation : **BathyView** suit les contraintes d'OpenCPN **5.14** (minimum ; 5.12 non pris en charge) et 5.15 : Windows
  x86 VS 2022, wxWidgets 3.2.6, avec la `msvcp140.dll` d'OpenCPN 5.14 (cible `msvc-wx32`) ; Windows x64, wxWidgets 3.4.0,
  pour OpenCPN 5.15 et suivants, qui n'ont plus de version 32 bits et prennent la `msvcp140.dll` du système (cible
  `msvc-64`) ; `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` dans les deux cas ; même code et API 1.21 partout ; Linux (Debian 12 et 13, Ubuntu 24.04 et 26.04,
  Flatpak de Flathub), macOS (wxWidgets d'OpenCPN sans débogage), Raspberry Pi ; **HydroBridge** est en 64 bits (Windows x64, Linux x86_64 / arm64,
  macOS ; Raspberry Pi 32 bits seulement si un besoin réel apparaît).
- Licence **GPL v2+**, auteur Marcaurelio Franzetti (margouilla) ; aucun code ni dépendance non libre.

## 5. Conventions

- Temps : µs depuis 1970 UTC dans les échanges ; ns dans le brut ; horloge monotone + repères système et GNSS.
- Unités SI ; lat / lon WGS84 en degrés décimaux ; profondeur positive vers le bas, **toujours** avec sa
  référence ; repère navire x avant, y tribord, z bas.
- **Simulé** : toute donnée issue de HydroSim reste marquée jusqu'au bout et ne se mélange jamais aux sources
  réelles sans demande explicite.
- Colonne d'eau : jamais dans la base ni sur la carte ; seulement dans le brut et l'échogramme.
- Interface en français avec table de traduction ; documentation bilingue FR / EN ; données de test
  (`DATAtest`) et journaux réels d'utilisateurs jamais sur GitHub (sauf accord écrit).

## 6. Organisation du travail

### 6.1 Qui fait quoi
| Qui | Rôle |
|---|---|
| **Claude Code**, ouvert sur `D:\Bathymetry\Projets\OpenBathy\` | développe tout (bibliothèques, HydroBridge, BathyView) ; **décide seul de tout ce qui est technique** et le note dans `docs/DECISIONS.md` (une ligne : date, décision, raison) ; pour HydroSim, **propose** les changements utiles aux essais et dit quand ils sont nécessaires, sans modifier HydroSim |
| **L'auteur** | valide ce qui touche l'utilisateur (§ 6.2), dans la session Claude Code ; fait les changements de HydroSim dans une session à part |
| **Claude Desktop, Projet « OpenBathy »** | une seule discussion « OpenBathy », facultative : réfléchir, relire une proposition ; elle ne commande rien |

### 6.2 Ce que l'auteur valide toujours
Claude Code s'arrête et demande, en écrivant la question dans `docs/A-VALIDER.md` (question, options, sa
recommandation), pour :
1. l'**interface** (fenêtres, panneaux, réglages, textes, page web) ;
2. le **matériel nécessaire** (type d'ordinateur, Raspberry Pi, mémoire, disque) ;
3. la **licence**, ce qui est **rendu public**, et toute **publication** de version ;
4. les **compromis de fonctionnement visibles** (vitesse / précision, taille des fichiers, temps d'import) ;
5. le **partage des données** et la vie privée ;
6. ce qui ne peut pas être défait (suppression de données ou de dépôts, archivage).
Tout le reste (bibliothèques, formats internes, découpage du code, compression…) : décidé et noté, sans demander.

### 6.3 Économie de crédits
- Une session Claude Code **par tâche**, fermée à la fin ; reprise par `docs/DECISIONS.md` et l'historique git,
  pas par la relecture de longues conversations.
- `CLAUDE.md` court ; les documents de conception sont lus seulement quand la tâche les demande.
- Le Projet Claude Desktop ne garde que ce document, l'archive v0.15 et les documents de référence existants ;
  on n'y recopie plus chaque document de module.
- Pas de relais entre discussions : une question technique se règle dans la session où elle naît.

## 7. Dossiers locaux (`D:\Bathymetry\Projets\`)

| Dossier | État |
|---|---|
| `OpenBathy\` | dépôt unique, seul dossier de développement de la chaîne |
| `bathycore\` | repris dans `OpenBathy` (historique) ; dépôt GitHub archivé avec renvoi vers OpenBathy (2026-11-28) |
| `OpenCPN_HydroBridge\` | dépôt repris dans `OpenBathy` (historique) ; dépôt GitHub `HydroBridge_pi` archivé avec renvoi ; reste trié (2026-11-28), archivé sur place en lecture seule |
| `OpenCPN_PersonnalDepth\` | **gelé**, aucune correction ; son code vit dans `OpenBathy` ; dossier et dépôt GitHub **supprimés définitivement** quand BathyView l'aura remplacé |
| `HydroSim\` | indépendant ; changements faits par l'auteur dans une session à part |
| `DATAtest\` | inchangé, jamais dans le dépôt |
| `AtlasMaree\`, `Tide\`, `BathyCleanAI\` | inchangés (hors chaîne pour l'instant) |
| Estran | projet extérieur, privé ; code réutilisable une fois publié sous GPL |

## 8. Migration

**Faite le 2026-11-28** (première tâche de Claude Code) : dépôt `margouilla/OpenBathy` créé (public), historiques de
`bathycore`, `HydroBridge_pi` et PersonalDepth repris, arborescence du § 4, une seule CI, `CLAUDE.md`,
`docs/DECISIONS.md`, `docs/A-VALIDER.md` ; travail de `bathycore` v0.2.0 fini dans `libs/` ; BathyView parti de
PersonalDepth avec nouveaux identifiants ; contrat C2 revu pour le transport réseau (v0.5) ; `bathycore` et
`HydroBridge_pi` archivés sur GitHub après accord. Détail : `docs/DECISIONS.md` (2026-11-28).

Reste : suppression définitive de PersonalDepth (dépôt et dossier), décidée par l'auteur (§ 6.2, point 6), à faire
quand BathyView l'aura remplacé ; le moment est confirmé avec l'auteur.

## 9. Points ouverts

1. Rôle d'AtlasMaree (atlas de marée corrigés lus par `libs/tide` ?) ; place de BathyCleanAI (la classification des
   fonds est faite dans HydroBridge, T19i).
2. Contributions extérieures : accord de double licence ou non (pour garder la liberté de licence des projets
   privés qui réutilisent le code).
3. Noms définitifs (BathyView, HydroBridge, OpenBathy) : à choisir avec la communauté des utilisateurs, avant toute
   publication publique (§ 2) ; à la première publication, ajouter `<tarball-url>` et `<tarball-checksum>` au
   `metadata.xml` de BathyView.
4. Proposition aux développeurs d'OpenCPN d'intégrer BathyView comme fonction d'OpenCPN (§ 1) : quand et sous quelle
   forme.

Réglés depuis la v0.1 : visibilité du dépôt (public dès la création, 2026-11-28) ; manière de choisir les noms et
publication (§ 2, décision de l'auteur).
