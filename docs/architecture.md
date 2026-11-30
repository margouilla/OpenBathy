# OpenBathy — architecture et organisation (v0.1)

Statut : **v0.1 du 2026-11-28** — premier document d'OpenBathy, issu de la réorganisation décidée avec l'auteur.
Il remplace l'ancienne « architecture générale OpenCPN » (versions v0.1 à v0.15 des 27 et 28 novembre 2026), dont
le dernier état est gardé dans `OpenBathy-archive-ancienne-architecture.md` (détail des décisions D1 à D14).
Copie de référence : `OpenBathy/docs/architecture.md` dans le dépôt, dès sa création ; ce document du Projet en
est le miroir.

## 1. But

Une chaîne libre (instruments non professionnels : plaisance, pêche, recherche à faible coût) qui va de
l'instrument jusqu'à la carte dans OpenCPN :

```
Instruments ──▶ HydroBridge (application) ──réseau local / fichiers──▶ BathyView_pi (plugin OpenCPN)
                 acquisition + traitement                               constitution de la base + affichage
                 (direct et post-traitement)                            ▲
                                                 données extérieures ────┘ (SHOM, XYZ, Litto3D, GeoTIFF, .sl3…)
HydroSim (logiciel indépendant) ──▶ alimente les essais de HydroBridge
```

## 2. Les produits

| Produit | Nature | Contient | État |
|---|---|---|---|
| **HydroBridge** | **application autonome** (pas un plugin) : service + interface + ligne de commande ; PC ou Raspberry Pi, 64 bits | acquisition (connexions propres, multiplexeur du bord, brut MCAP), traitement en direct et en post-traitement, échogramme, renvoi de la navigation à OpenCPN (UDP) | conception, CI en place |
| **BathyView_pi** (nom temporaire) | **seul plugin OpenCPN** | constitution de la base (imports, mise en grille, interpolation, fusion, priorités, gestion des sources) + affichage (bathymétrie, imagerie, contacts, direct reçu de HydroBridge, état des sources, bandeau « GNSS à l'estime ») | à créer à partir de PersonalDepth |
| **PersonalDepth_pi** | plugin actuel | — | **gelé** : reste téléchargeable pour les testeurs, corrections graves seulement, jusqu'à ce que BathyView soit utilisable ; puis archivé avec renvoi |
| **HydroSim** | logiciel indépendant | banc d'essai (sets d'instruments, défauts, vérité terrain) | indépendant ; évolue pour les besoins des essais de HydroBridge |

Interface de HydroBridge (décidée) :
- le service offre **une seule interface de commande réseau** (JSON par WebSocket : état, configuration, sondes,
  pings, produits) ; toute interface en est un client ;
- **d'abord une page web locale** servie par le service (en mer, depuis PC, tablette ou téléphone ; Raspberry Pi
  sans écran) ;
- post-traitement **d'abord en ligne de commande**, résultat vu dans BathyView ;
- **application de bureau** : décidée quand l'édition des sondes arrive ;
- **plus tard (idée gardée)** : un panneau de pilotage de HydroBridge dans OpenCPN, client de la même interface.

Le découpage reste réversible : les fonctions sont des bibliothèques communes (§ 4).

## 3. Échanges et formats

- **Brut (C1)** : MCAP (`.hbr.mcap`), retenu le 2026-11-27, essai réussi sur toutes les plateformes (MCAP C++
  2.2.0, sans lz4 ni zstd ; `MCAP_PUBLIC` vide ; fichiers ouverts par notre couche). Jamais modifié après coup.
- **Sondes (C2)** : modèle de sonde (position, `z`, `zref` / `datum`, qualité, `fix`, `tvu` / `thu`, simulé /
  estime, attributs de fond facultatifs `bi`, `e1`, `e2`, `chan`, `f_khz`, recette). Fichier `.hbj` (entête avec
  version, taille d'enregistrement et masque ; ordre croissant par flux ; champ absent = inconnu). En direct :
  **messages JSON sur le réseau local** (HydroBridge → BathyView), mêmes contenus que les anciens messages de
  plugin `HYDROBRIDGE_*` (`STATUS`, `SOUNDINGS`, produits, contacts). Détail : [`contrat-C2.md`](contrat-C2.md)
  v0.7 (WebSocket, protocole 2.0 ; v0.5 du 2026-11-28, précisée les 2026-11-29 et 2026-11-30 par l'implémentation) ;
  commandes de la page web : [`hydrobridge/interface-commande.md`](hydrobridge/interface-commande.md) (protocole 2.1).
- **Base (C3)** : tuiles `.pdb` (surfaces), `.pdi` (imagerie, couches d'attributs de fond, couverture,
  contacts). **BathyView est le seul écrivain de la base**, y compris pour la mosaïque en direct reçue de
  HydroBridge ; HydroBridge n'écrit jamais dans la base. Les modifications de contacts par l'utilisateur sont
  rangées en surcouche (UUID). Formats versionnés `majeure.mineure` ; version majeure inconnue refusée.
- Principe du traitement : **brut immuable + recette + éditions = résultat reproductible**.
- Niveaux de données : L0 brut, L1 décodé, L2 sondes sous la surface, L3 sondes réduites et qualifiées,
  L4 surfaces et mosaïques ; une donnée extérieure entre à son niveau.
- Standards visés : S-102 / BAG / GeoTIFF (surfaces), GeoTIFF (imagerie), GPX / GeoJSON (contacts), S-44
  (qualité), CSB de l'OHI (partage, au choix de l'utilisateur), chemins Signal K (grandeurs).

Ces formats ne sont plus des « contrats entre discussions » : ils se décident et se changent dans la même
session de développement, notés au journal (§ 6).

## 4. Code

Un **seul dépôt** `margouilla/OpenBathy` :
```
OpenBathy/
  CLAUDE.md          règles de travail (courtes) ; renvoie à docs/
  libs/              bibliothèques C++17 sans wxWidgets : util, model, net (WebSocket), c2 (messages et client
                     du direct), c3, vref, tide, geo, sonar, process…
  apps/hydrobridge/  service, page web, ligne de commande
  plugins/bathyview/ plugin OpenCPN
  deps/              code tiers figé (MCAP, miniz, SDK LZMA, SQLite, CivetWeb), avec licences, versions, empreintes
  docs/              architecture.md, DECISIONS.md, A-VALIDER.md, conceptions, guides FR / EN
  tests/  tools/
```
- Ce qui existe est repris **avec son historique** : `bathycore` (→ `libs/`, `deps/`), `HydroBridge_pi`
  (→ `apps/hydrobridge/`), PersonalDepth (→ `plugins/bathyview/` et `libs/`). Plus de sous-module ni
  d'étiquettes entre bibliothèques : une seule version du dépôt, une seule CI.
- Règles techniques gardées (détail dans `OpenBathy-archive-ancienne-architecture.md`) : symboles cachés partout ; fichiers ouverts par
  `libs/util` (chemins UTF-8, positions 64 bits) ; sommes de contrôle vérifiées par défaut ; code tiers copié
  sans modification ; 0 avertissement dans notre code ; une seule implémentation de chaque fonction ; messages
  en français, traduction par table propre à chaque produit.
- Compilation : **BathyView** suit les contraintes d'OpenCPN (Windows x86 VS 2022 avec la `msvcp140.dll`
  d'OpenCPN 5.14, `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR`, Linux, macOS, Raspberry Pi) ; **HydroBridge** est en
  64 bits (Windows x64, Linux x86_64 / arm64, macOS ; Raspberry Pi 32 bits seulement si un besoin réel apparaît).
- Licence **GPL v2+**, auteur Marcaurelio Franzetti (margouilla) ; aucun code ni dépendance non libre.

## 5. Conventions

- Temps : µs depuis 1970 UTC dans les échanges ; ns dans le brut ; horloge monotone + repères système et GNSS.
- Unités SI ; lat / lon WGS84 en degrés décimaux ; profondeur positive vers le bas, **toujours** avec sa
  référence ; repère navire x avant, y tribord, z bas.
- **Simulé** : toute donnée issue de HydroSim reste marquée jusqu'au bout et ne se mélange jamais aux sources
  réelles sans demande explicite.
- Colonne d'eau : jamais dans la base ni sur la carte ; seulement dans le brut et l'échogramme.
- Interface en français avec table de traduction ; documentation bilingue FR / EN ; données de test
  (`DATAtest`) jamais sur GitHub.

## 6. Organisation du travail

### 6.1 Qui fait quoi
| Qui | Rôle |
|---|---|
| **Claude Code**, ouvert sur `D:\Bathymetry\Projets\OpenBathy\` | développe tout (bibliothèques, HydroBridge, BathyView) ; peut faire évoluer HydroSim pour les essais (dans le dépôt de HydroSim, ses propres commits) ; **décide seul de tout ce qui est technique** et le note dans `docs/DECISIONS.md` (une ligne : date, décision, raison) |
| **L'auteur** | valide ce qui touche l'utilisateur (§ 6.2), dans la session Claude Code |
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

| Dossier | Devient |
|---|---|
| `OpenBathy\` | **nouveau** : dépôt unique, seul dossier de développement de la chaîne |
| `bathycore\` | repris dans `OpenBathy` (historique) ; dépôt GitHub archivé, renvoi vers OpenBathy |
| `OpenCPN_HydroBridge\` | dépôt repris dans `OpenBathy` (historique) ; le reste (essais, notes) trié : utile → `OpenBathy/docs` ou `tests`, le reste archivé en lecture seule |
| `OpenCPN_PersonnalDepth\` | **gardé** pour les testeurs (corrections graves seulement) ; son code est repris dans `OpenBathy` ; archivé quand BathyView le remplace |
| `HydroSim\` | inchangé, indépendant |
| `DATAtest\` | inchangé |
| `AtlasMaree\`, `Tide\`, `BathyCleanAI\` | inchangés (hors chaîne pour l'instant) |
| Estran | projet extérieur, privé ; code réutilisable une fois publié sous GPL |

## 8. Migration (première tâche de Claude Code)

1. Créer `OpenBathy` (dépôt GitHub `margouilla/OpenBathy`, visibilité à valider : § 6.2) ; reprendre avec leur
   historique `bathycore`, `HydroBridge_pi` et PersonalDepth (`git subtree` ou équivalent).
2. Mettre en place l'arborescence du § 4, une seule CI (BathyView : plateformes OpenCPN ; HydroBridge : 64 bits),
   `CLAUDE.md`, `docs/architecture.md` (ce document), `docs/DECISIONS.md` (reprise résumée de D1 à D14 et de
   cette réorganisation), `docs/A-VALIDER.md`.
3. Finir dans `libs/` le travail en cours de `bathycore` v0.2.0 (contrôles d'intégrité par défaut, essai du flux
   7z au-delà de 4 Gio, symboles cachés de `model`, `.hbj` identiques à v0.1.1).
4. BathyView : partir du code de PersonalDepth, nouveau nom de plugin et nouveaux identifiants (pour coexister
   avec PersonalDepth installé), sans changer son comportement ; tests inchangés.
5. Revoir le contrat C2 pour le transport réseau HydroBridge → BathyView et la règle « BathyView seul écrivain » ;
   noter au journal.
6. Archiver `bathycore` (GitHub) et `OpenCPN_HydroBridge` **après accord** (§ 6.2, point 6).

## 9. Points ouverts

1. Visibilité du dépôt `OpenBathy` : public dès maintenant (recommandé : CI gratuite et sans limite pour un dépôt
   public, testeurs, GPL) ou privé jusqu'à la première version.
2. Noms définitifs (BathyView, HydroBridge, OpenBathy) : avant publication.
3. Rôle d'AtlasMaree (atlas de marée corrigés lus par `libs/tide` ?) ; place de BathyCleanAI.
4. Contributions extérieures : accord de double licence ou non (pour garder la liberté de licence des projets
   privés qui réutilisent le code).
