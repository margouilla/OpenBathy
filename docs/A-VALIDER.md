# À valider par l'auteur (§ 6.2)

Chaque question : date, point du § 6.2, options, recommandation de Claude Code, puis la réponse une fois donnée.

## Q1 — 2026-11-28 — Visibilité du dépôt GitHub `margouilla/OpenBathy` (§ 6.2, point 3)

- **Options** :
  1. **Public dès maintenant** : CI GitHub Actions gratuite et sans limite de minutes, testeurs et contributeurs
     peuvent suivre, cohérent avec la GPL v2+ ; tout l'historique repris (bathycore, HydroBridge_pi,
     PersonalDepth) devient visible.
  2. **Privé jusqu'à la première version** : CI limitée au quota de minutes du compte (Windows et macOS comptent
     double / décuple), passage en public plus tard.
- **Recommandation** : public dès maintenant (§ 9, point 1).
- **Réponse** (2026-11-28) : **public dès maintenant**.

## Q2 — 2026-11-28 — Rendre public l'historique de `HydroBridge_pi` (§ 6.2, point 3)

`margouilla/HydroBridge_pi` est aujourd'hui **privé** (bathycore et PersonalDepth_pi sont déjà publics). Le
reprendre avec son historique dans un OpenBathy public rend visibles ses 5 commits du 2026-11-27 : code
(`src/io`, MCAP), documents de conception et contrats v0.2 à v0.4, consignes de tâches T01 à T03. Vérifié :
aucun mot de passe, jeton ni donnée `DATAtest` dans l'historique ; seule l'adresse électronique de l'auteur
(déjà publique dans les deux autres dépôts).

- **Options** :
  1. Reprendre l'historique complet (public).
  2. Reprendre seulement l'état actuel en un commit (historique laissé dans le dépôt privé).
- **Recommandation** : option 1.
- **Réponse** (2026-11-28) : **historique complet**.

## Q3 — 2026-11-28 — Nom affiché de BathyView dans OpenCPN (§ 6.2, point 1 : interface et textes)

L'étape 4 donne au plugin un nouveau nom et de nouveaux identifiants pour qu'il s'installe à côté de
PersonalDepth. Textes visibles concernés : nom dans la liste des plugins d'OpenCPN, bouton de la barre
d'outils, entrée du menu contextuel, titres des fenêtres et des messages (« PersonalDepth — … »), nom du paquet
et sa description. Le reste de l'interface ne change pas.

- **Options** :
  1. **« BathyView »** partout où « PersonalDepth » apparaît (titres : « BathyView — bathymétrie personnelle ») ;
     description du paquet inchangée sauf le nom.
  2. « BathyView (essai) » dans la liste des plugins et le paquet, « BathyView » ailleurs, pour que les testeurs
     ne le confondent pas avec PersonalDepth.
- **Recommandation** : option 1 (le nom reste provisoire, § 9 point 2).
- **Réponse** (2026-11-28) : **« BathyView » partout**.

## Q4 — 2026-11-28 — Réglages et données de BathyView au premier lancement (§ 6.2, points 1 et 4)

Avec ses propres identifiants, BathyView a ses propres réglages (`/PlugIns/BathyView` dans la configuration
d'OpenCPN) et ses propres dossiers (`…\plugins\BathyView_pi\` : palettes, références verticales). Deux plugins
ne doivent jamais écrire dans la même base en même temps.

- **Options** :
  1. **Départ vierge** : aucun réglage repris ; l'utilisateur choisit un dossier de base (distinct de celui de
     PersonalDepth) comme à la première installation de PersonalDepth.
  2. Reprise des réglages de PersonalDepth au premier lancement (copie en lecture seule : palette, affichage,
     marée…), **sauf** le dossier de la base.
- **Recommandation** : option 1 (aucun changement de comportement ; PersonalDepth intact).
- **Réponse** (2026-11-28) : **départ vierge**.

## Q5 — 2026-11-28 — Accès réseau au service HydroBridge (§ 6.2, point 5 : partage des données, vie privée)

Contrat C2 v0.5 (`contrat-C2.md`, § 4.2) : HydroBridge offre une seule interface WebSocket (port 10120). Elle
porte la position du bateau, les sondes et l'imagerie, et elle reçoit aussi les commandes de la page web
(réglages, début / fin d'enregistrement). BathyView ne fait que lire. Sur un Raspberry Pi sans écran,
HydroBridge doit être joignable depuis le réseau du bord (Wi-Fi).

- **Options** :
  1. **Réseau du bord ; lecture libre, commandes avec code** : tout appareil du réseau du bord lit l'état, les
     sondes et l'imagerie (BathyView s'y branche sans rien saisir) ; changer les réglages ou lancer un
     enregistrement demande un code d'appairage, saisi une fois par appareil (code affiché par HydroBridge, ou
     écrit dans un fichier de la carte SD d'un Raspberry Pi sans écran).
  2. Réseau du bord ; tout avec code : même la lecture demande l'appairage (BathyView compris, une fois).
  3. Machine seule (`localhost`) par défaut ; réseau du bord à activer dans un fichier de réglage (le plus
     fermé ; un Raspberry Pi sans écran demande alors une manipulation de la carte SD).
- Dans tous les cas : rien n'est envoyé hors du réseau local, aucun service extérieur.
- **Recommandation** : option 1.
- **Réponse** (2026-11-28) : **réseau du bord ; lecture libre, commandes avec code**.
- Étape 6 (archivage, 2026-11-28) : **accord de l'auteur pour tout**. Fait : `margouilla/bathycore` et
  `margouilla/HydroBridge_pi` archivés sur GitHub (README de renvoi, lecture seule ; HydroBridge_pi reste privé).
  Essai réel de BathyView par l'auteur : compilation, lecture des bases de PersonalDepth, import Litto3D 1 m : OK.

## Q6 — 2026-11-28 — Tri de `OpenCPN_HydroBridge\` avant archivage (§ 6.2, point 6)

Hors du dépôt `HydroBridge_pi` (déjà repris), le dossier contient :

| Élément | Contenu | Proposé |
|---|---|---|
| `essais\mcap\` | sources de l'essai MCAP du 2026-11-27 (D5) : `hb_mcap_essai.cpp`, `CMakeLists.txt`, `essai.ps1`, `resultats\resultat.txt` ; plus `build\`, une copie de MCAP et des `.mcap` d'essai | **utile** : sources et `resultat.txt` copiés dans `OpenBathy/tests/hydrobridge/essai-mcap/` (référence de D5, cité par `docs/hydrobridge/HydroBridge_pi-essai-mcap.md`) ; `build\`, la copie de MCAP et les `.mcap` non repris |
| `docs\`, `HydroBridge_pi-modele-donnees-contrat*.md` | renvois vers le dépôt, sans contenu | archivés tels quels |
| `Claude outputs\` | deux images d'aperçu (conception, schéma) | archivées (pas dans le dépôt public) |
| `Gemini\Emulateur\` | base SQLite d'équipements marins, scripts de collecte, interface de simulateur, photos d'appareils (23 fichiers, 3 Mo) | archivé, **pas** dans le dépôt public : photos et données collectées de sources tierces, licences inconnues ; la simulation est le rôle de HydroSim |

Archivage : le dossier entier (dépôt `HydroBridge_pi` compris) reste à sa place, passé en **lecture seule**
(attribut Windows), avec un `ARCHIVE-LISEZMOI.md` de renvoi vers OpenBathy. Rien n'est supprimé.

- **Recommandation** : comme proposé.
- **Réponse** (2026-11-28) : **comme proposé**.

## Q7 — 2026-11-29 — T03 : seuils du brut MCAP (§ 6.2, point 4 : taille des fichiers)

La note fichiers v0.2 (§ 8, points 3 et 4) laisse « à trancher » : durée d'un bloc MCAP, seuils de découpage,
fréquence des repères `/hb/clock`. Ils fixent ce qu'un arrêt brutal peut perdre et la taille des fichiers.

- **Options** :
  1. **Comme proposé** : bloc fermé et vidé chaque seconde (perte maximale ≈ 1 s), nouveau fichier toutes les
     60 min ou 500 Mo, repère d'horloge toutes les 10 s ; tous réglables par l'appelant (essais avec de petits
     seuils), sans réglage visible avant l'interface (T05).
  2. Blocs plus longs (5 s : un peu moins de place prise par les index, perte jusqu'à 5 s) ; fichiers de 30 min.
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1** (comme proposé).

## Q8 — 2026-11-29 — T03 : nom du poste dans le brut (§ 6.2, point 5 : vie privée)

La note fichiers v0.2 (§ 2.1) met le **poste** dans la métadonnée `session` de chaque fichier brut. Le nom de
l'ordinateur contient souvent le nom de son propriétaire (« PC-de-Marc ») ; un brut peut être donné à un
chercheur ou partagé (CSB).

- **Options** :
  1. **Jamais le nom de la machine** : l'enregistreur ne le lit pas ; le champ `host` est rempli par l'appelant
     avec un identifiant anonyme tiré au hasard une fois par installation (le service le fera en T05), ou absent.
  2. Nom de la machine tel quel (pratique pour trier les fichiers de plusieurs postes, mais personnel).
  3. Aucun champ poste.
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1**, identifiant anonyme tiré une fois par installation ; un
  identifiant anonyme lié à un compte sera peut-être étudié plus tard.

## Q9 — 2026-11-29 — BathyView sur `libs/` : sommes de contrôle vérifiées par défaut (§ 6.2, point 4)

En passant sur `libs/util`, BathyView prend les contrôles par défaut de la bibliothèque (D14). Aujourd'hui il ne
les fait pas :
- **flux zlib** (`pd::ZlibInflate` ignore l'adler32 final) : blocs deflate des **GeoTIFF** importés, tuiles
  `.pdgrid` (grilles de référence verticale) et `.pdtide` (marée). Un bloc abîmé dont l'adler32 est faux serait
  **refusé** avec le message qui existe déjà (« TIFF : bloc compressé illisible », « Tuile .pdgrid corrompue »,
  « Tuile .pdtide corrompue ») au lieu d'être lu (données fausses à l'affichage). Les tuiles `.pdb` / `.pdi` et
  le netCDF étaient déjà contrôlés (miniz `uncompress`).
- **archives zip** téléchargées (NOAA VDatum, Shom…) : CRC-32 de chaque fichier vérifié ; fichier abîmé
  **refusé** et non laissé sur le disque (le 7z était déjà contrôlé). Message nouveau : voir Q10.
- Effets de bord du même passage (améliorations, sans réglage) : archives zip de **plus de 4 Go (zip64)
  acceptées** (refusées aujourd'hui avec un message) ; archives lues en flux (moins de mémoire) ; fichier extrait
  à moitié effacé en cas d'échec. (Correction du 2026-11-29 : la mention d'un `.prj` de dossier accentué non lu
  était fausse ; `BathyLayer` l'ouvrait déjà par un chemin UTF-8.)
- Coût : négligeable (un adler32 / CRC-32 par bloc déjà décompressé).
- Essai touché : `bathyview_core` fabrique un flux zlib « stocké » avec un adler32 nul (commentaire « adler32
  non vérifié ») ; il calculerait le vrai adler32 (même vérification), et un cas « adler32 faux refusé » est
  ajouté. Aucun autre fichier de référence des essais n'a de somme fausse (à confirmer par la CI).

- **Options** :
  1. **Contrôles par défaut partout** (règle du dépôt, D14) ; l'essai ci-dessus corrigé comme décrit.
  2. BathyView garde le comportement d'avant : `checkAdler = false`, `checkCrc = false` à ses appels (aucun
     changement visible ; écart à la règle noté au journal).
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1** (contrôles par défaut partout). Plan de la session validé ; delaunator
  traité comme notre code (corrections de PersonalDepth gardées), pas dans `deps/`.

## Q10 — 2026-11-29 — BathyView : message « zip abîmé » et ses traductions (§ 6.2, point 1 : textes)

Message de `libs/util` (déjà en français), affiché dans BathyView si Q9 option 1 :
`Archive zip : somme de contrôle fausse (<nom du fichier>)`, sur le modèle du message 7z existant
(« Archive 7z : somme de contrôle fausse (fichier abîmé) »).

- **Proposé** : anglais `Zip archive: wrong checksum (<name>)` ; russe `Архив zip: неверная контрольная сумма
  (<имя>)` (`LangTable.inc`, `LangTableRu.inc`, `BathyView_ru.po`). Le message « zip64 non prise en charge »
  n'est plus affiché (zip64 accepté) ; ses traductions restent dans les tables tant que PersonalDepth existe
  (sans effet).
- **Options** : 1. comme proposé ; 2. autre texte.
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **comme proposé**.

## Q11 — 2026-11-29 — T04 : réglages d'une connexion NMEA 0183 et leurs valeurs par défaut (§ 6.2, points 1 et 4)

T04 n'affiche rien (la page web vient en T05), mais fixe les réglages qu'elle montrera et leurs valeurs par
défaut. Le délai de silence est un compromis visible : trop court, une source lente (1 phrase toutes les 2 s)
paraît perdue ; trop long, une vraie perte est signalée tard.

| Réglage | Série | UDP | TCP (client) |
|---|---|---|---|
| Nom de la connexion (canal `/raw/<nom>`) | oui | oui | oui |
| Port / adresse | `COM3`, `/dev/ttyUSB0`… | port (défaut **10110**) | hôte + port (défaut **10110**) |
| Débit | **4800** (choix : 4800, 9600, 19200, 38400, 57600, 115200) ; 8N1 fixe | — | — |
| Délai de silence avant « source perdue » | **5 s** | **5 s** | **5 s** |
| Nouvel essai d'ouverture / de connexion | **toutes les 2 s** | — | **toutes les 2 s** |

- **Options** :
  1. **Comme le tableau** ; débit, délai et intervalle réglables par connexion ; 8N1 fixe (parité et bits d'arrêt
     ajoutés seulement si un appareil réel le demande).
  2. Délai de silence de 10 s (moins de fausses alertes, perte vue plus tard).
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1** (comme le tableau).

## Q12 — 2026-11-29 — T04 : adresse d'écoute UDP (§ 6.2, point 5 : réseau, vie privée)

Une connexion UDP **écoute** un port ; elle n'envoie rien. Les multiplexeurs Wi-Fi et les passerelles diffusent
souvent leurs phrases à tout le réseau du bord : pour les recevoir, il faut écouter sur toutes les interfaces.
Écouter sur toutes les interfaces veut dire aussi qu'un appareil du même réseau peut injecter des phrases (il
serait enregistré comme une source de cette connexion).

- **Options** :
  1. **Toutes les interfaces par défaut** (`0.0.0.0`, comme OpenCPN), adresse d'écoute réglable par connexion
     (ex. `127.0.0.1` pour HydroSim ou un logiciel de la même machine).
  2. Machine seule (`127.0.0.1`) par défaut ; réseau du bord à choisir dans le réglage (un multiplexeur Wi-Fi ne
     marche qu'après ce choix).
- **Recommandation** : option 1 (cohérent avec Q5 : le réseau du bord est la zone de confiance).
- **Réponse** (2026-11-29) : **option 1** (toutes les interfaces par défaut, adresse réglable).

## Q13 — 2026-11-29 — T04 : matériel série, et renvoi vers OpenCPN (§ 6.2, points 2 et 1)

**a) Matériel.** NMEA 0183 est en RS-422 (différentiel) ; un PC n'a plus de port série. Rien à acheter pour UDP /
TCP (multiplexeur Wi-Fi ou passerelle déjà à bord). Pour une liaison série, la documentation dirait :
- adaptateur **USB – NMEA 0183 / RS-422 à isolation galvanique** recommandé (évite les boucles de masse avec le
  bord) ; un adaptateur USB – RS-232 ordinaire marche souvent en écoute seule, sans garantie ;
- Raspberry Pi : adaptateur USB comme ci-dessus ; **pas** de branchement direct sur les broches UART (3,3 V) ;
- aucune marque imposée ; essais sans matériel par ports virtuels (com0com sous Windows, pty sous Linux).

**b) Renvoi vers OpenCPN.** La conception (§ 12, V0 étape 5) met « NMEA 0183 direct **et renvoi vers OpenCPN** »
dans la même étape. Le renvoi ajoute des réglages visibles (adresse, port, phrases renvoyées) et la prévention
des boucles (OpenCPN qui renverrait le flux à HydroBridge).

- **Options** :
  1. **a)** comme ci-dessus ; **b)** renvoi dans une tâche à part (T04b), après T04 : T04 se limite à
     l'acquisition et au brut.
  2. **b)** renvoi dans T04 (UDP vers `127.0.0.1:10111` par défaut, toutes les phrases reçues, anti-boucle par
     exclusion du port de renvoi).
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **b) accepté** : renvoi vers OpenCPN dans une tâche à part (T04b). **a)** laissé au choix de Claude Code
  (2026-11-29) : **comme proposé**, écrit dans `apps/hydrobridge/README.md` (« Matériel pour les connexions NMEA 0183 »).

## Q14 — 2026-11-29 — Session 4 : réglages et textes du direct dans BathyView (§ 6.2, point 1)

Contrat C2 § 4.2 et § 7. Proposé :

- **Fenêtre BathyView, nouvel onglet « Direct »** (après « Affichage ») :
  - case « Recevoir le direct de HydroBridge » — **cochée par défaut** (sans service joignable, rien ne change ;
    BathyView réessaie toutes les 5 s, sans message) ;
  - « Adresse de HydroBridge » (défaut `localhost`) et « Port » (défaut `10120`) ;
  - ligne d'état : « HydroBridge : déconnecté » · « HydroBridge : connexion… » · « HydroBridge : connecté
    (<adresse>) » · « HydroBridge : version incompatible (protocole <x>) » ; dessous : « Session : <début UTC> —
    <n> sondes reçues » et, s'il y a lieu, « SIMULATION » ;
  - case « Afficher les sondes du direct » (cochée) ; bouton « Effacer les sondes du direct ».
- **Sur la carte** :
  - sondes du direct en points colorés par la palette de BathyView (même échelle que la bathymétrie) ;
    « douteux » : point cerclé ; « rejeté » : point gris ;
  - bandeau « SIMULATION » (en haut, rouge) tant que la session reçue est simulée ;
  - bandeau « GNSS À L'ESTIME » quand `status.gnss` l'annonce (contrat § 7) ;
  - « HydroBridge : déconnecté » en petit en bas de carte **seulement après une perte** de connexion (jamais si
    BathyView n'a jamais été connecté : l'utilisateur sans HydroBridge ne voit rien).
- Traductions anglaise et russe proposées dans les tables (`LangTable.inc`, `LangTableRu.inc`, `.po`), sur le modèle
  des textes existants : « Direct » → *Live* / *Прямой приём* ; « HydroBridge : déconnecté » → *HydroBridge:
  disconnected* / *HydroBridge: нет связи* ; « SIMULATION » → *SIMULATION* / *СИМУЛЯЦИЯ* ; « GNSS À L'ESTIME » →
  *GNSS DEAD RECKONING* / *GNSS: СЧИСЛЕНИЕ* (liste complète relue avec vous avant le commit).

- **Options** : 1. comme proposé ; 2. case décochée par défaut (le direct s'active à la main) ; 3. autre
  disposition (dans l'onglet « Données »).
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1** (comme proposé). Plan de la session 4 validé.

## Q15 — 2026-11-29 — Session 4 : profondeurs affichées en direct et mémoire (§ 6.2, points 1 et 4)

HydroBridge envoie des profondeurs **sous la surface** (`zref = surface`, contrat § 3) ; le contrat § 7 prévoit la
réduction au ZH par le module de marée de BathyView et une mise en grille dans une source « Direct ».

- **Options** :
  1. **Cette session : affichage seul**, profondeurs **sous la surface** telles que reçues (légende de l'onglet :
     « profondeurs sous la surface, sans marée ») ; rien n'est écrit dans la base ; sondes de la session gardées en
     mémoire jusqu'à **1 million** (≈ 40 Mo ; au-delà les plus anciennes sont retirées de l'affichage, elles restent
     chez HydroBridge). Réduction au ZH, source « Direct » et mise en grille : tâche suivante.
  2. Réduction au ZH dès cette session, par le réglage de marée courant de BathyView (allonge la tâche).
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1** (affichage seul, sous la surface, 1 million de sondes). Plan de la session 4 validé.

## Q16 — 2026-11-29 — Session 4 : sondes produites par HydroBridge (§ 6.2, points 4 et 5)

a) **Nom de la machine dans `status.host`** : l'exemple du contrat porte `"host":"raspberrypi"`. Comme pour le brut
   (Q8), proposé : **jamais le nom de la machine** ; `host` = identifiant anonyme de l'installation (le même que
   `host_id` du brut). Le contrat passe en v0.6 sur ce point.

b) **Profondeur sous la surface sans immersion connue du transducteur** : `DPT` donne la profondeur sous le
   transducteur et un décalage (positif : vers la surface ; négatif : vers la quille) ; `DBT` seulement sous le
   transducteur. Proposé : réglage par sondeur « immersion du transducteur » (structure C++ aujourd'hui, visible
   dans la page web en T05). Ordre : réglage s'il est donné, sinon décalage `DPT` positif ; **sinon** la sonde est
   envoyée sous le transducteur avec l'état **« douteux »** (jamais présentée comme juste).
   Variante : sondes refusées tant que l'immersion est inconnue.

c) **Retard du direct** : la position de chaque sonde est interpolée entre deux positions GNSS (pas extrapolée) ;
   une sonde attend donc la position suivante (≤ 1 s à 1 Hz), plus le lot de 1 s : ≈ **2 s** entre la mesure et
   l'affichage dans BathyView. Sans nouvelle position après 3 s, la sonde part avec la dernière position connue et
   l'état « douteux ».

- **Recommandation** : a) identifiant anonyme ; b) comme proposé (douteux) ; c) comme proposé.
- **Réponse** (2026-11-29) : **comme recommandé** : a) identifiant anonyme ; b) douteux ; c) comme proposé. Plan de la session 4 validé.

## Q17 — 2026-11-29 — Session 4 : code d'appairage (§ 6.2, points 1 et 5)

Q5 a fixé le principe (lecture libre, commandes avec code) et renvoyé la forme du code à la page web. Cette
session ne crée **aucune commande** : le service n'accepte que `hello` et `fetch` ; tout autre message reçoit
`error` (`"code":"refused"`), qu'il vienne d'un appareil appairé ou non.

- **Options** :
  1. **Rien d'appairage dans cette session** ; forme du code (longueur, affichage, fichier de la carte SD, durée de
     validité) proposée avec la page web (T05).
  2. Le proposer dès maintenant (code de 6 chiffres tiré au premier lancement, écrit dans un fichier du dossier de
     HydroBridge, saisi une fois par appareil, appairages révocables), sans commande à protéger encore.
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1** (appairage avec la page web, T05). Plan de la session 4 validé.

## Q18 — 2026-11-29 — Avis de licence du code tiers dans le paquet de BathyView (§ 6.2, point 3 : licence)

Le paquet de BathyView (`pd-package`, « Artifacts » de la CI) ne contient que `license.txt` (GPL d'OpenBathy).
Or le plugin inclut du code tiers sous licence MIT qui demande que son avis accompagne toute copie : **miniz**
(déjà le cas avant cette session) et désormais **CivetWeb** (session 4) ; SQLite et le SDK LZMA sont dans le
domaine public (aucun avis exigé). Même question plus tard pour les paquets de HydroBridge (MCAP, miniz, CivetWeb).

- **Options** :
  1. **Ajouter au paquet un fichier `third-party-licenses.txt`** : avis MIT de miniz et de CivetWeb (texte
     de leurs fichiers `LICENSE` de `deps/`), mention du domaine public pour SQLite et le SDK LZMA ; même règle pour
     HydroBridge quand il aura un paquet.
  2. Ne rien changer tant qu'aucune version n'est publiée (les paquets de la CI ne sont pas une publication).
- **Recommandation** : option 1, dans une petite tâche à part (aucune version publiée d'ici là).
- **Réponse** (2026-11-30) : **option 1** ; fait dans la suite de la session 4 (`third-party-licenses.txt`, avec en
  plus l'avis MIT de delaunator-cpp, code d'origine MIT dans BathyView). Renvoi vers OpenCPN (T04b) : accepté, dans
  une nouvelle session.

## Q19 — 2026-11-29 — Place du message « HydroBridge : déconnecté » sur la carte (§ 6.2, point 1)

Essai de l'auteur : le message n'a pas été vu. Il est dessiné tout en bas à gauche de la carte (Q14), là où
OpenCPN met sa barre des cartes et l'échelle, qui le cachent probablement (le client détecte bien la perte : essai
`c2` ; la ligne d'état de l'onglet Direct passe à « HydroBridge : déconnecté » ; chaque changement d'état est
désormais écrit dans `opencpn.log`, ligne « BathyView : HydroBridge … »).

- **Options** :
  1. **En haut au centre, sous les autres bandeaux** (SIMULATION, GNSS À L'ESTIME), fond gris, même taille.
  2. En bas à gauche mais remonté au-dessus de la barre des cartes d'OpenCPN (hauteur de cette barre variable
     selon les réglages d'OpenCPN : placement moins sûr).
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1**. Liste des textes du direct (Q14) relue et acceptée.

## Q20 — 2026-11-30 — T04b : renvoi de la navigation vers OpenCPN, réglages et valeurs par défaut (§ 6.2, points 1, 4 et 5)

HydroBridge ouvre seul les ports des instruments ; il renvoie à OpenCPN les phrases reçues, **telles quelles**
(octets du brut, somme comprise), en UDP, une phrase par datagramme, au fil de l'eau. Dans OpenCPN, l'utilisateur
ajoute une fois une connexion réseau « UDP, entrée seule » sur le port choisi. Réglages que montrera la page web
(T05) :

| Réglage | Proposé |
|---|---|
| Renvoi actif | **oui** (sans lui, le bateau n'est plus sur la carte d'OpenCPN) |
| Destination | **`127.0.0.1:10111`** (OpenCPN sur la même machine ; 10110 est déjà l'écoute de HydroBridge) ; autre adresse possible (OpenCPN sur une tablette du bord) |
| Phrases renvoyées | **toutes**, de toutes les connexions ; sinon, par connexion : « toutes », « aucune » ou une liste de types (`RMC`, `GGA`, `VTG`, `HDT`, `ZDA`, `DPT`…, quel que soit l'émetteur `GP` / `GN` / `SD`…) |
| Phrases à somme fausse ou absente, phrases coupées | **non renvoyées** (OpenCPN les rejette ; comptées) |
| `$PHBSIM` (marque de HydroSim) | **renvoyée** (une source simulée reste simulée pour OpenCPN aussi ; OpenCPN l'ignore) |

**Boucles** : un renvoi vers une adresse et un port qu'écoute une connexion UDP de HydroBridge (même machine,
adresse de diffusion, ou toutes les interfaces) est **refusé** au démarrage, avec le message « renvoi refusé :
HydroBridge écoute déjà <adresse>:<port> (connexion <nom>) — choisir un autre port ». Une boucle réglée dans
OpenCPN lui-même (sortie d'OpenCPN vers le port d'écoute de HydroBridge) ne se voit pas d'ici : la documentation
dit de régler la connexion d'OpenCPN en **entrée seule**.

**Compromis visible** : si OpenCPN est lent ou absent, les phrases en trop sont **abandonnées pour OpenCPN**
(file bornée, comptées), jamais retardées : le brut et les sondes ne sont jamais touchés.

- **Options** :
  1. **Comme le tableau** (renvoi actif vers `127.0.0.1:10111`, toutes les phrases, sauf sommes fausses).
  2. Renvoi inactif par défaut (l'utilisateur l'active en réglant OpenCPN).
  3. Comme 1, mais phrases à somme fausse renvoyées aussi (flux strictement identique à l'entrée).
- **Recommandation** : option 1.
- **Réponse** (2026-11-30) : **option 1** (comme le tableau) ; plan de T04b accepté.

## Q21 — 2026-11-30 — T05a : exécutable, emplacements des fichiers (§ 6.2, points 1 et 4)

Le service devient un exécutable à part, lancé en console (l'installer comme service du système — systemd, service
Windows, image Raspberry Pi — est une tâche de distribution, plus tard).

| Élément | Proposé |
|---|---|
| Nom de l'exécutable | `hydrobridge` (`hydrobridge.exe`) |
| Options | `--config <fichier>` (autre fichier de configuration), `--version`, `--nouveau-code` (tire un nouveau code d'appairage et s'arrête) ; noms français comme le reste de l'interface |
| Dossier de configuration | Windows `%APPDATA%\OpenBathy\HydroBridge\` ; Linux / Raspberry Pi `~/.config/hydrobridge/` ; macOS `~/Library/Application Support/HydroBridge/` |
| Dossier des données (brut, `.hbj`) | Windows et macOS `Documents\HydroBridge\` ; Linux / Raspberry Pi `~/HydroBridge/` ; réglable |
| Rangement | **un dossier par session** : `<données>\2026-11-30_1723_49ea4512\` (brut `.hbr.mcap` et `.hbj` de la session ensemble : une session se copie ou se donne d'un bloc) |
| Messages | console (au lancement : version, adresse de la page, code d'appairage, dossier des données ; puis changements d'état des sources et erreurs) ; les 200 derniers aussi dans la page |

- **Options** :
  1. **Comme le tableau**.
  2. Comme 1, mais tous les fichiers de la session à plat dans le dossier des données (comme le banc d'essai).
- **Recommandation** : option 1.
- **Réponse** (2026-11-30) : **option 1** (comme recommandé) ; plan de T05a validé.

## Q22 — 2026-11-30 — T05a : fichier de configuration et valeurs au premier lancement (§ 6.2, points 1, 4 et 5)

Fichier `hydrobridge.json` dans le dossier de configuration, lisible et modifiable à la main (la page web l'écrira
en T05b). Créé au premier lancement avec :

| Réglage | Premier lancement |
|---|---|
| Langue | celle du système si français, sinon anglais (Q25) |
| Dossier des données | Q21 |
| Enregistrer dès le lancement | **oui** (Raspberry Pi sans écran : rien à toucher en mer) |
| Session simulée (essais avec HydroSim) | **non** ; les sondes restent marquées simulées dès qu'une `$PHBSIM` arrive (règle actuelle) |
| Page web et WebSocket | toutes les interfaces (réseau du bord, Q5), port **10120** |
| Connexions | **une** connexion UDP `nmea`, port **10110**, toutes les interfaces (Q11, Q12) ; série et TCP à ajouter |
| Sondeurs | aucune immersion réglée (sondes « douteux » sans décalage `DPT`, Q16 b) |
| Renvoi vers OpenCPN | actif, `127.0.0.1:10111`, toutes les phrases (Q20) |
| Brut | fichier toutes les 60 min ou 500 Mo, bloc 1 s, repère 10 s (Q7) |
| Lots du direct | 1 s (0,2 à 5 s) |

Fichier mal écrit ou réglage refusé au lancement : le service **ne démarre pas** et dit pourquoi (message par
erreur), sans toucher au fichier. L'identifiant d'installation et l'appairage sont rangés **à part**
(`installation.json`, `appairage.json`) : le fichier de configuration peut être envoyé pour une aide sans rien
de personnel ni de secret.

- **Options** :
  1. **Comme le tableau**.
  2. Aucune connexion au premier lancement (l'utilisateur ajoute la sienne ; rien n'écoute le réseau avant).
  3. Enregistrement non démarré au lancement (début par la page seulement).
- **Recommandation** : option 1.
- **Réponse** (2026-11-30) : **option 1** (comme recommandé) ; plan de T05a validé.

## Q23 — 2026-11-30 — T05a : début / fin d'enregistrement et réglages changés en cours (§ 6.2, points 1 et 4)

Le service tourne sans enregistrer (`idle`) : la page reste joignable, rien n'est ouvert. « Début » ouvre les
connexions, le brut et le journal (nouvelle session, nouveau dossier) ; « Fin » ferme tout (`session_end`). Le
renvoi vers OpenCPN ne marche que pendant un enregistrement (les ports des instruments ne sont ouverts qu'alors).

Réglages changés **pendant** un enregistrement (connexions, renvoi, brut, sondeurs) :

- **Options** :
  1. **Appliqués tout de suite en fermant la session et en ouvrant une nouvelle** (coupure de 1 à 2 s ; deux
     sessions, chacune avec des réglages constants : une recette et un brut cohérents). La page prévient avant.
  2. Gardés pour le prochain « Début » (rien ne change tant que l'enregistrement dure ; la page le signale).
  3. Comme 1 pour les connexions et le brut, mais renvoi et immersion appliqués sans changer de session.
- Changement du port de la page / du WebSocket : toujours au prochain lancement (sinon la page se couperait
  elle-même).
- **Recommandation** : option 1.
- **Réponse** (2026-11-30) : **option 1** (comme recommandé) ; plan de T05a validé.

## Q24 — 2026-11-30 — T05a : code d'appairage (§ 6.2, points 1 et 5 ; suite de Q5 et Q17)

Lecture libre (BathyView, état) ; commandes (réglages, début / fin, appareils) avec appairage.

| Élément | Proposé |
|---|---|
| Code | **6 chiffres**, tiré au hasard au premier lancement ; gardé jusqu'à ce qu'on en demande un nouveau (`--nouveau-code`, ou depuis un appareil appairé) |
| Où le lire | console au lancement ; fichier `appairage-code.txt` du dossier de configuration (Raspberry Pi sans écran : par SSH, ou carte SD lue sur un PC) |
| Saisie | une fois par appareil (navigateur), avec un nom d'appareil (défaut « Appareil 1 », « Appareil 2 »…) ; le service rend un jeton aléatoire que le navigateur garde ; le service n'en garde que l'empreinte |
| Durée | appairage valable jusqu'à sa révocation (liste des appareils dans la page) ; un nouveau code ne révoque pas les appareils déjà appairés |
| Essais faux | après **5** codes faux, plus aucun essai accepté pendant **60 s** (un million de codes : des mois pour tout essayer) |
| Machine locale | une page ouverte **sur la machine de HydroBridge** (`127.0.0.1`) n'a **pas** besoin de code (qui y a accès lit déjà le fichier du code) |

Limite à connaître : la page est en HTTP simple (pas de chiffrement) ; un appareil qui écoute le Wi-Fi du bord
pourrait voir passer un jeton. C'est la zone de confiance de Q5 ; HTTPS demanderait des certificats que les
navigateurs refusent sur un réseau local.

- **Options** :
  1. **Comme le tableau**.
  2. Comme 1, mais la machine locale aussi avec code.
  3. Code à usage unique (nouveau code tiré après chaque appairage réussi).
- **Recommandation** : option 1.
- **Réponse** (2026-11-30) : **option 1** (comme recommandé) ; plan de T05a validé.

## Q25 — 2026-11-30 — T05a : langue de HydroBridge (§ 6.2, point 1)

Textes écrits en français, table de traduction anglaise (architecture § 5) ; messages de la console, erreurs de
réglage et page web.

- **Options** :
  1. **Une langue pour tout le service**, réglage `langue` (`fr` / `en`), défaut : langue du système (français si
     le système est en français, sinon anglais) ; changée dans la page (s'applique tout de suite à la page, aux
     messages suivants de la console).
  2. Page dans la langue de chaque navigateur (un téléphone en anglais, un PC en français), console dans la langue
     du système (les messages d'erreur du service traduits pour chaque appareil : un peu plus de travail).
- **Recommandation** : option 1 (option 2 possible plus tard sans rien casser).
- **Réponse** (2026-11-30) : **option 1** (comme recommandé) ; plan de T05a validé.

## Q26 — 2026-11-30 — T05b : maquette et textes de la page web (§ 6.2, points 1, 4 et 5)

Page servie par HydroBridge sur `http://<machine>:10120/` (PC, tablette, téléphone), sans Internet ni ressource
extérieure. Une seule page, trois onglets ; elle se met à jour seule (état toutes les secondes) et se reconnecte
seule. Langue : celle du service (Q25), changée dans les réglages.

**Bandeau du haut** (toujours visible) :

```
┌──────────────────────────────────────────────────────────────┐
│ HydroBridge 0.1.0          ● Enregistrement 00:42:17  [Fin]  │   ou   ○ En attente  [Début]
│ [ État ]  [ Réglages ]  [ Appareils ]                        │
├──────────────────────────────────────────────────────────────┤
│ SIMULATION                                    (rouge, si simulé) │
│ Lecture seule : appairez cet appareil pour commander. [Appairer] │  (si non appairé)
│ Connexion à HydroBridge perdue — nouvel essai…  (gris, si perdue) │
└──────────────────────────────────────────────────────────────┘
```

Boutons **Début / Fin** : seulement pour un appareil appairé (ou la machine elle-même). « Fin » demande
confirmation : « Arrêter l'enregistrement ? ».

**Onglet État** (cartes empilées sur téléphone, sur deux colonnes sur PC) :

```
Enregistrement                         Sources
 Session     213f4876                   Nom    Transport            État     Phrases  Sommes fausses  Pertes
 Début       30/11 18:28 (heure locale)  gnss   UDP:127.0.0.1:10110  active    1 204        0            0
 Durée       00:42:17                   sonde  COM3 4800 8N1        perdue      380        2            1
 Taille      12,4 Mo   Place libre 41 Go                                       motif : silence
 Fichiers    2 fermés
Renvoi vers OpenCPN                    Direct (BathyView)
 Destination 127.0.0.1:10111            Appareils connectés  2
 Renvoyées   1 520   Écartées  12       Sondes produites     8 231
 Abandonnées 0       Erreurs   0        Flux : sonde/SD (DPT) 5,0 Hz [simulé]   refusées (ordre) 0
Messages (200 derniers, le plus récent en haut ; avertissements en orange, erreurs en rouge)
 18:28:26  source « gnss » active
```

Une source perdue est en orange, un renvoi en erreur en orange, une erreur du service en rouge en tête de l'onglet.

**Onglet Réglages** (champs grisés si l'appareil n'est pas appairé) :

```
Général      Langue [Français ▾]   ☑ Enregistrer dès le lancement   ☐ Session simulée (essais avec HydroSim)
             Dossier des données [C:\Users\…\Documents\HydroBridge]  (masqué si non appairé)
Connexions   nmea   UDP   toutes les interfaces : 10110            [Modifier] [Supprimer]
             [+ Ajouter une connexion]
               ↳ formulaire : Nom · Type (Série / UDP / TCP) · Port série + Débit (série) · Adresse + Port
                 (UDP : adresse d'écoute, vide = toutes les interfaces ; TCP : hôte) · Délai de silence (s) ·
                 Nouvel essai (s)
Sondeurs     Immersion du transducteur (m), par connexion ou connexion/émetteur : sonde/SD 0,50  [Supprimer]
             [+ Ajouter]
Renvoi vers  ☑ Actif   Adresse [127.0.0.1]  Port [10111]
OpenCPN      ☐ Renvoyer les phrases à somme fausse   ☑ Renvoyer $PHBSIM (marque de simulation)
             Par connexion : nmea [Toutes ▾ | Aucune | Types : RMC, GGA, …]
Brut         Nouveau fichier toutes les [60] min ou [500] Mo · Bloc écrit toutes les [1] s · Repère d'horloge
             toutes les [10] s
Direct       Lots de sondes toutes les [1] s (0,2 à 5)
Réseau       Adresse [toutes les interfaces]  Port [10120]   (appliqué au prochain lancement)
                                                  [Annuler les changements]  [Enregistrer les réglages]
```

- Enregistrer pendant un enregistrement : confirmation « Un enregistrement est en cours : ces réglages ferment la
  session et en ouvrent une nouvelle (coupure de 1 à 2 s). Continuer ? » (Q23).
- Réglages refusés : la liste des messages du service sous le bouton, rien n'est changé.

**Onglet Appareils** :

```
Non appairé :  Code d'appairage [______]  Nom de cet appareil [Tablette cockpit]  [Appairer]
               Le code est affiché dans la console de HydroBridge et écrit dans appairage-code.txt.
Appairé :      Cet appareil : Tablette cockpit
               Appareils appairés : Tablette cockpit (30/11/2026) [Révoquer] · PC de navigation [Révoquer]
               [Nouveau code d'appairage] → « Nouveau code : 482913 (les appareils appairés le restent) »
Machine elle-même : « Cette machine commande HydroBridge sans code. »
```

Révoquer cet appareil-ci demande confirmation (« Révoquer cet appareil ? Il faudra le code pour l'appairer de
nouveau. »). Le jeton est gardé par le navigateur (stockage local de la page, propre à l'adresse de HydroBridge).

**Présentation** : thème clair ou sombre selon le réglage du système de l'appareil ; gros boutons (doigt, bateau
qui bouge) ; nombres avec la virgule en français ; heures en heure locale de l'appareil.

**Textes** (français → anglais) :

| Français | Anglais |
|---|---|
| État · Réglages · Appareils | Status · Settings · Devices |
| ● Enregistrement · ○ En attente · Début · Fin | ● Recording · ○ Waiting · Start · Stop |
| Arrêter l'enregistrement ? | Stop recording? |
| SIMULATION | SIMULATION |
| Lecture seule : appairez cet appareil pour commander. · Appairer | Read only: pair this device to control HydroBridge. · Pair |
| Connexion à HydroBridge perdue — nouvel essai… | Connection to HydroBridge lost — retrying… |
| Enregistrement · Session · Début · Durée · Taille · Place libre · Fichiers · {0} fermés | Recording · Session · Started · Duration · Size · Free space · Files · {0} closed |
| Aucun enregistrement | No recording |
| Sources · Nom · Transport · État · Phrases · Sommes fausses · Pertes · motif : {0} | Sources · Name · Transport · State · Sentences · Bad checksums · Losses · reason: {0} |
| en attente · active · perdue | waiting · active · lost |
| Renvoi vers OpenCPN · Destination · Renvoyées · Écartées · Abandonnées · Erreurs · inactif | Forwarding to OpenCPN · Destination · Forwarded · Filtered · Dropped · Errors · off |
| Direct (BathyView) · Appareils connectés · Sondes produites · Flux · simulé · refusées (ordre) | Live (BathyView) · Connected devices · Soundings produced · Streams · simulated · refused (order) |
| Messages | Messages |
| Général · Langue · Français · English | General · Language · Français · English |
| Enregistrer dès le lancement · Session simulée (essais avec HydroSim) · Dossier des données | Record at launch · Simulated session (tests with HydroSim) · Data folder |
| Connexions · Ajouter une connexion · Modifier · Supprimer · Valider · Annuler | Connections · Add a connection · Edit · Remove · OK · Cancel |
| Nom · Type · Série · UDP · TCP · Port série · Débit · Adresse · Port | Name · Type · Serial · UDP · TCP · Serial port · Baud rate · Address · Port |
| toutes les interfaces · Hôte · Délai de silence (s) · Nouvel essai (s) | all interfaces · Host · Silence delay (s) · Retry (s) |
| Sondeurs · Immersion du transducteur (m) · connexion ou connexion/émetteur · Ajouter | Sounders · Transducer depth (m) · connection or connection/talker · Add |
| Actif · Renvoyer les phrases à somme fausse · Renvoyer $PHBSIM (marque de simulation) | On · Forward sentences with a bad checksum · Forward $PHBSIM (simulation mark) |
| Par connexion · Toutes · Aucune · Types | Per connection · All · None · Types |
| Brut · Nouveau fichier toutes les {0} min ou {1} Mo · Bloc écrit toutes les {0} s · Repère d'horloge toutes les {0} s | Raw data · New file every {0} min or {1} MB · Block written every {0} s · Clock mark every {0} s |
| Direct · Lots de sondes toutes les {0} s | Live · Sounding batches every {0} s |
| Réseau · appliqué au prochain lancement | Network · applied at next launch |
| Annuler les changements · Enregistrer les réglages · Réglages enregistrés | Discard changes · Save settings · Settings saved |
| Un enregistrement est en cours : ces réglages ferment la session et en ouvrent une nouvelle (coupure de 1 à 2 s). Continuer ? | A recording is running: these settings close the session and open a new one (1 to 2 s gap). Continue? |
| Code d'appairage · Nom de cet appareil · Le code est affiché dans la console de HydroBridge et écrit dans appairage-code.txt. | Pairing code · Name of this device · The code is shown in the HydroBridge console and written to appairage-code.txt. |
| Cet appareil : {0} · Appareils appairés · ajouté le {0} · Révoquer | This device: {0} · Paired devices · added {0} · Revoke |
| Révoquer cet appareil ? Il faudra le code pour l'appairer de nouveau. | Revoke this device? The code will be needed to pair it again. |
| Nouveau code d'appairage · Nouveau code : {0} (les appareils appairés le restent) | New pairing code · New code: {0} (paired devices stay paired) |
| Cette machine commande HydroBridge sans code. | This machine controls HydroBridge without a code. |
| Mo · Go · Hz | MB · GB · Hz |

Les messages du service (erreurs, journal) gardent les textes validés en Q27.

- **Options** :
  1. **Comme proposé** (trois onglets, thème du système, textes ci-dessus).
  2. Comme 1, avec en plus un **mode nuit** (rouge sur noir, pour garder la vision de nuit au cockpit), choisi
     dans la page.
  3. Autre disposition (dire laquelle : un seul écran déroulant sans onglets, autre ordre…).
- **Recommandation** : option 1 ; mode nuit plus tard si l'usage en mer le demande (rien ne l'empêche ensuite).
- **Réponse** (2026-11-30) : **option 1** (« option a » : comme proposé, sans mode nuit).

## Q27 — 2026-11-30 — T05a : relecture des textes de la console et des messages d'erreur (§ 6.2, points 1 et 4)

Q21 a validé **ce que** la console affiche ; les phrases exactes (99 textes, français et anglais) sont dans
`apps/hydrobridge/src/app/LangEn.inc` (une ligne par texte : français, anglais). Exemple de lancement :

```
19:28:25  HydroBridge 0.1.0
19:28:25  configuration : C:\Users\…\AppData\Roaming\OpenBathy\HydroBridge\hydrobridge.json
19:28:25  page web : http://localhost:10120/
19:28:25  page web sur le réseau du bord : http://192.168.4.20:10120/
19:28:25  code d'appairage : 108687 (fichier C:\Users\…\appairage-code.txt)
19:28:25  données : C:\Users\…\Documents\HydroBridge
19:28:25  enregistrement commencé : session 213f4876-…, dossier C:\Users\…\Documents\HydroBridge\2026-11-30_1828_213f4876
19:28:26  source « gnss » active
19:28:31  source « sonde » perdue : silence
arrêt demandé : fin de l'enregistrement…
19:28:39  enregistrement arrêté : session 213f4876-…
19:28:40  HydroBridge arrêté
```

Effet visible à connaître : un nouvel enregistrement est une nouvelle session ; **BathyView efface alors les sondes
du direct de la session précédente** (comportement de la session 4 : une session à la fois). Avec Q23 (réglage
changé pendant un enregistrement ⇒ nouvelle session), changer l'immersion d'un sondeur en mer efface donc
l'affichage du direct dans BathyView (les sondes restent dans le `.hbj`).

- **Options** :
  1. **Textes comme dans `LangEn.inc`** ; effet sur BathyView accepté pour l'instant ; garder plusieurs sessions
     affichées dans BathyView : avec la source « Direct » (tâche suivante de BathyView).
  2. Textes à reprendre (dire lesquels) ; et / ou BathyView garde l'affichage des sessions précédentes dès
     maintenant (petite tâche BathyView à part).
- **Recommandation** : option 1.
- **Réponse** (2026-11-30) : **option 1** (textes comme dans `LangEn.inc` ; effacement dans BathyView accepté, plusieurs sessions avec la source « Direct »).

## Q28 — 2026-12-01 — T06 : commandes, CSV exporté et données simulées (§ 6.2, points 1, 4 et 5)

Consigne : `docs/hydrobridge/taches/T06-ligne-de-commande.md`. Ce que l'utilisateur tape et lit :

**a) Forme des commandes** — dans l'exécutable `hydrobridge` existant (sans commande : le service, comme
aujourd'hui) :

```
hydrobridge info    <brut .hbr.mcap | .hbj | dossier de session>   [--json]
hydrobridge rejeu   <dossier de session> [--sortie <dossier>] [--remplacer]
hydrobridge export  <.hbj | dossier de session> [--sortie <fichier.csv>] [--rejetees]
hydrobridge --aide | <commande> --aide          (--langue fr|en partout)
```

Noms en français comme `--nouveau-code` (Q21) ; les mêmes en anglais acceptés (`replay`, `--output`,
`--replace`, `--include-rejected`, `--help`, `--language`), l'aide anglaise les montre.

**b) `rejeu`** : recalcule les sondes d'une session à partir du brut, avec la recette « direct » et l'immersion
des sondeurs enregistrée dans le brut ; nouveau `.hbj` marqué « rejeu », dans `<session>\rejeu\` par défaut ;
le brut n'est jamais touché ; un fichier existant n'est jamais remplacé sans `--remplacer`.

**c) Colonnes du CSV** — séparateur virgule, point décimal, une ligne d'entête (noms en anglais, comme le contrat
C2), champ vide = inconnu, sondes triées par temps :

```
time_utc,lat,lon,z_m,zref,quality,simulated,dead_reckoning,fix,tvu_m,stream,chan,f_khz,bi_db,e1,e2
2026-11-30T18:28:31.250000Z,47.6123456,-3.1234567,12.34,surface,valid,1,0,1,,0,0,200,,,
```

Lecture dans BathyView : *Format personnalisé*, 1 ligne d'entête, virgule, X = colonne 3, Y = 2, Z = 4,
date = 1 (gabarit automatique). Les sondes **rejetées** ne sont pas exportées sauf `--rejetees` ; les douteuses
le sont (colonne `quality`).

**d) Données simulées** (§ 5 : marquées jusqu'au bout) — une fois dans BathyView, un CSV ne porte plus la marque :
  1. **Nom du fichier** `…_SIMULATION.csv` imposé pour une session simulée (même avec `--sortie`), colonne
     `simulated` = 1 ; le message de fin le rappelle ; l'utilisateur voit « SIMULATION » dans le nom de la source
     de BathyView.
  2. Export d'une session simulée refusé sauf `--simulation` (en plus du point 1).
  3. Seulement la colonne `simulated` (le nom du fichier est libre).

**e) Revoir une sortie dans OpenCPN sans bateau** (facultatif dans T06) : `hydrobridge rejeu <session> --servir
[--vitesse 4]` sert la session rejouée à BathyView comme le direct (état `replay` du
contrat, déjà prévu ; BathyView l'affiche comme le direct) et renvoie la navigation vers OpenCPN (bateau
qui bouge sur la carte). Reprend le banc d'essai `test_ws --serve` déjà écrit.
  1. **Dans T06** (coût faible : le banc existe).
  2. Plus tard.

Rien d'autre de visible : aucun matériel, aucun réseau sauf e (réseau du bord, comme le service : Q5) ; le CSV
contient la trace du bateau mais reste un fichier local de l'utilisateur ; `info` montre l'identifiant anonyme
d'installation (Q8), jamais un chemin de la machine pris dans le brut (il n'y en a pas).

- **Recommandation** : a et b comme proposés ; c comme proposé ; d option 1 ; e option 1.
- **Réponse** (2026-12-01) : **comme recommandé** (a, b, c comme proposés ; d option 1 : `…_SIMULATION.csv` imposé ; e option 1 : `rejeu --servir` dans T06).

## Q29 — 2026-12-01 — T07a : source « Direct » dans BathyView (§ 6.2, points 1, 4 et 5)

Consigne : `docs/bathyview/taches/T07-source-direct.md`. Aujourd'hui le direct n'est qu'en mémoire, sous la surface
et sans marée, et une nouvelle session efface la précédente (Q15, Q27).

**a) Où vont les sondes** :
  1. **Une source par session dans la base courante**, gardée après la fermeture d'OpenCPN : nom
     « Direct AAAA-MM-JJ hh:mm » (heure UTC du début), classe « Direct », visible dans *Gestion des données* comme
     les autres (masquer, supprimer, priorités). Les sessions précédentes restent sur la carte.
  2. Source temporaire en mémoire seulement (perdue à la fermeture d'OpenCPN).

**b) Marée** (les profondeurs reçues sont sous la surface) :
  1. **Chaque sonde réduite au zéro des cartes par la marée de l'onglet *Marée*, à l'heure de la sonde** (stations
     OpenCPN, FES2022 ou marégraphe, selon le réglage). Si aucune marée n'est disponible (stations d'OpenCPN
     éteintes, pas d'atlas, pas de mesure) : source rangée **« non rattachée, sans marée »** (comme un lac), le nom
     finit par « (sans marée) », et l'onglet *Direct* l'écrit en orange.
  2. Pas de réduction : toutes les sources « Direct » restent sous la surface (écart de la hauteur d'eau avec les
     cartes, plusieurs mètres en Bretagne).
  3. Réduction seulement par un marégraphe (mesure réelle) ; sinon « sans marée ».

**c) Mise en grille** :
  - **toutes les 30 s** et à la fin de la session ; **pas de 5 m** (sondeur à 1–2 Hz à 5 nœuds : une sonde tous les
    1,5–3 m le long de la route) ; moyenne des sondes de chaque case ; **aucune interpolation** pendant le direct
    (cases mesurées seulement ; l'interpolation entre les routes vient à la conversion, Q30) ;
  - sondes **valides** seulement ; case « **Inclure les sondes douteuses** » dans l'onglet *Direct* (décochée) ;
    les rejetées jamais ;
  - réglage « Pas de la grille du direct » : 2, 5 ou 10 m (5 par défaut).

**d) Affichage** : sessions précédentes par leur surface (palette, ombrage, isobathes comme les autres sources) ;
session en cours : ses points par-dessus sa surface, comme aujourd'hui (case « Afficher les sondes du direct ») ;
plus d'effacement à la nouvelle session. Onglet *Direct* : ligne « Source : Direct 2026-12-01 09:12 — 12 345 sondes,
grille il y a 12 s, marée : FES2022 ».

**e) Session simulée** : source rangée aussi (essais avec HydroSim), nom « Direct … SIMULATION », bandeau
« SIMULATION » sur la carte **tant qu'une source simulée est affichée** ; jamais convertie en source normale sans
confirmation (Q30).

**f) Textes** : anglais et russe proposés sur le modèle des textes existants (« Direct » → *Live* / *Прямой приём* ;
« Inclure les sondes douteuses » → *Include doubtful soundings* / *Включать сомнительные промеры* ; « sans marée »
→ *no tide* / *без прилива*…), liste complète relue avec vous avant le commit.

- **Recommandation** : a 1 ; b 1 ; c, d, e, f comme proposés.
- **Réponse** (2026-12-01) : **comme recommandé** (a 1 : source par session dans la base ; b 1 : marée de l'onglet *Marée* à l'heure de chaque sonde, sinon « sans marée » ; c, d, e, f comme proposés).

## Q30 — 2026-12-01 — T07b : fin de session et import d'un journal `.hbj` (§ 6.2, points 1, 4 et 6)

**a) Fin de session** (HydroBridge annonce `session_end`) :
  1. **Pas de fenêtre qui s'ouvre** (en mer, rien ne doit gêner) : la source reste « Direct » ; dans l'onglet
     *Direct* et dans *Gestion des données*, bouton **« Convertir en source normale… »** : ouvre les réglages d'un
     import (interpolation, analyse du levé, résolution, classe, date) et recalcule la source à partir de **toutes**
     les sondes de la session, redemandées à HydroBridge, ou, s'il n'est plus joignable, lues dans un `.hbj` choisi
     (rejeu de T06 compris) ; la source devient une source comme les autres (classe choisie).
  2. Une fenêtre « Session terminée : convertir maintenant ? » à chaque fin de session.
- **Session simulée** : la conversion demande une confirmation (« Données simulées : la source restera marquée
  SIMULATION. Convertir quand même ? »).
- **Supprimer** une source « Direct » : comme toute source (*Gestion des données*, avec confirmation) ; rien
  d'automatique.

**b) Import d'un journal `.hbj`** (session d'une autre machine, rejeu de `hydrobridge rejeu`) : nouveau format dans
*Importer* (« Journal HydroBridge (.hbj) »), mêmes réglages que les autres nuages ; marée à l'heure de chaque sonde
comme Q29 b ; sondes rejetées écartées, douteuses selon la case ; session simulée marquée et confirmée comme en a.

- **Recommandation** : a 1 ; b comme proposé.
- **Réponse** (2026-12-01) : **comme recommandé** (a 1 : bouton « Convertir en source normale… », sans fenêtre en fin de session ; b : import `.hbj`).

## Q31 — 2026-12-01 — T07a : textes et deux compromis visibles (§ 6.2, points 1 et 4)

T07a est écrit et essayé (Windows x86, GCC, Clang : 0 avertissement, tous les essais réussis), **pas encore
commité** : Q29 f demande la relecture des textes avant le commit.

**a) Textes** (FR → EN → RU ; tables `plugins/bathyview/src/core/LangTable.inc`, `LangTableRu.inc`, et `.po` russe) :

| Français | English | Русский |
|---|---|---|
| Inclure les sondes douteuses | Include doubtful soundings | Включать сомнительные промеры |
| Pas de la grille du direct | Live grid step | Шаг сетки прямого приёма |
| Source : %s — %s sondes, %s, marée : %s | Source: %s — %s soundings, %s, tide: %s | Источник: %s — промеров: %s, %s, прилив: %s |
| grille il y a %d s | gridded %d s ago | сетка обновлена %d с назад |
| grille en attente | grid pending | сетка ожидается |
| en attente (marée) | pending | ожидание |
| sans marée | no tide | без прилива |
| ␣— %s sondes en attente de marée | ␣— %s soundings waiting for the tide | ␣— промеров в ожидании прилива: %s |
| Source : aucune base (dossier à choisir dans Gestion des données) | Source: no database (choose its folder in Data management) | Источник: нет базы (выберите её папку в «Управлении данными») |
| Mise en grille :␣ | Gridding:␣ | Построение сетки:␣ |
| station (… Brest) | station | станция |
| marégraphe (… Brest) | tide gauge | мареограф |
| Direct : mise en grille (journal) | Live: gridding | Прямой приём: построение сетки |
| Direct de HydroBridge, session %s ; grille au pas de %d m, sans interpolation ; marée : %s (information de la source) | HydroBridge live data, session %s; %d m grid, no interpolation; tide: %s | Прямой приём HydroBridge, сессия %s; сетка с шагом %d м, без интерполяции; прилив: %s |

Noms de source : « Direct 2026-12-01 09:12 », « … SIMULATION », « … (sans marée) » ; classe « Direct ». Nom et
classe sont écrits **dans la langue d'OpenCPN au moment de la création** (« Live 2026-12-01 09:12 », classe
« Live » en anglais ; « Прямой приём … » en russe) et ne changent plus ensuite. Exemple de ligne :
« Source : Direct 2026-12-01 09:12 — 12 345 sondes, grille il y a 12 s, marée : FES2022 » ; avec une station :
« marée : station Brest » ; avec un marégraphe : « marée : marégraphe » suivi du nom du marégraphe.

**b) Taille réelle de la case.** Les tuiles de la base vont par puissances de 2 : la case est le pixel le plus
proche du pas choisi. À 48° N : **2 m → 1,6 m ; 5 m → 6,4 m ; 10 m → 12,8 m** (à 40° N : 1,8 / 3,7 / 7,3 m : la taille réelle varie avec la latitude).
  1. **Pixel le plus proche du pas** (fait) : à 5 m, 2 à 4 sondes moyennées par case le long de la route.
  2. Pixel jamais plus grand que le pas (5 m → 3,2 m à 48° N) : plus fin, souvent une seule sonde par case.
  3. Afficher le pas réel dans la liste (« 5 m (6,4 m ici) »).

**c) Marée qui tarde.** La référence d'une source est fixée au premier passage. Si la source de marée choisie
existe mais n'a encore rien donné (préparation de FES2022, liste ou mesures du marégraphe en téléchargement), les
sondes attendent ; **au bout de 10 min** sans aucune hauteur, la session est rangée « sans marée ». Les sondes
plus récentes que la dernière mesure d'un marégraphe attendent la suivante ; encore sans marée **1 h après la
fin** de la session, elles sont abandonnées (écrit dans `opencpn.log`).
  1. **10 min et 1 h** (fait).
  2. Autres durées.

- **Recommandation** : a comme écrit ; b 1 ; c 1. Ensuite : commit, CI, puis votre essai dans OpenCPN avec
  HydroSim (une session, marée FES2022 ou station, puis une seconde session).
- **Réponse** (2026-12-01) : **comme recommandé** (a : textes acceptés ; b 1 : pixel le plus proche du pas ; c 1 : 10 min et 1 h).

## Q32 — 2026-12-01 — T07b : conversion en source normale et import `.hbj`, détails visibles (§ 6.2, points 1, 4 et 6)

Suite de Q30 (bouton « Convertir en source normale… », import `.hbj`). Plan technique : consigne
`docs/bathyview/taches/T07-source-direct.md`, « T07b — à faire ».

**a) Où est le bouton, quand il marche.** Onglet *Direct* (sous la ligne « Source : … », agit sur la source de la
dernière session) et *Gestion des données* (une source « Direct » sélectionnée).
  1. **Grisé pendant la session en cours** (bulle : « Possible après la fin de la session ») ; actif pour une
     session terminée, ou d'avant un redémarrage d'OpenCPN ; une seule source à la fois.
  2. Actif aussi pendant la session (conversion de ce qui est déjà reçu).

**b) D'où viennent les sondes.** Automatique : si HydroBridge est connecté et sert encore cette session (c'est sa
dernière session), toute la session lui est redemandée (`fetch` depuis le début, barre d'état « Conversion :
réception de la session (40 %) ») ; sinon, une fenêtre de choix de fichier s'ouvre avec le message « HydroBridge ne
sert plus cette session : choisissez son journal (.hbj) — dossier de la session, ou sortie de « hydrobridge
rejeu ». » Journal d'une autre session : refusé (« Ce journal est celui d'une autre session. »). Session reçue
incomplète (lots perdus) : refusée, même fenêtre de choix.
  1. **Comme écrit.**
  2. Toujours demander le fichier `.hbj`.

**c) Sondes reçues de HydroBridge : gardées ?**
  1. **Gardées** dans la base, `<dossier de la base>/HydroBridge/<nom de la source>.hbj` (36 octets par sonde :
     1 million de sondes ≈ 36 Mo) : la source convertie se modifie ensuite comme tout import (*Modifier…* relit
     le fichier avec d'autres réglages).
  2. Fichier temporaire effacé après la conversion : *Modifier…* ne change plus que classe et date.

**d) Réglages.** La fenêtre d'import (« Importer dans la base de bathymétrie », titre « Convertir en source
normale » pour une conversion) montre seulement : type de données et instrument (défaut **sondeur
monofaisceau**), surface interpolée, méthode, distance max, résolution, bornes de profondeur, classe, date (défaut :
**jour UTC du début de la session**). Cachées (sans objet : WGS84, mètres, marée de l'onglet *Marée*) : lecture,
format, unité, décalage, antenne, coordonnées, référence verticale, hauteurs d'eau. Rejetées toujours écartées ;
douteuses selon la case « Inclure les sondes douteuses » de l'onglet *Direct*. Les `.hbj` s'importent seuls : une
liste mêlant `.hbj` et autres fichiers est refusée (« Importez les journaux HydroBridge (.hbj) à part. »).
  1. **Comme écrit.**
  2. Toutes les sections visibles (sans effet pour un `.hbj`).

**e) Nom et classe de la source obtenue** (conversion comme import `.hbj`).
  1. **« HydroBridge 2026-12-01 09:12 »** (heure UTC du début de la session, suffixes « SIMULATION » et « (sans
     marée) » comme le direct), classe **« HydroBridge »** (nom de produit, non traduit) ; modifiables comme toute
     source.
  2. Nom du fichier (comme les autres imports) et classe devinée du nom.
  3. Nom « Direct … » gardé, classe à choisir.

**f) Après la conversion** (seulement si elle a réussi) : la source « Direct » est **retirée** de la base et la
nouvelle prend **sa place dans les priorités** ; rien n'est retiré en cas d'échec ou d'arrêt.
  1. **Comme écrit.**
  2. Source « Direct » gardée (cachée), à retirer à la main.

**g) Import `.hbj` d'une session qui a déjà sa source « Direct »** dans la base :
  1. **Traité comme une conversion** (f : la source « Direct » est remplacée).
  2. Les deux sources gardées.

**h) Marée.** Comme le direct (Q29 b, Q31 c) : hauteur de l'onglet *Marée* à l'heure de chaque sonde. Si la marée
est en préparation (FES2022, marégraphe) la conversion attend (« Conversion : préparation de la marée ») ; aucune
source de marée pour cette session : question « Pas de marée pour cette session : importer sans marée (source non
rattachée) ? » ; sondes sans hauteur (après la dernière mesure d'un marégraphe) : écartées, nombre écrit à la fin
(« 1 234 sondes sans marée écartées »).
  1. **Comme écrit.**
  2. Une seule sonde sans marée ⇒ toute la source « sans marée ».

**Textes** (FR / EN / RU) :

| Français | English | Русский |
|---|---|---|
| Convertir en source normale… | Convert to a normal source… | Преобразовать в обычный источник… |
| Convertir en source normale | Convert to a normal source | Преобразование в обычный источник |
| Possible après la fin de la session | Available once the session has ended | Доступно после окончания сессии |
| Journal HydroBridge (*.hbj) | HydroBridge log (*.hbj) | Журнал HydroBridge (*.hbj) |
| Conversion : réception de la session (%d %%) | Conversion: receiving the session (%d %%) | Преобразование: получение сессии (%d %%) |
| Conversion : préparation de la marée | Conversion: preparing the tide | Преобразование: подготовка прилива |
| HydroBridge ne sert plus cette session : choisissez son journal (.hbj) — dossier de la session, ou sortie de « hydrobridge rejeu ». | HydroBridge no longer serves this session: choose its log (.hbj) — session folder, or output of “hydrobridge replay”. | HydroBridge больше не передаёт эту сессию: выберите её журнал (.hbj) — папка сессии или результат «hydrobridge replay». |
| Ce journal est celui d'une autre session. | This log belongs to another session. | Этот журнал относится к другой сессии. |
| Session incomplète reçue de HydroBridge (%s sondes sur %s). | Incomplete session received from HydroBridge (%s of %s soundings). | Получена неполная сессия от HydroBridge (%s из %s промеров). |
| Données simulées : la source restera marquée SIMULATION. Convertir quand même ? | Simulated data: the source will stay marked SIMULATION. Convert anyway? | Смоделированные данные: источник останется с пометкой SIMULATION. Всё равно преобразовать? |
| Données simulées : la source sera marquée SIMULATION. Importer quand même ? | Simulated data: the source will be marked SIMULATION. Import anyway? | Смоделированные данные: источник будет помечен SIMULATION. Всё равно импортировать? |
| Importez les journaux HydroBridge (.hbj) à part. | Import HydroBridge logs (.hbj) separately. | Импортируйте журналы HydroBridge (.hbj) отдельно. |
| Pas de marée pour cette session : importer sans marée (source non rattachée) ? | No tide for this session: import without tide (unreferenced source)? | Нет прилива для этой сессии: импортировать без прилива (источник без привязки)? |
| %s sondes sans marée écartées | %s soundings without tide left out | Исключено промеров без прилива: %s |
| Session HydroBridge %s ; %s sondes (%s) ; marée : %s | HydroBridge session %s; %s soundings (%s); tide: %s | Сессия HydroBridge %s; промеров: %s (%s); прилив: %s |
| valides seulement / douteuses comprises | valid only / doubtful included | только достоверные / включая сомнительные |

(dernière ligne : information de la source, comme « Direct de HydroBridge… » aujourd'hui.)

- **Recommandation** : a 1 ; b 1 ; c 1 ; d 1 ; e 1 ; f 1 ; g 1 ; h 1 ; textes comme écrits.
- **Réponse** (2026-12-01) : **comme recommandé** (a 1 à h 1, textes acceptés). Après le code : ligne d'état « Convertir en source normale — réception de la session 40 % » et bouton « Convertir » de la fenêtre acceptés aussi.

## Q33 — 2026-12-01 — T07b : raison du bouton « Convertir en source normale… » grisé (§ 6.2, point 1)

Essai de l'auteur : la bulle « Possible après la fin de la session » ne s'affiche pas (Windows ne montre pas la
bulle d'un bouton désactivé).
  1. **Texte gris à droite du bouton**, seulement pendant la session (onglet *Direct* et *Gestion des données*).
  2. Bouton toujours actif ; un clic pendant la session ouvre un message.
  3. Rien de plus.
- **Recommandation** : 1.
- **Réponse** (2026-12-01) : **1** (texte à côté).

## Q34 — 2026-12-02 — T08 : corrections navire (§ 6.2, points 1, 2 et 4)

Consigne : `docs/hydrobridge/taches/T08-corrections-navire.md`. Ce que l'utilisateur règle, ce qu'il voit, et le
matériel pris en charge. Repère et signes du contrat C2 § 1 : x avant, y tribord, z vers le bas ; roulis positif
tribord vers le bas, tangage positif étrave vers le haut, pilonnement positif vers le haut.

**Capteur réel visé** (point 2) : **SBG Ellipse-D (Marine)**, centrale inertielle à GNSS double antenne, en NMEA
0183 sur une seule sortie : `GPGGA`, `GPRMC`, `GPZDA`, `GPVTG` (1 Hz), `GPHDT`, `GPROT`, `$PASHR` (10 Hz). Ni
`THS` ni `XDR`. Signes documentés par SBG (sbgECom 5.8). Le HS75 réel n'a pas de sortie NMEA 0183 ni de
pilonnement (manuel 988-12722-001) : il viendra avec la tâche NMEA 2000, sans pilonnement. Aucun matériel n'est
exigé : chaque correction est facultative.

**a) Ce que l'utilisateur mesure sur son bateau**
  1. **Position de chaque transducteur par rapport au point dont le GNSS donne la position** (l'antenne, ou le
     point de montage de la centrale pour l'Ellipse-D), avant, tribord, vertical vers le bas, en m ; plus
     l'**immersion** du transducteur (réglage actuel, inchangé). Une seule mesure par sondeur ; la rotation due à
     l'assiette se fait autour de ce point, et le pilonnement est celui de ce point. Exemple du set d'essai :
     sonde 1,0 m en avant, 0,3 m à tribord, 3,8 m sous la centrale, immersion 0,6 m.
  2. Point de référence libre, plus la position du GNSS et celle de chaque transducteur (usage hydrographique,
     format des sets HydroSim). Plus de saisies, sans gain avec un seul GNSS.
- Décalages nuls par défaut (comportement d'aujourd'hui). La composante verticale ne sert qu'aux effets de
  l'assiette ; l'immersion reste la valeur qui fixe la profondeur sous la surface.

**b) Clés de `hydrobridge.json`** (enregistrées dans le brut, `registry.json`) :
```
"connections": [{"name": "nmea", …, "pashr": "sbg"}],                  voir e
"sounders": [{"key": "nmea/SD", "transducer_depth_m": 0.6, "offset_m": [1.0, 0.3, 3.8]}],
"attitude": {"heading": "auto", "attitude": "auto", "heave": "auto"}    auto | none
```
`offset_m` : avant, tribord, bas (m), chacun entre −50 et 50, facultatif ([0, 0, 0]). `auto` : première source
vue (comme le GNSS) ; `none` : pas de correction même si la source existe (pour comparer).

**c) Cap** — ordre : `HDT` / `THS` (vrai), puis cap de `$PASHR`, puis `HDG` avec déclinaison, puis **route fond**
(`RMC` / `VTG`).
  1. Route fond si la vitesse dépasse **0,5 m/s (1 nœud)** ; en dessous, dernier cap connu gardé **30 s** ; sinon
     décalage horizontal **non appliqué** et état de la sonde inchangé (l'erreur reste de l'ordre du décalage,
     1 à 2 m, en dessous de la précision d'un GNSS de plaisance).
  2. Comme 1, mais la sonde passe « douteux » quand le décalage n'est pas appliqué et dépasse 2 m.
  3. Pas de route fond : cap d'un compas ou d'une centrale seulement.

**d) Roulis, tangage, pilonnement** — `$PASHR`, sinon `XDR` (`PTCH` / `PITCH`, `ROLL`) pour roulis et tangage,
interpolés au temps de la sonde.
  1. Grandeur absente (pas de capteur, ou capteur muet depuis plus de **1 s**) : correction correspondante non
     appliquée, état inchangé.
  2. Sonde « douteux » si un capteur a été vu puis s'est tu.

**e) Variante de `$PASHR`** — la phrase n'est pas normalisée. Le **sens du pilonnement** change selon le
fabricant : positif vers le bas chez SBG (« Heave, in meters, positive down »), vers le haut chez NovAtel /
Trimble et dans la sortie WASSP de SBG. Roulis et tangage : signes du contrat chez SBG (« positive port side
up », « positive bow up ») ; non documentés chez NovAtel et Trimble (pris comme le contrat, **à confirmer** sur un
appareil réel, contrat C2 § 8 point 6). Réglage **par connexion**, clé `pashr` :
`novatel` (NovAtel / Trimble, pilonnement vers le haut), `sbg` (SBG Ellipse, vers le bas), `sbg_wassp` (SBG,
sortie WASSP, vers le haut).
  1. **Sans réglage** : cap, roulis et tangage de `$PASHR` utilisés ; **pilonnement ignoré** ; l'état affiche
     « Pilonnement : variante de $PASHR à choisir ». Une erreur de signe doublerait l'effet de la houle au lieu de
     l'annuler.
  2. Sans réglage : `novatel` par défaut.
- Phrases d'attitude prises en charge par T08 : `HDT`, `THS`, `HDG`, `XDR`, `$PASHR`. Les autres phrases
  propriétaires (`$PSXN`…) attendent une capture d'un appareil réel.

**f) Page web**
Section *Connexions*, éditeur d'une connexion, une ligne de plus :
```
 Variante de $PASHR   [ — non réglée —                               v]
                        NovAtel / Trimble (pilonnement vers le haut)
                        SBG Ellipse (pilonnement vers le bas)
                        SBG, sortie WASSP (pilonnement vers le haut)
```
Section *Sondeurs*, une ligne par sondeur :
```
Sondeurs — position du transducteur par rapport au point de position GNSS (antenne ou centrale)
 Connexion/émetteur   Immersion (m)   Avant (m)   Tribord (m)   Dessous (m)
 [nmea/SD        ]    [0.6  ]         [1.0  ]     [0.3  ]       [3.8  ]      [Supprimer]
 [+ Ajouter]
Cap et assiette
 Cap          (•) automatique  ( ) ne pas corriger
 Assiette     (•) automatique  ( ) ne pas corriger
 Pilonnement  (•) automatique  ( ) ne pas corriger
```
Dans l'état (page d'accueil), sous la ligne du GNSS :
```
Cap : HDT (nmea, 10 Hz) — Assiette : $PASHR SBG (nmea, 10 Hz) — Pilonnement : $PASHR SBG (nmea, 10 Hz)
```
(« aucun », « route fond », « HDG (magnétique corrigé) », « variante de $PASHR à choisir » selon le cas ; textes
anglais : *Heading*, *Attitude*, *Heave*, *none*, *course over ground*, *$PASHR variant*, *not set*, *heave up*,
*heave down*, *Forward*, *Starboard*, *Below*, *Do not correct*.) L'état passe par un ajout compatible au message
`status` (`nav`), ignoré par BathyView.
  1. Comme montré.
  2. Sans la section *Cap et assiette* (seulement dans `hydrobridge.json`).

**g) Hypothèse d'empreinte** (contrat C2 § 8 point 8, compromis visible sur la profondeur et la position) :
  1. **Empreinte à la verticale du transducteur**, profondeur = portée mesurée. Un sondeur à faisceau large donne
     la portée **minimale** dans son cône : juste tant que l'inclinaison reste sous le demi-angle du faisceau
     (~5° pour un DST810 à 11°).
  2. Empreinte sur l'axe incliné du faisceau, profondeur = portée × cos(inclinaison) : juste pour un faisceau
     étroit, fausse de quelques cm à quelques dm sur fond plat avec un faisceau large.
- Remarque sur les essais : la vérité de HydroSim donne l'empreinte de **l'axe** incliné (et le fond à cet
  endroit). Avec l'option 1, la comparaison à la vérité montrera donc un écart horizontal d'environ
  profondeur × tan(inclinaison) (0,5 m à 10 m de fond pour 3° de roulis), qui vient de l'hypothèse et non d'une
  erreur ; les seuils des essais l'écrivent.

- **Recommandation** : a 1 ; b comme proposé ; c 1 ; d 1 ; e 1 (clé `pashr`, valeurs `novatel` / `sbg` /
  `sbg_wassp`) ; f 1 ; g 1 ; textes comme écrits ; T08 en une session (repli T08a / T08b de la consigne).
- **Réponse** (2026-12-02) : **comme recommandé**, avec une précision sur e : **toutes les données sont toujours
  enregistrées**, même sans réglage de la variante (le brut garde chaque phrase `$PASHR` telle que reçue) ; sans
  variante, le pilonnement est seulement écarté des sondes envoyées à la base, et reste accessible au traitement
  pour chercher à déterminer le réglage (sens du pilonnement) après coup.

## Q35 — 2026-12-02 — T08 : variante de `$PASHR` choisie après coup, place de la ligne d'état (§ 6.2, points 1 et 4)

T08 est fait comme Q34 (recommandations, précision sur e). Deux points visibles restent à valider.

**a) Retrouver le sens du pilonnement après coup** (précision de Q34 e : données « accessibles pour le traitement
afin de voir s'il est possible de déterminer les réglages »). Aujourd'hui, toutes les `$PASHR` sont dans le brut
et `rejeu` applique les réglages enregistrés (sans variante : pilonnement écarté, et `rejeu` le signale). Pour
essayer une variante sur une session déjà enregistrée :
  1. **Option de `rejeu`** : `hydrobridge rejeu <session> --pashr <connexion>=<variante>` (anglais
     `--pashr <connection>=<variant>`), qui remplace la variante enregistrée pour ce rejeu seulement ; le journal
     rejoué la porte dans sa recette. Comparer deux rejeux (`info`, ou BathyView) montre lequel annule la houle.
     Un essai automatique (corrélation du pilonnement avec la profondeur mesurée) viendra avec le post-traitement.
  2. Rien maintenant : la variante se règle dans `hydrobridge.json` avant la sortie ; le choix après coup attend le
     post-traitement (projet `.hbp`).
- **Recommandation** : 1, dans une petite tâche à part (une option, ses textes français et anglais, un essai sur la
  capture T08 : variante `sbg` = direct, variante `novatel` = pilonnement de signe opposé).

**b) Ligne « Cap : … — Assiette : … — Pilonnement : … » de la page web.** La maquette de Q34 f la plaçait « sous
la ligne du GNSS », que la page n'a pas : elle est dans la carte *Direct*, sous la ligne de l'état du direct,
avec les mêmes textes (ex. « Cap : HDT (gnss, 10 Hz) — Assiette : $PASHR SBG (gnss, 10 Hz) — Pilonnement :
$PASHR SBG (gnss, 10 Hz) »).
  1. **Garder cette place.**
  2. Une carte à part *Navigation* (GNSS, cap, assiette, pilonnement) quand la page montrera le GNSS.
- **Recommandation** : 1 maintenant ; 2 quand l'état GNSS entrera dans la page.
- **Réponse** (2026-12-02) : **comme recommandé** — a 1 (option `rejeu --pashr <connexion>=<variante>`, dans une
  petite tâche à part, après T08) ; b 1 (ligne gardée dans la carte *Direct* ; carte *Navigation* quand l'état GNSS
  entrera dans la page).

## Q36 — 2026-12-02 — T09 : NMEA 2000 par passerelle (§ 6.2, points 1, 2 et 4)

Consigne : `docs/hydrobridge/taches/T09-nmea2000.md`. HydroBridge **écoute** la dorsale par une passerelle ; il
n'y émet jamais rien.

**a) Passerelles prises en charge** (matériel, point 2) :
  1. **Yacht Devices RAW** (YDWG-02 Wi-Fi, YDEN-02 Ethernet, YDNU-02 USB : UDP 1457 ou TCP), **Actisense N2K
     ASCII** (W2K-1 : TCP 60002), **Actisense NGT-1** binaire (USB, série 115 200 bauds) ; essayées avec HydroSim,
     qui les produit toutes les trois (et validées dans OpenCPN côté HydroSim).
  2. Les mêmes plus **SocketCAN** (Raspberry Pi + carte CAN, ex. PiCAN-M) : Linux seulement, et ni HydroSim ni la
     CI ne savent le produire ; il faudrait une carte pour l'essayer.
- Aucune passerelle n'est exigée : NMEA 0183 reste suffisant.

**b) Réglage d'une connexion** — clé `format` de `hydrobridge.json`, liste déroulante *Format* dans l'éditeur de
connexion de la page :
```
"connections": [{"name": "n2k", "kind": "udp", "port": 1457, "format": "yd_raw"}]
 Format   [ NMEA 0183                          v]
            NMEA 2000 — Yacht Devices RAW
            NMEA 2000 — Actisense ASCII
            NMEA 2000 — Actisense NGT-1 (binaire)
```
`nmea0183` par défaut (configurations existantes inchangées). Port proposé quand on choisit le format : 1457
(YD RAW, UDP), 60002 (Actisense ASCII, TCP) ; NGT-1 : série 115 200 bauds. La variante de `$PASHR` reste
seulement pour NMEA 0183.
  1. Comme montré.
  2. Format deviné à la réception (pas de réglage) : risque d'erreur sur les premiers octets, et un port série
     NGT-1 a de toute façon un débit différent.

**c) Qui est « un sondeur »** — en NMEA 2000, chaque appareil a une **adresse source** (0 à 251) ; elle peut
changer si un appareil est ajouté (Address Claim), son NAME (60928) ne change pas.
  1. **Sondeur = connexion × adresse** : clé `n2k/35` pour l'immersion et le décalage, comme `nmea/SD` en 0183 ;
     l'état et `info` affichent le modèle (126996, ex. « Airmar DST810 ») à côté de l'adresse. Si l'adresse change,
     la page le signale (« appareil Airmar DST810 passé de 35 à 36 : réglages à reporter »).
  2. Sondeur = NAME (identifiant de 64 bits) : stable, mais clé illisible dans le fichier ; la page devrait
     afficher le modèle à la place.
- Un même transducteur reçu à la fois en 0183 et en N2K (DST810) : **deux sondeurs** (deux flux, comme
  aujourd'hui deux connexions), sauf si l'utilisateur n'en garde qu'un. La recette prend 128267 avant `DPT` /
  `DBT` pour un même sondeur (conception § 13 B.9) ; le lien entre une adresse N2K et un émetteur 0183 n'est pas
  devinable.
  - c1. Deux sondeurs, chacun son flux (la carte de BathyView montre les deux) ;
  - c2. Réglage facultatif « même transducteur que » : la recette ne garde que le chemin N2K (5 Hz, latence
    plus faible) et le 0183 reste dans le brut.

**d) Renvoi vers OpenCPN** — aujourd'hui les phrases 0183 reçues sont renvoyées en UDP vers OpenCPN (10111).
  1. **Pas de renvoi des connexions N2K** : OpenCPN se connecte lui-même à la passerelle (les YDWG / W2K
     acceptent plusieurs clients) ; une ligne de la page le rappelle.
  2. Renvoi des lignes YD RAW / Actisense ASCII telles que reçues vers un **second port** (OpenCPN : connexion
     réseau NMEA 2000 sur ce port) ; NGT-1 (série, un seul client) : seul moyen pour OpenCPN de le lire en même
     temps.

**e) État visible** : sources de la recette nommées par leur PGN (« Cap : PGN 127250 (n2k, Simrad HS75, 10 Hz) —
Assiette : PGN 127257 (n2k, 1 Hz) — Pilonnement : aucun ») ; liste des appareils vus sur la dorsale (adresse,
modèle, PGN reçus) dans la carte de la connexion.

- **Recommandation** : a 1 (SocketCAN avec une carte, plus tard) ; b 1 ; c 1 et c1 maintenant (c2 quand un
  utilisateur a les deux chemins) ; d 1 pour YD RAW / Actisense ASCII, 2 seulement si tu utilises un NGT-1 ;
  e comme montré ; T09 en une session avec le repli T09a / T09b.
- **Réponse** (2026-12-02) : **comme recommandé** — a 1 ; b 1 ; c 1 et c1 ; d 1 (pas de renvoi des connexions
  N2K) ; e comme montré ; T09 dans une nouvelle session Claude Code.

## Q37 — 2026-12-03 — T10 : modèle d'horloge et latences (§ 6.2, points 1 et 4)

Consigne : `docs/hydrobridge/taches/T10-horloge-latences.md`. Aujourd'hui une sonde est datée à l'heure du PC à sa
réception et placée à la position de cet instant. Un sondeur émet pourtant sa mesure après l'avoir faite
(DST810 : 0,2 s ⇒ environ 0,6 m le long de la route à 3 m/s), et l'horloge du PC peut être fausse à bord.

**a) Heure des sondes** (compromis visible) :
  1. **Heure GNSS** : modèle d'horloge ajusté sur les repères GNSS déjà enregistrés (ZDA, RMC, PGN 126992 /
     129029) ; les positions sont placées à l'heure de leur fix. Sans GNSS daté : heure du PC, et la page le dit.
     Si le PC s'écarte de plus de 2 s, la page l'affiche (« horloge de l'ordinateur : +2,1 s, heure GNSS
     utilisée »).
  2. Heure du PC, comme aujourd'hui (latences seules corrigées) : simple, mais marée fausse si le PC dérive.

**b) Latence des sondeurs** (réglage) :
  1. **Réglage par sondeur** `latency_s` (0 par défaut, 0 à 5 s), colonne « Latence (s) » du tableau des
     sondeurs. Quand un même transducteur arrive par deux chemins (DST810 en 0183 et en N2K), la page **affiche**
     l'écart mesuré entre eux (« Sondeur 35 (N2K) en avance de 0,15 s sur nmea/SD »), sans l'appliquer.
  2. Valeurs par défaut par modèle d'appareil (table interne) : aucune source publiée fiable pour les sondeurs
     de plaisance ; risque de fausse précision.
  3. Latence estimée et appliquée automatiquement : impossible sans référence pour un sondeur seul.

**c) Latence des instruments de navigation sans heure** (cap `HDT` / 127250, assiette `XDR` / 127257,
pilonnement 127252 ; `$PASHR`, GGA, RMC, 129029 portent leur heure et n'en ont pas besoin) :
  1. **Réglage par connexion** `latency_s` (0 par défaut), champ « Latence (s) » de l'éditeur de connexion ; sur
     une connexion NMEA 2000 il vaut pour tous ses appareils sauf les sondeurs (réglés au point b).
  2. Rien en 0.4 (cap et assiette varient lentement ; la latence du cap compte surtout en virage).

**d) Direct et rejeu** (compromis visible) :
  1. **Même modèle causal** (repères passés seulement) dans les deux : le rejeu redonne exactement le direct,
     comme aujourd'hui. Un modèle lissé sur toute la session viendra avec le module de post-traitement.
  2. Rejeu non causal (meilleur en début de session et autour d'un saut d'horloge) : le rejeu diffère alors du
     direct.

**e) Ce que montre la page** (carte *Direct*, sous la ligne Cap / Assiette / Pilonnement) :
```
Horloge : GNSS (n2k, PGN 126992) — ordinateur +2,1 s — saut de −2,0 s à 10:03:20
Latences : Sondeur 35 0,20 s · nmea/SD 0,20 s · n2k (navigation) 0,05 s
```
Sans GNSS daté : « Horloge : ordinateur (aucune heure GNSS reçue) » en couleur d'alerte. `info` montre les mêmes
informations pour une session enregistrée.

- **Recommandation** : a 1 ; b 1 ; c 1 ; d 1 ; e comme montré ; T10 en une session après cette réponse, avec le
  repli T10a (horloge, recette 0.4, latences dans `hydrobridge.json`) / T10b (page, mesure relative).
- **Réponse** (2026-12-03) : **comme recommandé** — a 1 (heure GNSS) ; b 1 (réglage par sondeur, écart entre
  deux chemins affiché seulement) ; c 1 (réglage par connexion) ; d 1 (même modèle causal, rejeu = direct) ;
  e comme montré ; T10 dans une nouvelle session Claude Code, repli T10a / T10b.

## Q38 — 2026-12-03 — T10 : assiette à 1 Hz, latence essayée au rejeu (§ 6.2, points 1 et 4)

Constat de T10a (essai HydroSim T10, données simulées) : le HS75 envoie son assiette (PGN 127257) à **1 Hz** (cadence
du manuel). La recette n'interpole cap, assiette et pilonnement qu'entre deux mesures espacées d'**au plus 1 s**
(Q34 d). Avec la moindre gigue de latence, deux mesures à 1 Hz sont espacées de 1,005 s une fois sur deux : le
**roulis n'est alors pas corrigé** (0,15 m d'écart en travers en moyenne quadratique pour un roulis de 3° et un bras
de levier de 3,8 m, au lieu de 0,03 m). L'essai T10 a contourné le problème en passant 127257 à 10 Hz ; un vrai HS75
l'aurait. Le roulis varie en quelques secondes (période 6 à 8 s) : à 1 Hz, l'interpolation reste grossière mais
vaut mieux que rien.

**a) Écart maximal entre deux mesures interpolées** (compromis visible) :
  1. **Selon la cadence de la source** : écart permis = 1,5 × l'intervalle habituel de la source (médiane des
     10 dernières secondes), au moins 1 s, au plus 3 s. Une source à 10 Hz garde la règle d'aujourd'hui (1 s) ; une
     source à 1 Hz est interpolée jusqu'à 1,5 s. La sonde attend la mesure suivante au plus autant. Les sondes des
     recettes 0.2 à 0.4 en 10 Hz ne changent pas ; recette 0.5.
  2. Garder 1 s et **signaler** sur la page « assiette à 1 Hz : roulis non corrigé une fois sur deux » : simple, mais
     la correction reste perdue avec un HS75.
  3. Réglage `attitude.max_gap_s` dans `hydrobridge.json` (1 s par défaut) : laissé à l'utilisateur, qui ne
     connaît généralement pas la cadence de son appareil.

**b) `rejeu --latence`** (point 5 de la consigne T10, non tranché par Q37) : essayer après coup une latence de
sondeur ou de connexion sans changer le brut, comme `--pashr` (Q35 a) :
  1. **`hydrobridge rejeu <session> --latence <clé>=<s>`**, répétable ; clé = celle d'un sondeur (`n2k/35`,
     `nmea/SD`) ou une connexion (`n2k`) ; 0 à 5 s ; remplace la latence enregistrée pour ce rejeu seulement ; le
     journal rejoué porte la latence dans sa recette ; `info` montre toujours celle du brut. Utile pour régler une
     latence à partir de l'écart mesuré entre deux chemins (T10b).
  2. Pas d'option : changer la latence dans `hydrobridge.json` vaut seulement pour les sessions suivantes.

- **Recommandation** : a 1 (recette 0.5, dans T10b) ; b 1 (dans T10b).
- **Réponse** (2026-12-03) : **comme recommandé** — a 1 (écart selon la cadence de la source, recette 0.5) ; b 1
  (`rejeu --latence <clé>=<s>`) ; les deux dans T10b.

## Q39 — 2026-12-04 — T11 : qualité GNSS et estime (§ 6.2, points 1 et 4)

Consigne : `docs/hydrobridge/taches/T11-qualite-gnss-estime.md`. Aujourd'hui seule l'estime **annoncée par le
récepteur** (code `fix` 6) est traitée : sondes « douteuses » 10 s, puis « rejetées ». Un GNSS **muet** (coupé, fix
perdu sans estime) laisse les sondes sur la dernière position 3 s, puis les écarte ; le premier récepteur vu est
gardé même si un autre est meilleur ; une position fausse annoncée valide passe ; aucune incertitude n'est calculée.

**a) GNSS muet ou sans fix** (compromis visible) :
  1. **Estime de HydroBridge** : position prolongée depuis la dernière position valide avec la route et la vitesse
     fond (cap et vitesse surface s'ils sont reçus), seulement si cette position a moins de 3 s au début de la
     coupure ; sondes marquées **estime**, même règle que l'estime du récepteur (douteuses puis rejetées, point b) ;
     bandeau « GNSS À L'ESTIME » de BathyView allumé. Une coupure de 6 s ne perd plus de sondes.
  2. Comme aujourd'hui : dernière position 3 s (« douteux »), puis sondes écartées.

**b) Règle de l'estime** (contrat C2 § 8 point 9, encore « proposé ») :
  1. **Douteux pendant 10 s, puis rejeté** ; `thu` croît de 5 % de la distance parcourue depuis le début de
     l'estime (`k` = 0,05) ; `dr_max_s` et `k` dans `hydrobridge.json` seulement (pas sur la page), enregistrés
     dans le brut ; `rejeu` les relit.
  2. Même règle, réglages aussi sur la page (section *Cap et assiette* renommée *Navigation*).
  3. Rejet immédiat de toute sonde à l'estime.

**c) Plusieurs récepteurs** (compromis visible) :
  1. **Le meilleur fix** : RTK fixe > RTK flottant > précis > DGNSS > autonome ; on change de récepteur quand un
     autre est meilleur depuis 5 s, ou tout de suite si le récepteur suivi passe à l'estime, perd son fix ou se
     tait ; changement noté (page, `info`) ; l'estime de HydroBridge (a 1) ne sert que si aucun récepteur n'a de fix.
  2. Ordre de préférence réglé par l'utilisateur (liste des connexions) ; le suivant seulement si le premier se
     tait ou perd son fix.
  3. Comme aujourd'hui : le premier vu, remplacé seulement s'il se tait.

**d) Contrôles des positions annoncées valides** (compromis visible) :
  1. **Saut** : position à plus de max(10 m, 3 × précision du fix) de celle attendue par la vitesse fond ⇒ écartée
     et comptée (au bout de 3 positions concordantes, la nouvelle trace est acceptée : vrai saut de récepteur) ;
     **position figée** (même position 3 fois de suite, vitesse fond > 0,5 m/s) ⇒ traitée comme muette (a) ;
     **HDOP > 5 ou moins de 4 satellites** ⇒ sonde au moins « douteuse ».
  2. Saut et position figée seulement (pas de seuil HDOP / satellites : les récepteurs de plaisance les annoncent
     mal, ex. 0 satellite en NMEA 2000).
  3. Aucun contrôle (la position annoncée valide est crue).

**e) Incertitudes des sondes** (format et compromis visible) :
  1. **`thu` seulement** (horizontale, 95 %, S-44) : précision selon le code `fix` — autonome 5 m, DGNSS 2 m, précis
     1 m, RTK fixe 0,05 m, RTK flottant 0,5 m — multipliée par le HDOP s'il dépasse 1 (autonome, DGNSS, précis),
     plus l'estime (b) et le bras de levier × 1° de cap ; ajoutée au `.hbj` (les anciens restent lisibles) et aux
     messages vers BathyView (qui la garde sans changer son affichage pour l'instant). `tvu` plus tard (célérité,
     pilonnement, données du sondeur : post-traitement).
  2. `thu` et **`tvu`** a priori : `tvu` = √(0,10² + (0,01 × profondeur)²) m (résolution 0,1 m, célérité inconnue
     1 %), + 0,2 m sans pilonnement : chiffre plausible mais deviné pour un sondeur de plaisance (même risque de
     fausse précision que les latences par modèle, Q37 b 2).
  3. Aucune incertitude (état valide / douteux / rejeté seulement).

**f) Ce que montre la page** (carte *Direct*, sous la ligne Horloge) :
```
GNSS : HS75 (n2k, PGN 129029) — RTK fixe, 18 satellites, HDOP 0,7 — 2 récepteurs
GNSS : HS75 (n2k) — à l'estime du récepteur depuis 12 s (sondes rejetées après 10 s)
GNSS : aucun fix depuis 4 s — estime de HydroBridge (route 87°, 3,1 m/s)
Positions écartées : 2 sauts, 1 position figée
```
Lignes d'estime en couleur d'alerte ; « Positions écartées » seulement s'il y en a. `info` et `rejeu` : temps passé
par code `fix`, périodes d'estime (récepteur, HydroBridge), positions écartées, changements de récepteur.

- **Recommandation** : a 1 ; b 1 ; c 1 ; d 1 ; e 1 ; f comme montré ; T11 en une session après cette réponse, avec le
  repli T11a (estime, choix du récepteur, contrôles, recette 0.6) / T11b (`thu` et format, page, état, `info`).
- **Réponse** (2026-12-04) : **comme recommandé** — a 1 (estime de HydroBridge) ; b 1 (douteux 10 s puis rejeté,
  `k` = 0,05, réglages dans `hydrobridge.json` seulement) ; c 1 (meilleur fix) ; d 1 (saut, position figée, HDOP
  > 5 ou moins de 4 satellites) ; e 1 (`thu` seulement, `tvu` plus tard) ; f comme montré ; T11 en une session,
  repli T11a / T11b.

## Q40 — 2026-12-04 — T11b : `thu` du RTK fixe trop optimiste, colonne `thu` du CSV (§ 6.2, points 4 et 1)

T11b applique la règle de Q39 e telle quelle (recette 0.7 : précision du fix, `k` × distance à l'estime, bras de
levier × 1°). La consigne demande au plus 5 % de sondes dont l'erreur horizontale dépasse `thu`, par période. Mesuré
sur l'essai HydroSim T11 (1 605 sondes comparées à la vérité) :

| Période | Sondes | Erreur au-delà de `thu` |
|---|---|---|
| RTK fixe (HS75) | 1 110 | **34,1 %** (erreur médiane 0,053 m, 95e centile 0,127 m ; `thu` ≈ 0,068 m) |
| RTK flottant | 68 | 0 % |
| Garmin autonome | 252 | 0 % |
| estime du Garmin | 76 | 0 % |
| estime de HydroBridge | 97 | **7,2 %** (au début de l'estime : erreur de la position RTK fixe de départ) |

Cause : 0,05 m est la précision du récepteur seul ; HydroSim simule le HS75 à σ 0,03 m par axe (≈ 0,073 m à 95 %
en horizontal), et la sonde ajoute l'erreur de son instant (latence résiduelle, modèle d'horloge) multipliée par la
vitesse (3 m/s) et l'erreur d'assiette sur le bras de levier. L'essai contrôle déjà les 5 % pour les trois périodes
conformes ; RTK fixe et estime de HydroBridge sont seulement mesurés en attendant cette réponse.

**a) `thu` du RTK fixe** (compromis visible : chiffre affiché plus tard par BathyView) — variantes mesurées (RTK
fixe / estime de HydroBridge) :
  1. **RTK fixe 0,10 m + vitesse × 0,02 s** (terme d'erreur de temps de la sonde, pour tous les codes) : 1,1 % / 0 %.
     `thu` d'une sonde RTK fixe à 3 m/s ≈ 0,17 m.
  2. RTK fixe 0,15 m, rien d'autre : 1,4 % / 2,1 %. Plus simple, mais trop pessimiste à l'arrêt.
  3. RTK fixe 0,10 m, rien d'autre : 6,2 % / 5,2 % (encore au-delà des 5 %).
  4. Garder 0,05 m (Q39 e) et accepter que le critère de 5 % ne vaille pas pour le RTK fixe.

**b) Export CSV** (`hydrobridge export`, colonnes validées en Q28) : ajouter `thu_m` ?
  1. **Oui, en dernière colonne** (vide = inconnue) : l'import « format personnalisé » de BathyView reste valable
     (mêmes numéros de colonnes X, Y, Z, date).
  2. Non, CSV inchangé.

- **Recommandation** : a 1 (recette 0.8, mêmes positions et états) ; b 1.
- **Réponse** (2026-12-04) : **comme recommandé** — a 1 (recette 0.8 : RTK fixe 0,10 m, plus vitesse × 0,02 s) ;
  b 1 (colonne `thu_m` en dernière position du CSV).

## Q41 — 2026-12-04 — `tvu` : incertitude verticale des sondes (§ 6.2, points 1 et 4)

Aujourd'hui `tvu` n'est jamais calculée : sa place existe déjà dans le `.hbj` (octet 28, bit 0), dans le message
`soundings` (colonne facultative) et dans l'export CSV (`tvu_m`, vide). Aucun changement de format n'est nécessaire.
`zref = surface` : la marée n'en fait pas partie (BathyView réduit au zéro, contrat C2 § 3).

**Mesure sur l'essai HydroSim T11** (DST810 en NMEA 2000 et en NMEA 0183, fond de 12 à 18 m, houle 0,25 m,
pilonnement du HS75 appliqué ; 1 605 sondes comparées à la profondeur vraie de leur ping) : erreur verticale
médiane 0,09 m, 95e centile 0,27 m, au plus 0,71 m. Elle a un biais de −0,08 m, qui ne vient pas d'une erreur de
HydroBridge : −0,04 m vient du sondeur lui-même (portée la plus courte dans son faisceau de 11° sur un fond en
pente : la vérité de HydroSim le montre déjà) et −0,03 m de l'immersion (0,633 m simulée en moyenne, 0,6 m réglée).
La vérité de HydroSim suffit à l'essai : **HydroSim n'a pas besoin d'être modifié**.

Repère : la S-44 (ordre 1a) admet `√(0,5² + (0,013 × profondeur)²)`, soit 0,54 m à 15 m.

**a) Règle et valeurs par défaut** (compromis visible : chiffre affiché plus tard par BathyView). `tvu` = 1,96 ×
√(sondeur² + immersion² + pilonnement²), chaque terme en écart-type :
- sondeur : `a` + `b` × profondeur, combinés en racine de la somme des carrés ;
- immersion du transducteur (réglée à la main, varie avec la charge et l'assiette) ;
- pilonnement : précision du capteur quand il est appliqué (cas « pas appliqué » : point c).

Jeux mesurés sur T11 (part des sondes dont l'erreur dépasse `tvu`, au plus 5 % demandé comme pour `thu`) :

| Sondeur `a` + `b` | Immersion | Pilonnement | `tvu` à 15 m | Au-delà de `tvu` |
|---|---|---|---|---|
| **0,10 m + 0,5 %** | **0,05 m** | **0,05 m** | **0,28 m** | **3,9 %** |
| 0,05 m + 0,5 % | 0,05 m | 0,05 m | 0,22 m | 7,7 % |
| 0,05 m + 1 % | 0,05 m | 0,05 m | 0,34 m | 2,2 % |
| 0,10 m + 1 % | 0,05 m | 0,05 m | 0,38 m | 1,7 % |
| 0,10 m + 0,5 % | 0,10 m | 0,05 m | 0,33 m | 2,3 % |

  1. **Première ligne** : la plus serrée sous 5 %, valeurs génériques d'un sondeur de plaisance (pas de fiche
     constructeur intégrée).
  2. Une ligne plus prudente (0,10 m + 1 %, 1,7 %).
  3. Pas de valeurs par défaut : `tvu` inconnue tant que l'utilisateur n'a pas réglé son sondeur.

**b) Où régler ces valeurs** (interface) :
  1. **Dans `hydrobridge.json` seulement**, comme `gnss.dr_max_s` et `gnss.k` (Q39 b) : section `tvu` (`a_m`, `b`,
     `draft_m`, `heave_m`), et par sondeur facultativement (`sounders[].tvu`) ; enregistrées dans le brut, relues
     par `rejeu`, identifiant de recette changé.
  2. Aussi sur la page : champs par sondeur dans la fiche du sondeur.

**c) Pilonnement non appliqué** (pas de capteur, capteur muet, `$PASHR` sans variante, réglage « ne pas
corriger ») : l'erreur est alors la houle elle-même, que HydroBridge ne connaît pas.
  1. **Terme forfaitaire réglable** `heave_missing_m` (écart-type, 0,25 m par défaut) : sur T11 sans pilonnement,
     1,8 % des sondes au-delà de `tvu` (`tvu` à 15 m : 0,56 m) ; avec 0,13 m : 9,5 %.
  2. `tvu` inconnue pour ces sondes.
  3. Comme 1, et sondes au moins « douteuses » (change leur état, visible dans BathyView).

**d) Assiette** : appliquée, son erreur (≈ 0,1°) change la profondeur de moins de 1 mm à ces profondeurs et n'est
pas comptée. Non appliquée (pas de capteur, « ne pas corriger ») :
  1. **+ bras de levier horizontal du sondeur × sin 5°** (forfait de roulis et tangage non corrigés ; 0,09 m pour
     le DST810 de T11) ;
  2. rien (comme aujourd'hui).

**e) Essai** : `tvu` calculée indépendamment en Python (comme `thu`) et comparée au C++ ; au plus 5 % des sondes
au-delà de `tvu` sur T11, par chemin du sondeur, avec et sans pilonnement appliqué (sans pilonnement : la capture
T11 relue avec le réglage « ne pas corriger »). BathyView lit et garde `tvu` déjà aujourd'hui, sans l'afficher ;
rien n'y change.

- **Recommandation** : a 1 (recette « direct » 0.9) ; b 1 ; c 1 ; d 1 ; e comme décrit. Pas de terme d'instant
  (vitesse verticale × 0,02 s : moins de 1 cm sur T11).
- **Réponse** (2026-12-04) : **comme recommandé** — a 1 (0,10 m + 0,5 %, immersion 0,05 m, pilonnement 0,05 m ;
  recette 0.9) ; b 1 (`hydrobridge.json` seulement) ; c 1 (forfait `heave_missing_m` 0,25 m) ; d 1 (bras × sin 5°) ;
  e comme décrit. **Fait** le 2026-12-04 (recette 0.9, contrat C2 v0.15) : sur T11, 3,3 % (NMEA 2000) et 2,1 %
  (NMEA 0183) des sondes au-delà de `tvu` avec le pilonnement, 1,1 % et 0,8 % sans.

## Q42 — 2026-12-05 — Signal K : lecture d'un serveur Signal K (§ 6.2, points 1, 2, 4 et 5)

Dernière entrée de la V1 (conception § 12) avant SocketCAN. Un serveur Signal K (signalk-server sur un Raspberry Pi,
une centrale récente, OpenPlotter) rassemble les instruments du bord (NMEA 0183, NMEA 2000…) et les diffuse en JSON
(« deltas » : chemin, valeur en unités SI, `$source` de l'appareil, `timestamp`). HydroBridge le lirait comme une
connexion de plus, avec la même recette « direct » (la version passe à 0.10 pour ces sources ; décision technique).

Rien de nouveau à installer : CivetWeb (déjà dans `deps/`) sait être client WebSocket. **HydroSim n'a pas besoin
d'être modifié** : il a déjà une sortie Signal K (serveur WebSocket `/signalk/v1/stream` et lignes JSON en TCP ;
position, qualité et satellites GNSS, HDOP, cap, attitude, pilonnement, profondeur sous transducteur, vitesse
surface). Seule limite : il envoie tout, sans tenir compte des abonnements — sans effet sur l'essai.

**a) Transport** (interface, fonctionnement) :
  1. **Client WebSocket** du serveur (`ws://hôte:3000/signalk/v1/stream?subscribe=none`, puis abonnement aux seuls
     chemins utiles, chacun à chaque changement) ; nouveau type de connexion « Signal K » dans l'éditeur de la page
     (hôte, port 3000 par défaut). Coupure : reconnexion toutes les `retry_s`, comme en TCP.
  2. Comme 1, plus les lignes JSON en TCP (port 8375 de signalk-server) en format de la connexion TCP.
  3. TCP seulement.

**b) Grandeurs lues** (fonctionnement visible) : `navigation.position`, `navigation.gnss.methodQuality`
(→ code `fix`, contrat C2 § 2 bis), `navigation.gnss.satellites`, `navigation.gnss.horizontalDilution`,
`navigation.courseOverGroundTrue`, `navigation.speedOverGround`, `navigation.headingTrue` (sinon
`headingMagnetic` + `magneticVariation`), `navigation.attitude`, `navigation.heave`, `navigation.speedThroughWater`,
`navigation.datetime` (repère d'horloge), et pour la profondeur :
  1. **`environment.depth.belowTransducer` seulement** : l'immersion et le bras de levier réglés dans HydroBridge
     s'appliquent comme pour les autres sondeurs ;
  2. aussi `belowSurface` quand `belowTransducer` manque (sonde marquée « immersion appliquée par le serveur » : la
     valeur réglée dans HydroBridge n'est plus ajoutée ; risque de double correction si les deux réglages existent).

**c) Sources** : un serveur mélange plusieurs appareils. Chaque `$source` est une source à part (comme une adresse
NMEA 2000) : clé de sondeur `<connexion>/<$source>` (ex. `sk/can0.35`, `sk/HydroSim.dst810`), choix du récepteur
GNSS par le meilleur fix (recette 0.6). La page montre, pour la connexion, les `$source` vues et leurs grandeurs.
  1. **Aucune élimination automatique des doublons** : si le serveur relaie un instrument que HydroBridge reçoit aussi
     directement (même GNSS en NMEA 2000 et par Signal K), les deux sont deux sources ; l'utilisateur règle ses
     sondeurs sur l'une des deux, et le choix du récepteur GNSS reste celui de la recette.
  2. Ignorer les `$source` d'un serveur qui ressemblent à une source déjà branchée directement (devinette, fragile).

**d) Heure des mesures** : les serveurs datent les deltas de façons différentes (heure de l'appareil, ou de leur
propre horloge à la réception), à la milliseconde au mieux.
  1. **Heure de réception par HydroBridge**, comme en NMEA 0183, corrigée par la latence réglée de la connexion
     (`latency_s`, Q37 c) ; `timestamp` gardé dans le brut, non utilisé ; `navigation.datetime` comme repère
     d'horloge GNSS quand il existe.
  2. `timestamp` du delta comme instant de la mesure.

**e) Brut et renvoi** : deltas enregistrés tels que reçus (texte JSON) dans le brut MCAP, relus par `rejeu`.
  1. **Jamais renvoyés vers OpenCPN** (comme le NMEA 2000) : OpenCPN sait se brancher lui-même sur le serveur
     Signal K.
  2. Renvoyés convertis en NMEA 0183.

**f) Accès protégé** (partage des données) : un serveur dont la sécurité est activée demande un jeton.
  1. **Pas de jeton en V1** : lecture anonyme (accès « lecture seule » permis par le serveur) ; refus du serveur
     dit clairement sur la page et dans le journal.
  2. Jeton dans `hydrobridge.json` (écrit en clair dans le fichier ; jamais dans le brut ni dans l'état).
  3. Demande d'accès (« access request ») approuvée par l'utilisateur dans l'administration du serveur.

**g) Essai** : set HydroSim `set_t12.json` dans le dépôt (mêmes instruments et défauts que T11, sortie Signal K en
plus des sorties NMEA 2000 et NMEA 0183) ; capture rejouée ; sondes attendues calculées indépendamment en Python et
comparées au C++ ; vérité de HydroSim comme en T11 (position, profondeur, `thu`, `tvu`). Matériel : rien à acheter.
  1. **HydroSim seulement**, plus, si vous le voulez, un essai de votre part avec signalk-server (gratuit, Node.js,
     tourne sur le PC avec ses données d'exemple) : je donnerais les commandes PowerShell.
  2. HydroSim seulement.

- **Recommandation** : a 1 ; b 1 ; c 1 ; d 1 ; e 1 ; f 1 (jeton plus tard, avec sa question) ; g 1.
- **Réponse** (2026-12-05) : a 1, b 1, d 1, e 1, f 1 comme recommandé. c : « quel est l'intérêt de garder les
  doublons ? » (ci-dessous). g : **essai avec un vrai serveur signalk-server**, consignes de mise en place données
  par Claude Code.

**c bis) Doublons — réponse à la question.** Les garder n'a pas d'intérêt en soi ; c'est l'**élimination
automatique** qui pose problème :
- un doublon ne se reconnaît pas sûrement : la `$source` du serveur (`can0.35`, `ydwg.GP`) ne dit pas qu'il s'agit
  de l'appareil vu en direct (`n2k/35`, `gnss0183/GP`) ; deux appareils identiques montés à bord se ressemblent
  autant ;
- un mauvais choix ferait perdre un instrument sans le dire.
Ce que coûtent les doublons : le choix du récepteur GNSS n'en garde qu'un (l'autre sert de secours) ; mais **un
sondeur reçu par deux chemins donne deux flux de sondes** (c'est déjà le cas aujourd'hui du DST810 de T10 / T11, en
NMEA 0183 et en NMEA 2000 ; l'écart entre ces chemins est mesuré, T10b).
  1. Garder tout (recommandation précédente).
  2. Élimination automatique (devinette ; déconseillé).
  3. **Choix explicite** : réglage `ignore` d'une connexion (liste de sources) ; sur la page, la liste des sources vues
     de la connexion a une case « Ignorer » par source. Une source ignorée reste dans le brut (le rejeu peut la
     reprendre si le réglage change) mais n'entre pas dans la recette (ni sondes, ni position, ni cap…) et n'est pas
     comptée comme perdue. Vaut pour toutes les connexions (Signal K, NMEA 2000, émetteurs NMEA 0183).
- **Recommandation** : c bis 3.
- **Réponse** (2026-12-05) : **c bis 3** (case « Ignorer » par source, réglage `ignore` de la connexion).
- **Fait** (2026-12-05, T12) : connexion Signal K, sources ignorées, recette 0.10, contrat C2 v0.16 ; essai sur la
  capture du vrai serveur. Constat : le flux s'arrête 0,3 à 0,65 s toutes les 60 s (serveur ou HydroSim) ; les
  sondes proches sont alors datées en retard (jusqu'à 1,9 m à 3 m/s). Le `timestamp` du serveur ne réparerait que
  la moitié des chemins (horloge du serveur pour NMEA 2000, DPT, DBT, GGA) ; d1 reste donc en vigueur. À vérifier
  par l'auteur, quand il le voudra : décocher « Allow Readonly Access » et lire le motif affiché par HydroBridge.
- **Origine des arrêts** (2026-12-06) : signalk-server (ou sa livraison WebSocket), pas HydroSim : HydroSim seul
  sur le même set ne prend jamais plus de 23,5 ms de retard (`tools/hydrosim_retard.py`).
- **Vérifié par l'auteur** (2026-12-06) : lecture d'un vrai signalk-server et refus « Allow Readonly Access »
  fonctionnent. Serveur arrêté : « hôte injoignable (pas de réponse) » trompeur sous Windows ; correction acceptée
  (motif « connexion refusée », détail « aucun serveur n'écoute sur ce port : serveur arrêté ou mauvais port »,
  délai de 3 s).

## Q43 — 2026-12-06 — SocketCAN : lecture directe d'un bus NMEA 2000 sous Linux (§ 6.2, points 1, 2 et 4)

Dernière entrée de la V1 (conception § 12). Aujourd'hui HydroBridge lit la dorsale NMEA 2000 par une passerelle
(Yacht Devices RAW, Actisense ASCII / NGT-1 ; T09) ou par un serveur Signal K (T12). **SocketCAN** est la façon
dont Linux présente un bus CAN branché directement sur l'ordinateur : une carte CAN sur un Raspberry Pi (par
exemple PiCAN-M) ou un adaptateur USB. Le bus devient une interface réseau (`can0`) que tout programme peut lire.
C'est le montage d'OpenPlotter et de beaucoup de bateaux équipés d'un Raspberry Pi.

**Ce que HydroBridge y gagnerait** par rapport aux deux chemins qu'il connaît déjà :
- **pas de passerelle à acheter** quand le bord a déjà un Raspberry Pi avec une carte CAN ;
- **un instant de réception plus juste** : le noyau date chaque trame à son arrivée, sans passer par le Wi-Fi d'une
  passerelle ni par un serveur Signal K. L'essai T12 a montré qu'un serveur peut arrêter le flux 0,3 à 0,65 s toutes
  les 60 s (jusqu'à 1,9 m d'erreur de position à 3 m/s) ;
- les trames telles qu'elles passent sur le bus, comme YD RAW (même décodage : fast-packet, NAME, PGN).

**Limites** :
- **Linux seulement** : Windows et macOS n'ont pas SocketCAN. HydroBridge pour Raspberry Pi est déjà compilé
  (Debian arm64) ;
- le **bus doit être monté par le système** (`ip link set can0 up type can bitrate 250000`, une ligne dans la
  configuration du Raspberry Pi, droits d'administrateur) : HydroBridge ne le ferait pas lui-même ;
- HydroBridge **n'émet jamais rien** sur le bus (comme pour les passerelles) : pas de revendication d'adresse, et
  la lecture ne gêne pas les autres appareils ;
- **essai** : ni HydroSim ni WSL ne savent produire un bus CAN. Le noyau de WSL n'a pas CAN (vérifié). Un essai
  sans matériel passe par un **bus virtuel `vcan`** sur un Linux ordinaire : les trames YD RAW des captures T09 à
  T11 (de vraies trames CAN, produites par HydroSim) y seraient rejouées par un outil, puis lues par HydroBridge.
  **HydroSim n'a pas besoin d'être modifié.** Sur la CI, `vcan` est probable mais pas certain : les essais Linux
  tournent dans des conteneurs Docker ; s'il est impossible, la CI n'essaierait que le décodage. Seule une vraie
  carte prouve le montage complet.

**a) Faire SocketCAN** :
  1. **Maintenant, sans matériel** : connexion SocketCAN, brut, recette, essais sur `vcan` (CI si possible, sinon
     essais de décodage seulement) ; essai sur une vraie carte plus tard, quand vous en aurez une.
  2. Maintenant, avec une carte achetée pour l'essai (voir b).
  3. Plus tard (V2 d'abord) : en attendant, un bord avec un Raspberry Pi passe par signalk-server (T12).
  4. Jamais (retirer SocketCAN de la V1).

**b) Matériel** (seulement si a 2, ou pour l'essai final de a 1 ; rien d'autre n'est exigé de l'utilisateur) :
  1. **Aucun achat** pour l'instant.
  2. Une **carte CAN pour Raspberry Pi** avec prise NMEA 2000 (type PiCAN-M, environ 100 €, prix à vérifier),
     montée sur un Raspberry Pi que vous avez déjà, branchée sur une dorsale (la vôtre, ou une petite dorsale
     d'essai avec un instrument).
  3. Un **adaptateur USB-CAN** reconnu par Linux (pilote `gs_usb`, type CANable, environ 30 à 40 €), plus un câble
     vers la dorsale à faire soi-même : moins cher, mais câblage à votre charge.
- Avez-vous déjà un Raspberry Pi à bord ou à la maison, avec ou sans carte CAN ?

**c) Réglage de la connexion** (`hydrobridge.json` et éditeur de connexion de la page) :
```
"connections": [{"name": "can", "kind": "socketcan", "interface": "can0"}]
 Type [ SocketCAN (Linux) v]   Interface [ can0 ]
```
  1. **Comme montré** : type « SocketCAN (Linux) », un seul champ « Interface » (`can0` par défaut) ; pas de
     format, de port ni de `$PASHR` ; le type n'est proposé sur la page que sous Linux. Sous Windows et macOS, un
     fichier qui le contient est accepté mais la connexion reste « perdue », motif « réglage refusé », détail
     « SocketCAN n'existe que sous Linux ». Interface absente ou arrêtée : motif « port absent », détail « interface
     can0 absente ou arrêtée (ip link set can0 up type can bitrate 250000) ».
  2. Le même, mais le type caché aussi dans le fichier hors Linux (refusé au chargement) : un fichier de
     configuration copié d'un Raspberry Pi vers un PC serait alors refusé en entier.
- Sondeurs : clé `<connexion>/<adresse>` comme en NMEA 2000 (`can/35`) ; appareils vus, sources ignorées
  (A-VALIDER Q42 c bis 3) et état comme une connexion NMEA 2000.

**d) Renvoi vers OpenCPN** : comme les autres connexions NMEA 2000 (A-VALIDER Q36 d 1), **jamais renvoyée**.
OpenCPN sous Linux lit lui-même `can0`, et plusieurs programmes peuvent lire le même bus en même temps.
  1. Comme dit.

**Décisions techniques** (notées dans DECISIONS, pas à valider) : encodage du brut `n2k-socketcan` (déjà réservé
par la note des fichiers § 2.2 : identifiant 29 bits + 0 à 8 octets ; format C1 inchangé) ; instant de réception
donné par le noyau (horodatage de la trame), ramené à l'horloge de HydroBridge ; trames d'erreur du bus comptées,
jamais enregistrées comme données ; recette « direct » 0.11 seulement si une règle change (sinon même recette, la
connexion SocketCAN étant une connexion NMEA 2000 de plus).

- **Recommandation** : **a 1** (code et essais sur `vcan` maintenant ; c'est l'essentiel du travail et il ne
  coûte rien) ; **b 1** pour l'instant, puis b 2 si vous voulez un essai réel et avez un Raspberry Pi ; **c 1** ;
  **d 1**.
- **Réponse** (2026-12-06) : **a 1** (maintenant, sans matériel) ; **b 1** (pas d'achat prévu ; l'essai sur du
  vrai matériel reste à faire plus tard : matériel emprunté, acheté, ou essai par une tierce personne) ; **c 1** ;
  **d 1**. Pas de Raspberry Pi pour l'instant (l'auteur préviendra quand il en aura un).
- **Fait** (2026-12-06, T13) : connexion SocketCAN, brut `n2k-socketcan`, page (type proposé sous Linux), essais
  sur bus virtuel `vcan` (CI). **Reste à faire : essai sur une vraie carte CAN** (matériel emprunté, acheté ou essai
  par une tierce personne), quand l'auteur aura un Raspberry Pi. Écart avec la question : l'instant de réception
  n'est pas l'horodatage du noyau mais la lecture par HydroBridge, comme pour les autres connexions (DECISIONS).

## Q44 — 2026-12-06 — Signal K : arrêts du serveur, pilonnement absent, double lecture (§ 6.2, points 1 et 4)

Suite de Q42 (essai T12 avec un vrai signalk-server 2.38.0, données SIMULÉES par HydroSim). Trois constats :

- **Arrêts** : le serveur retient tous ses messages 0,3 à 0,65 s toutes les 60 s, puis les livre d'un coup
  (4 positions en 7 ms). Rien n'est perdu. Ils viennent du serveur : HydroSim seul ne prend jamais plus de 23,5 ms
  de retard (`tools/hydrosim_retard.py`). L'horodatage `timestamp` du serveur ne sert à rien ici : il est posé après
  l'arrêt (écart à la médiane au plus 27 ms pendant les arrêts). HydroBridge date chaque mesure à sa réception
  (Q42 d 1) : une profondeur retenue est placée là où le bateau sera 0,3 à 0,65 s plus tard (jusqu'à 1,9 m à
  3 m/s). Sur la capture T12, 29 sondes en 4 minutes.
- **Pilonnement** : le serveur ne convertit pas le PGN 127252 en `navigation.heave`. Par Signal K seul, les
  profondeurs ne sont pas corrigées de la houle (`tvu` : forfait de 0,25 m, Q41 c).
- **Double lecture vérifiée** (essai `hydrobridge_cli`, capture T12, sans matériel) : connexion Signal K et
  connexion NMEA 2000 directe (passerelle YD RAW) sur la même dorsale, sources NMEA 2000 du serveur ignorées sur
  la connexion Signal K (`"ignore"`, Q42 c bis 3). Résultat : deux flux seulement (DST810 par la dorsale, sondeur
  NMEA 0183 par le serveur), aucun doublon, pilonnement pris sur la dorsale, rejeu identique au direct. Cela marche
  donc déjà ; il faut seulement le savoir et écrire la liste des sources à ignorer.

**a) Arrêts du serveur** (recette « direct » 0.11 ; le brut ne change pas et le rejeu reste identique au direct,
quel que soit le choix) :
  1. **Redater** (recommandé) : HydroBridge reconnaît un arrêt (connexion Signal K muette plus de 0,25 s alors
     qu'elle reçoit d'habitude plusieurs messages par dixième de seconde, puis rafale). Chaque valeur reçue dans la
     rafale (profondeur, position, cap, assiette) est redatée à la cadence de sa source : la précédente plus
     l'intervalle habituel, jamais après son arrivée. Le retard qui reste (irrégularité de la cadence, quelques
     millisecondes) est ajouté à `thu`. Une source sans cadence régulière n'est pas redatée : ses sondes prennent
     l'état « douteuse » (2).
  2. **Marquer** : sondes reçues dans une rafale gardées mais à l'état « douteuse » (visible dans BathyView) ;
     environ 2 par minute et par sondeur.
  3. **Élargir seulement `thu`** du retard estimé × vitesse : sondes gardées telles quelles, incertitude honnête.
  4. **Rien** : la parade est de lire la dorsale en direct (c) ; Signal K reste pour ce qui n'existe que là.

**b) Pilonnement absent par Signal K : avertissement sur la carte *Direct*** (ligne « Cap — Assiette —
Pilonnement »), quand une connexion Signal K est active, le pilonnement réglé sur « automatique » et aucune source
de pilonnement vue depuis 30 s :
```
Pilonnement : aucun — le serveur Signal K ne le transmet pas ; pour l'avoir, lisez aussi la dorsale NMEA 2000
(passerelle ou SocketCAN)
Heave: none — the Signal K server does not provide it; to get it, also read the NMEA 2000 backbone (gateway or SocketCAN)
```
  1. **Comme montré** (recommandé ; vous l'avez accepté en principe le 2026-12-06, il reste le texte).
  2. Autre texte (à écrire).
  3. Documentation seulement.

**c) Double lecture : choix automatique de la connexion directe.** Un appareil NMEA 2000 lu à la fois en direct et
par le serveur a le même identifiant des deux côtés : le serveur le nomme `n2k.<NAME>` (`n2k.c078880010efade2`
pour le DST810), et HydroBridge lit ce même NAME sur la dorsale (PGN 60928, appareils vus de T09b). HydroBridge
peut donc reconnaître seul le doublon.
  1. **Automatique** (recommandé si la double lecture est courante à bord) : les valeurs d'un appareil vu en direct
     sont écartées de la connexion Signal K ; la page le dit dans les appareils vus (« lu en direct sur n2k ») ;
     `"ignore"` reste pour les cas particuliers.
  2. **À la main seulement** (comme aujourd'hui) : liste `"ignore"` à écrire ; la documentation explique comment.
- La double lecture (serveur Signal K et passerelle ou carte CAN sur la même dorsale) est-elle selon vous un cas
  courant à bord ?

**d) Signaler les deux constats aux développeurs de signalk-server** (arrêts de 60 s, PGN 127252 non converti) :
un ticket public sur leur dépôt GitHub, rédigé par moi en anglais, envoyé par vous (publication : votre accord).
  1. Oui, préparer le texte.
  2. Non.
- Sur votre installation, des greffons (plugins) de signalk-server sont-ils actifs ? Un traitement périodique
  (enregistrement, statistiques) pourrait expliquer l'arrêt toutes les 60 s.

**Réponse de l'auteur (2026-12-07)** : a **Redater** ; b : « sur la carte Direct : tu parles de BathyView ? Si oui,
y a-t-il un intérêt d'avoir le pilonnement pour la navigation sur OpenCPN ? » ; c : « je ne sais pas si la double
lecture est courante à bord, je te laisse le choix » ; d **oui** ; aucun greffon actif sur son signalk-server.

**Fait** (2026-12-07) :
- a : recette « direct » 0.11, contrat C2 v0.17 (règles : contrat § 3 bis, `DirectRecipe.h`). Essai T12 : 4 arrêts,
  146 valeurs redatées ; les sondes voisines des arrêts passent les seuils ordinaires (RTK fixe au plus 0,60 m,
  contre 1,02 m sans redatage). `rejeu` affiche les arrêts et valeurs redatées.
- b : réponse à la question — la carte *Direct* est celle de la **page de HydroBridge** (onglet État), pas de
  BathyView ; le pilonnement ne sert **pas** à la navigation d'OpenCPN, seulement aux profondeurs (bathymétrie).
  L'avertissement reste donc utile à la bathymétrie. Texte confirmé par l'auteur le 2026-12-07 et ajouté : carte
  *Direct*, en orange, quand une connexion Signal K est active, le pilonnement réglé sur « automatique » et aucune
  source de pilonnement vue depuis 30 s : « Pilonnement : aucun — le serveur Signal K ne le transmet pas ; pour
  l'avoir, lisez aussi la dorsale NMEA 2000 (passerelle ou SocketCAN) ».
- c : choix de Claude : **à la main** (liste `ignore`), exemple dans `interface-commande.md`. Le NAME lu sur la
  dorsale est bien celui de `n2k.<NAME>`, mais HydroBridge n'émet jamais et ne peut pas demander les NAME : il ne
  les connaîtrait qu'au gré des annonces, parfois en cours de session (doublon qui apparaît puis disparaît).
- d : textes des deux tickets ci-dessous, en anglais, à envoyer par vous sur
  <https://github.com/SignalK/signalk-server/issues> (le second concerne le convertisseur
  <https://github.com/SignalK/n2k-signalk>). Constatés dans le code installé chez vous (signalk-server 2.38.0,
  `@signalk/n2k-signalk` 4.7.0) : aucun module pour le PGN 127252 ; deux tâches toutes les 60 s
  (`pruneContexts` du modèle et du cache des deltas, `dist/index.js`), suspectes pour les arrêts, sans preuve.

Ticket 1 (signalk-server) :
```
Title: WebSocket stream stalls for 0.3–0.65 s every 60 s

signalk-server 2.38.0 on Windows 11, Node.js, no plugins enabled. Data comes in through three UDP
inputs (NMEA 2000 YD RAW, two NMEA 0183 streams), about 60 messages per second. A WebSocket client
subscribed with policy "instant" on vessels.self.

Every 60 s (at 18, 78, 138 and 198 s after start in a 240 s test), the server delivers nothing for
0.3 to 0.65 s, then sends all held deltas at once (e.g. 4 position deltas within 7 ms). Nothing is
lost. Outside these stalls, the latency from UDP input to WebSocket output is 11 ms (median).
The "timestamp" of the delayed deltas is also late (set after the stall), so a client cannot
recover the true time.

The input side was checked: the program writing the UDP data never falls more than 23.5 ms behind
during the same run. The 60 s period matches the two pruneContexts timers started in
dist/index.js (signalk and deltaCache, setInterval 60 * 1000), but this is a guess.

For a client that dates measurements by reception (e.g. hydrographic logging), such stalls move a
sounding by up to 2 m at 3 m/s. Is this known, and could the pruning be made non-blocking?
```

Ticket 2 (n2k-signalk) :
```
Title: PGN 127252 (Heave) is not converted to navigation.heave

@signalk/n2k-signalk 4.7.0 (bundled with signalk-server 2.38.0) has no converter for PGN 127252
(Heave). A device sending 127252 (here a simulated GNSS compass) shows the PGN on the
data stream, but navigation.heave never appears. Other attitude PGNs (127250, 127251, 127257) are
converted.

Heave is needed to correct depths for vessel motion (hydrographic surveys). Could a converter be
added (127252 field "Heave", metres, to navigation.heave)?
```

## Q45 — 2026-12-07 — Mode nuit, langues, jeton Signal K (§ 6.2, points 1, 4 et 5)

Les trois améliorations notées « plus tard » (Q26, Q25, Q42 f), demandées par l'auteur le 2026-12-07.

**a) Mode nuit de la page** (rouge sur noir, pour garder la vision de nuit au cockpit ; Q26 option 2).
  1. **Bouton « Nuit » dans la barre du haut** (à côté de l'enregistrement) : la page passe en rouge sur noir,
     sans blanc ni bleu (enregistrement, alertes et erreurs gardent des rouges et ambres plus ou moins vifs) ;
     retenu **par appareil** (navigateur), pas dans `hydrobridge.json` : la tablette du cockpit en nuit, le PC de
     la table à cartes non. Un appui le quitte.
  2. Choix « Thème : système / clair / sombre / nuit » dans l'onglet Réglages, retenu par appareil.
  3. Nuit automatique au coucher du soleil (calculé à la position GNSS), avec le bouton de 1 pour forcer.
- **BathyView** ne suit pas aujourd'hui les couleurs jour / crépuscule / nuit d'OpenCPN (vérifié : aucun appel à
  `SetColorScheme` dans le greffon) ; ses fenêtres et ses couleurs de sondes restent claires la nuit. Le faire
  suivre OpenCPN (aucun réglage nouveau, OpenCPN prévient le greffon) : **oui** (recommandé) / non.

**b) Langues** (Q25 : aujourd'hui une langue pour tout le service, français ou anglais).
  1. **Langue par appareil pour la page** (Q25 option 2) : chaque navigateur affiche la page dans sa langue (choix
     possible dans la page, retenu par appareil) ; la console et le journal restent dans la langue du réglage
     `language`. Les messages d'erreur venant du service sont traduits pour chaque appareil.
  2. 1 plus une **troisième langue** : le russe, comme BathyView (traduction faite par moi, à faire relire par un
     russophone si vous en connaissez un) ; d'autres plus tard sur le même modèle.
  3. Seulement ajouter le russe (une langue pour tout le service, comme aujourd'hui).
  4. Rien de plus pour l'instant.

**c) Jeton d'accès pour un serveur Signal K protégé** (partage des données ; Q42 f). Aujourd'hui, la sécurité
activée sur le serveur exige *Allow Readonly Access*, sinon « accès refusé ». Vérifié dans signalk-server 2.38.0 :
un jeton passé dans l'adresse WebSocket (`?token=`) est accepté, et les **demandes d'accès d'appareil** sont
permises par défaut.
  1. **Demande d'accès** : un bouton « Demander l'accès » sur la connexion Signal K ; HydroBridge envoie au serveur
     une demande « lecture seule » au nom de `HydroBridge (<nom du poste>)` ; vous l'approuvez dans
     l'administration du serveur (*Security → Access Requests*) ; HydroBridge reçoit le jeton et le garde. Rien à
     copier. La page montre « en attente d'approbation », puis « accès accordé » ou « refusé ». Jeton expiré ou
     révoqué : « accès refusé — jeton expiré ou révoqué », bouton pour redemander.
  2. **Jeton collé à la main** dans l'éditeur de la connexion (obtenu ailleurs, par exemple avec `curl`) : plus
     simple pour moi, moins pour vous.
  3. 1 et 2.
- Dans tous les cas : jeton écrit **en clair** dans `hydrobridge.json` (comme le fait signalk-server pour ses
  propres réglages) ; **jamais** dans le brut, l'état, le journal, la description de la recette, ni renvoyé aux
  pages (elles voient seulement « jeton présent ») ; lecture seule demandée, jamais d'écriture vers le serveur. Le
  nom du poste part vers le serveur de bord dans la demande (vie privée : seulement sur le réseau du bateau).
  Si vous préférez, nom fixe `HydroBridge` sans nom du poste.

- **Recommandation** : a 1, et BathyView qui suit OpenCPN ; b 1 (le russe seulement si vous avez un relecteur) ; c 1, nom avec le poste.
- **Essais prévus** : a et b dans l'essai de la page (`hydrobridge_page_js`) ; c avec un serveur WebSocket local qui
  imite signalk-server (demande, approbation, refus, expiration), puis, si vous le voulez, un essai sur votre
  signalk-server avec la sécurité activée (commandes PowerShell données).

**Réponse de l'auteur (2026-12-07)** : a **bouton** (option 1) ; BathyView et les couleurs de nuit d'OpenCPN :
« je verrai ça plus tard dans une session » (noté, rien de fait) ; b **option 2** (langue par appareil pour la page,
plus le russe) ; c **option 1** « si il y a toujours possibilité de récupérer le jeton » ; nom de la demande :
simplement **`HydroBridge`**.

Récupérer le jeton : il est écrit en clair dans `hydrobridge.json` (champ `token` de la connexion Signal K), donc
toujours lisible et copiable ; un jeton obtenu ailleurs peut y être écrit à la main ; perdu, expiré ou révoqué : le
bouton « Demander l'accès » en redemande un.

**Fait** (2026-12-07) :
- a : bouton « Nuit » (rouge sur noir, retenu par appareil), vu à l'écran ; BathyView : rien (plus tard, à votre
  demande).
- b : langue de la page par appareil (Français, English, Русский dans la barre du haut ; sinon langue du
  navigateur), état, journal et messages d'erreur de cet appareil dans sa langue ; la console garde la langue du
  service (`ru` possible aussi). **Traduction russe faite par moi : à faire relire par un russophone** si vous en
  connaissez un (`apps/hydrobridge/src/app/LangRu.inc`, 532 textes). Détails techniques (cause d'une connexion
  perdue, erreur d'enregistrement, demande d'accès) traduits aussi (2026-12-07, demande de l'auteur) ; restent tels
  quels le texte anglais d'une bibliothèque après « : » et le message du système pour un code rare.
- c : bouton « Demander l'accès » dans l'éditeur d'une connexion Signal K ; demande « HydroBridge » en lecture
  seule ; jeton gardé dans `hydrobridge.json` (champ `token`, lisible et copiable), jamais montré par la page ni
  écrit dans le brut. Essayé avec un faux serveur ; un essai sur votre signalk-server avec la sécurité activée
  reste possible (commandes PowerShell sur demande).

## Q46 — 2026-12-07 — V2 : post-traitement des journaux sonar d'écran (§ 6.2, points 1, 2, 3, 4 et 5)

Tâche T14 (plan et découpage : `docs/hydrobridge/taches/T14-v2-sonar.md`, section « Plan »). La V2 relit **après
le levé** les journaux `.sl2` / `.sl3` de la carte mémoire de l'écran, avec la navigation enregistrée par
HydroBridge (meilleure que le GPS de l'écran, arrondi au mètre et sans attitude) : sondes recalées, mosaïque de
sonar latéral, dureté du fond, échogramme. Rappel des règles déjà décidées : HydroBridge n'écrit jamais dans la
base de BathyView (la mosaïque lui arrive en tuiles `tiles` ou en GeoTIFF) ; le journal et le brut ne sont jamais
modifiés. T14a (code sonar déplacé dans `libs/sonar`, sans changement visible) est fait ; les étapes suivantes
attendent ces réponses.

**a) Où se lance le post-traitement** (interface ; T14c).
  1. **Commande `hydrobridge sonar <session> <journal…>`** (à côté de `info`, `rejeu`, `export`) : écrit dans le
     dossier de la session un `.hbj` des sondes du journal (avec attributs) et un GeoTIFF de la mosaïque, et
     affiche le recalage (décalage, dérive, qualité) ; `--servir` les envoie aussi à BathyView comme le fait
     `rejeu --servir` (tuiles rangées dans la base sans import manuel, T14e). Conforme à l'architecture
     (« post-traitement d'abord en ligne de commande, résultat vu dans BathyView »).
  2. **Page web** : bouton « Journal sonar… » dans la carte de la session ; on choisit le fichier (envoyé depuis
     le navigateur : plusieurs centaines de Mo à quelques Go par journal, long en Wi-Fi) ou, sur la machine de
     HydroBridge, un chemin sur la carte mémoire ; avancement et résultat dans la page.
  3. **Dossier surveillé** : tout journal déposé dans `<données>/sonar/` est traité avec la session qui le
     couvre dans le temps.
  4. **Depuis BathyView** : son import d'un `.sl2` / `.sl3` demande à HydroBridge (même machine ou réseau) de le
     traiter avec sa navigation, puis reçoit le résultat.
- **Recommandation** : 1 maintenant (T14c à T14e), 2 ensuite (même moteur, même résultat), 3 et 4 non pour
  l'instant.

**b) Où vit l'échogramme, ce qu'il montre, comment on s'y déplace** (interface ; T14g). Proposition :
  1. **Page web de HydroBridge**, panneau « Échogramme » (conception : « panneau HydroBridge » ; marche sur
     tablette, PC ou Raspberry Pi sans écran) :
     - bandes empilées, temps de gauche à droite : primaire (2D), DownScan, latéral (bâbord au-dessus, tribord
       au-dessous) ; seules les voies présentes dans le journal ; profondeur ou distance en ordonnée ;
     - fond détecté par l'écran et par HydroBridge en traits fins ; palette grise, ambre (proche des écrans) ou
       nuit (rouge, avec le bouton « Nuit ») ;
     - déplacement : barre de temps de tout le journal (glisser), molette ou pincement pour zoomer dans le temps,
       flèches pour avancer d'un écran ; un clic pose un **curseur** et affiche heure, position, profondeur,
       fréquence, portée ;
     - plus tard : le curseur montré sur la carte de BathyView (message de curseur, conception § 13 A7).
  2. **BathyView** : fenêtre « Échogramme » dans OpenCPN, curseur directement sur la carte.
  3. Les deux (même rendu, calculé par `libs/sonar`).
- **Recommandation** : 1 (avec le curseur sur la carte plus tard) ; 2 seulement si vous relisez surtout dans
  OpenCPN.

**c) Ce que BathyView montre de la mosaïque et des attributs** (interface ; T14e, T14f).
  - **Mosaïque** : comme l'imagerie d'aujourd'hui (couche d'imagerie, étirement 2–98 %, gestion des données) ;
    source nommée « Sonar latéral <session> » ; rien de nouveau dans les réglages. D'accord / autre souhait.
  - **Attributs** (`bi` intensité du fond, `e1` / `e2` dureté) :
    1. **deux couches** « Intensité du fond » et « Dureté du fond » mises en grille par BathyView à partir des
       sondes, chacune avec une rampe de couleurs étirée 2–98 % **par source** (jamais mélangées entre sondeurs,
       voies ou réglages différents), légende « valeurs relatives » ;
    2. seulement les sondes colorées selon l'attribut (sans grille) ;
    3. rien dans BathyView pour l'instant (export seulement).
  - **Import direct** d'un `.sl2` / `.sl3` dans BathyView sans HydroBridge (navigation du journal, comme
    aujourd'hui) : **gardé tel quel** (conception § 7.4 point 4) / retiré.
- **Recommandation** : mosaïque comme l'imagerie ; attributs option 1 ; import direct gardé.

**d) Attributs de fond : normalisation** (compromis visible ; T14f). Les valeurs des journaux sont des niveaux
d'affichage 8 bits, non étalonnés : elles ne se comparent qu'à appareil, voie, fréquence et réglages égaux
(contrat C2 § 2).
  1. **Normalisées selon la profondeur** (perte par divergence ; et changements de gain quand le journal les
     donne), étape nommée dans la recette ; la valeur brute se recalcule toujours depuis le journal.
  2. Brutes (moyenne des échantillons dans la fenêtre du fond), sans normalisation.
  3. Les deux, au choix dans BathyView (deux couches de plus).
- **Recommandation** : 1 ; BathyView indique « valeurs relatives, à comparer pour un même sondeur et une même
  voie » dans la légende.

**e) Fichiers d'essai réels** (publication et vie privée). Un journal réel contient vos positions, dates et
heures (port d'attache, sorties). Avez-vous des `.sl2` / `.sl3` que vous acceptez de **mettre dans le dépôt
public** ?
  1. Oui, des fichiers choisis par vous (lesquels ; accord écrit ici, fichier par fichier).
  2. **Non** : essais du dépôt sur HydroSim et journaux synthétiques seulement ; essais réels faits par vous chez
     vous avec les commandes PowerShell que je donne (rien de vos fichiers ne quitte votre PC).
  3. Un extrait coupé loin du port, positions décalées d'une valeur fixe (le format reste réel, les lieux non).
- **Recommandation** : 2, et 3 seulement si un défaut n'apparaît qu'avec un vrai fichier.

**f) Matériel** (§ 6.2 point 2). Pour viser juste dans les essais :
  - votre écran (marque, modèle), sa sonde (2D, DownScan, StructureScan / latéral ; fréquences) ;
  - l'écran envoie-t-il sa profondeur et sa position sur le NMEA 2000 (ou NMEA 0183) que HydroBridge écoute ?
    (le recalage par les profondeurs en dépend) ; son GPS est-il interne ou une antenne externe ?
  - l'heure de l'écran est-elle prise du GPS ?
  - où lirez-vous la carte mémoire : sur le PC, ou sur le Raspberry Pi (un **lecteur microSD USB** serait alors
    nécessaire) ?

**g) Recalage impossible** (compromis visible ; T14c). Si ni l'heure du journal ni les profondeurs ni la route
ne permettent un recalage sûr :
  1. continuer avec la navigation du journal (comme aujourd'hui), avertissement dans la sortie, le résultat et la
     recette ;
  2. refuser, et demander un décalage donné à la main ;
  3. **1, plus une option `--decalage <s>`** pour imposer le décalage (cas connus).
- **Recommandation** : 3.

**h) HydroSim** (amélioration nécessaire : à vous de dire). HydroSim écrit l'heure des journaux sans erreur
d'horloge de l'écran. Pour essayer le recalage :
  1. **décaler et faire dériver l'heure sur une copie du journal, dans l'essai** (HydroSim inchangé) ;
  2. ajouter à HydroSim un décalage et une dérive de l'horloge de l'écran (réglages du set `essai_sl2.json`).
- **Recommandation** : 1 maintenant ; 2 plus tard si les essais réels montrent des horloges d'écran plus
  capricieuses (sauts, arrondis).

**i) Temps et mémoire** (compromis visible). Le calcul garde les limites de BathyView : pixel automatique
(portée / 400, de 0,1 à 1 m), élargi au-delà de 25 millions de pixels (≈ 150 Mo de mémoire). Le temps de calcul
d'un gros journal sur PC et sur Raspberry Pi n'est pas encore mesuré : il le sera en T14d et vous sera donné.
Garder ces limites (recommandé) / autre.

- **Recommandation d'ensemble** : a 1 (puis 2) ; b 1 ; c mosaïque comme l'imagerie, attributs 1, import direct
  gardé ; d 1 ; e 2 ; f vos réponses ; g 3 ; h 1 ; i garder.

**Réponse de l'auteur (2026-12-07)** : **oui aux recommandations** (a 1 puis 2 ; b 1 ; c mosaïque comme
l'imagerie, attributs option 1, import direct gardé ; d 1 ; e 2 ; g 3 ; h 1 ; i garder les limites). **f** (matériel)
reste à donner par l'auteur. HydroSim : améliorer HydroSim pour les essais est possible ; Claude Code le propose,
l'auteur valide ou non, et fait lui-même les modifications dans une session Claude Code à part.

**Q46 j — Améliorations de HydroSim proposées** (à valider ; faites par l'auteur dans une session à part). Vérifié
dans HydroSim 0.1.0 (`encoders/sl2.py`, `engine.py`, `seabed.py`, sans rien modifier) : les échos de l'écran
simulent déjà la **dureté du fond** (rétrodiffusion à 45° par classe mud / sand / gravel / rock → `hardness`,
décroissance de l'écho et **double écho** à deux fois la profondeur), des poissons et le sonar latéral à partir du
fond ; la vérité `truth_depth.csv` donne pour chaque ping l'heure, la position du transducteur et de l'empreinte,
la profondeur vraie, l'attitude. Ce qui manque pour vérifier la V2 :
  1. **Nature du fond dans la vérité** (par ping : classe, rétrodiffusion à 45° en dB, `hardness`), et un set qui
     traverse au moins deux classes de fond — **nécessaire pour T14f** : sans elle, l'essai ne peut que constater
     que `e1` / `e2` changent, pas qu'ils suivent la dureté vraie. Recommandé : **oui**, avant T14f.
  2. **Cibles sur le fond pour le sonar latéral** (épave, roche : position, longueur, hauteur, avec leur ombre),
     listées dans la vérité — **utile pour T14d** (position d'une cible retrouvée sur la mosaïque avec la
     navigation de HydroBridge, à comparer à celle du journal) et pour les contacts (V3). Aujourd'hui T14d peut
     s'appuyer sur les hauts-fonds du set (`shoals`), moins nets. Recommandé : **oui**, avant T14d.
  3. **Horloge de l'écran** (réglages du set : décalage, dérive en ppm, date de la 1re trame arrondie à la seconde
     ou fausse), la vraie correspondance restant dans la vérité — utile pour T14c, mais l'essai peut d'abord
     décaler une copie du journal (h 1, retenu). Recommandé : **plus tard**, si les journaux réels montrent des
     horloges d'écran plus capricieuses.
- **Recommandation** : 1 et 2 oui (dans une session HydroSim avant T14d), 3 plus tard.

**Réponse de l'auteur (2026-12-07) à Q46 j** : Claude Code décide quand les modifications de HydroSim sont
nécessaires. **Décision** : pas maintenant (T14b et T14c n'en ont pas besoin). Elles seront faites **dans une
session Claude Code à part, sur HydroSim**, au moment indiqué : **j 2 (cibles du sonar latéral) avant T14d**,
**j 1 (nature du fond dans la vérité) avant T14f**, **j 3 (horloge de l'écran) seulement si les essais réels le
demandent**. La session de l'étape qui en a besoin le rappelle à l'auteur avant de commencer.

**Confirmation de l'auteur (2026-12-07, après T14b)** : oui aux recommandations de **Q46 a** (commande
`hydrobridge sonar` maintenant, page web ensuite), **g** (option 3 : repli sur la navigation du journal avec
avertissement, plus `--decalage <s>`) et **h** (option 1 : heure décalée et dérivée sur une copie du journal, dans
l'essai) ; T14c peut commencer.

**Réponse de l'auteur (2026-12-07) à Q46 f** : pas de matériel pour l'instant ; essais sur une vraie configuration
plus tard. En attendant, la V2 se développe et s'essaie sur HydroSim et les journaux synthétiques (Q46 e 2) ; les
choix qui dépendent du matériel restent ouverts : recalage par les profondeurs si l'écran envoie sa profondeur sur
le NMEA (sinon heure du journal et route, T14c), lecteur microSD sur le Raspberry Pi. Q46 f sera reposée avant les
premiers essais réels.

## Q47 — 2026-12-07 — T14c : seuils du recalage journal ↔ navigation (§ 6.2, point 4)

La commande `hydrobridge sonar` (T14c, faite) accepte ou écarte chaque méthode de recalage (profondeurs, route)
selon des seuils qui décident quand l'auteur voit « recalage : … » ou un repli avec avertissement. Ce sont des
compromis de fonctionnement visibles ; je les ai fixés comme ci-dessous pour avancer, ils se changent sans toucher
au format de la recette (les réglages utilisés y sont écrits). Valeurs mesurées sur HydroSim : profondeurs ± 0,04 s,
route ± 0,004 s (95 %), heure vraie retrouvée à 0,03 s au pire.

**a) Méthode retenue si** l'incertitude à 95 % de l'heure recalée (aux deux bouts du journal) est d'au plus
**0,2 s** et, à partir de 3 fenêtres de 30 s, l'écart des fenêtres à la droite d'au plus **0,1 s**.
  1. **0,2 s et 0,1 s** (recommandé) : à 6 nœuds, 0,2 s = 0,6 m le long de la route, de l'ordre du GPS de l'écran ;
     un sondeur placé ailleurs que le transducteur de l'écran (DST810 de l'essai : écart des fenêtres 0,5 s) est
     écarté.
  2. Plus strict (0,1 s et 0,05 s) : plus de replis sur fond plat.
  3. Plus large (0,5 s et 0,2 s) : moins de replis, placement moins sûr.

**b) Heure du journal gardée sans mesure fine** (navire immobile ou fond plat) si les positions du journal sont à
moins de **10 m** de la navigation à cette heure, avec l'avertissement « heure du journal gardée sans mesure
fine… » ; sinon repli sur la navigation du journal.
  1. **10 m** (recommandé : le GPS d'un écran sans correction est à quelques mètres).
  2. 30 m.

**c) Recherche** du décalage à **± 10 min** autour de l'heure du journal (toute la session si la date est
inconnue). Une montre d'écran plus fausse (pas de GPS branché depuis longtemps) : `--decalage`.
  1. **± 10 min** (recommandé).
  2. ± 1 h (plus lent, plus de risque de confondre deux passages au même endroit).

**d) Dérive** de la montre de l'écran : gardée seulement si elle dépasse 3 écarts-types, sinon « dérive non
mesurée » et décalage constant (sur 4 min de profondeurs, une dérive de 100 ppm, soit 0,02 s, ne se distingue
pas du bruit ; la garder quand même déplaçait les bouts du journal de 0,1 s). Décision technique, notée pour
information.

**e) Textes visibles** (décidés par moi, conséquence directe de Q46 a et g) : commande `sonar`, option
`--decalage` / `--offset`, lignes « recalage : profondeurs du sondeur n2k/2 | route (positions du journal) | heure
du journal | décalage imposé (--decalage) | aucun, navigation du journal », « heure GNSS = heure du journal +0.118
s, dérive … », « qualité : ± … s (95 %), … », « essai … : retenu / écarté, raison », « AVERTISSEMENT : … » ;
recette `<session>/sonar/<journal>[_SIMULATION].sonar.json`. À changer si un mot ne vous convient pas.

**Réponse de l'auteur (2026-12-07) à Q47** : oui aux recommandations — a 1 (0,2 s et 0,1 s), b 1 (10 m), c 1
(± 10 min) ; d et e notés. Rien à changer dans le code (valeurs déjà appliquées).

## Q48 — 2026-12-07 — T14d : mosaïque du sonar latéral dans HydroBridge (§ 6.2, points 1 et 4)

La mosaïque du sonar latéral avec la navigation de HydroBridge est faite (T14d) et essayée sur le set aux cibles
de HydroSim : cibles à 0,7 m en moyenne de leur place sur une mosaïque faite avec la navigation vraie, contre
3,9 m avec la navigation du journal ; l'écart d'environ 7 m entre deux passages de sens opposés tombe sous 0,5 m.
Ce qui suit est visible ; j'ai appliqué mes recommandations pour avancer, tout se change sans toucher au calcul.

**a) Forme de la commande.**
  1. **Option de la commande existante** (appliqué) : `hydrobridge sonar <session> <journal>… --mosaique`
     (`--mosaic`) ; le recalage de la recette déjà écrite est repris, sinon fait au passage ; une seule recette par
     journal, qui reçoit la description de la mosaïque.
  2. Commande à part `hydrobridge mosaique <session> <journal>…` (exige une recette « sonar » déjà faite).
  Recommandation : 1 (un seul passage pour l'auteur, recalage et mosaïque décrits ensemble).

**b) Réglage du bras de levier** du transducteur de l'écran (avant, tribord, bas, en mètres, par rapport au point
de position GNSS de la session).
  1. **Option `--levier "a;t;b"`** (`--lever-arm`, virgule ou point décimal), sinon le bras de levier du sondeur
     du registre dont les profondeurs ont servi au recalage (l'écran qui envoie sa profondeur sur le NMEA : même
     transducteur) (appliqué).
  2. En plus, une entrée « écran » dans le registre de HydroBridge (bras de levier du transducteur de chaque
     écran), réglée dans la page web : plus besoin de l'option à chaque commande. À faire avec la page de
     post-traitement (T14g).
  Recommandation : 1 maintenant, 2 avec T14g.

**c) Pas de la mosaïque.**
  1. **Automatique** comme BathyView (portée / 400, de 0,1 à 1 m, élargi au-delà de 25 millions de pixels,
     Q46 i), **`--pixel <m>`** pour l'imposer (0,02 à 10 m) (appliqué).
  2. Toujours automatique, sans option.
  Recommandation : 1.

**d) Bras de levier inconnu** (ni option, ni sondeur du registre : écran qui n'envoie pas sa profondeur).
  1. **Nul, avec l'avertissement** « bras de levier du transducteur inconnu (--levier) : mosaïque placée au point
     de position GNSS » (appliqué) : erreur égale au bras de levier (3,5 m sur l'essai), toujours la même.
  2. Estimé sur les lignes de sens opposés (méthode de BathyView) : sur l'essai, (+5,8 ; −5,6) m pour (−3,5 ;
     −0,4) m vrais, soit 10 m d'erreur, alors que la corrélation était jugée bonne (0,38) ; utile seulement sur un
     levé en allers-retours serrés sur un fond texturé.
  3. Refuser la mosaïque sans `--levier`.
  Recommandation : 1 (option 2 possible plus tard par `--levier auto`, si l'auteur le souhaite).

**e) Noms et emplacement.**
  1. **Un GeoTIFF par journal** `<session>/sonar/<journal>[_SIMULATION].mosaique.tif`, à côté de la recette
     `<journal>[_SIMULATION].sonar.json` (appliqué) ; plusieurs journaux d'une session : plusieurs GeoTIFF, que
     BathyView assemble dans sa base d'imagerie comme toute imagerie.
  2. Un seul GeoTIFF par session `<session>/sonar/mosaique.tif`, tous journaux réunis.
  Recommandation : 1 (chaque écran a ses réglages ; la base de BathyView réunit déjà les sources ; T14e enverra
  les tuiles de chaque mosaïque).

**f) Image** : niveaux de gris 8 bits (étirement 2–98 % de la mosaïque ramené à 1–255, 0 = sans donnée), degrés
WGS84 (EPSG:4326). Décision technique, notée pour information.

**g) Textes visibles** (décidés par moi, conséquence directe de Q46 a et g) : lignes « mosaïque : navigation de
HydroBridge, bras de levier avant … m, tribord … m, bas … m (option --levier | sondeur n2k/2 du registre |
inconnu) », « mosaïque : N pings placés sur M, pixel … m, L × H pixels, route … km », « mosaïque : <fichier> » ;
repli : « recalage impossible : mosaïque placée avec la navigation du journal ». À changer si un mot ne vous convient
pas.

**Réponse de l'auteur (2026-12-09) à Q48** : oui aux recommandations — a 1 (option `--mosaique` de la commande
`sonar`), b 1 maintenant et b 2 (entrée « écran » du registre, réglée dans la page web) avec T14g, c 1 (pas
automatique, `--pixel`), d 1 (bras de levier inconnu : nul avec avertissement), e 1 (un GeoTIFF par journal) ;
f et g notés. Rien à changer dans le code (déjà appliqué).

## Q49 — 2026-12-09 — T15 : essai de BathyView et HydroBridge sur le Mac d'un testeur (§ 6.2, points 1, 3, 4 et 6)

Les trois défauts relevés dans les journaux du testeur sont corrigés dans BathyView (T15) : wxWidgets compilé sans
assertions sous macOS et Linux, `static_cast` au lieu de `dynamic_cast` vers `HostApi121`, `<api-version>1.21`
(OpenCPN 5.12 refuse le paquet, tout 5.14.x l'accepte). Nouvel essai `bathyview_symbols`, vérifié en échec sur
l'ancien plugin. HydroBridge macOS : essai `hydrobridge_macos` (architectures, dépendances, signature ad hoc,
lancement) et archive `hb-package`. Le résultat réel ne sera connu qu'après l'essai sur le Mac du testeur.

**a) Texte du guide du testeur** (anglais) : [`testeurs/macos-test-guide.md`](testeurs/macos-test-guide.md) —
import à la main dans OpenCPN 5.14.2, ne pas utiliser la flèche de téléchargement, BathyView part de zéro (nouveau
dossier de base, PersonalDepth peut rester ou être désinstallé), lancement de HydroBridge malgré Gatekeeper,
`~/Library/Logs/opencpn.log` en cas d'échec (à n'envoyer qu'à nous). Les numéros `dev.<n>` sont remplis à l'envoi.
  Recommandation : valider (ou corriger) le texte ; l'envoyer tel quel dans le corps du courriel avec les deux
  fichiers.

**b) Passer Gatekeeper** pour `hydrobridge` reçu par courriel (exécutable signé ad hoc, non notarié) :
  1. **Une commande dans Terminal** : `xattr -dr com.apple.quarantine <dossier>` après extraction, puis
     `./hydrobridge` ; le guide donne aussi le recours 2 si la commande n'est pas passée.
  2. **Réglages Système › Confidentialité et sécurité › « Ouvrir quand même »** après un premier refus, puis
     confirmer « Ouvrir » : sans commande, mais trois allers-retours entre Terminal et Réglages.
  3. **Signature Developer ID et notarisation par Apple** : aucun message, mais compte Apple Developer payant
     (99 USD par an), certificat et mot de passe d'application dans les secrets de la CI ; à décider avant une
     version publique, pas pour un essai.
  Recommandation : 1 (avec 2 en recours, comme dans le guide) ; 3 à reconsidérer à la première publication.
  Le paquet de BathyView n'est pas concerné : OpenCPN l'extrait lui-même, sans marque de quarantaine (PersonalDepth
  beta.15 était allé jusqu'au chargement sur ce Mac).

**c) Changements visibles** (pour information, déjà décidés) : OpenCPN 5.12 refuse BathyView à l'import ; la flèche
de téléchargement d'*Options › Plugins* reste inutilisable tant qu'il n'y a pas de publication ; l'archive de
HydroBridge contient l'exécutable, `LICENSE.txt`, `SOURCE.txt` (trois lignes en anglais : licence, adresse des
sources et commit, code tiers) et `third-party/` (licences de MCAP C++, CivetWeb, miniz).

**d) CI macOS** (`.github/`, à appliquer par l'auteur) :
  1. **wxWidgets 3.2.9 compilé comme celui d'OpenCPN 5.14.2** (`--disable-debug --disable-debug_flag`, nouvelle
     clé de cache) : la CI lie alors le plugin au même wxWidgets que le Mac du testeur ; un symbole absent du
     wxWidgets d'OpenCPN échoue dès l'édition de liens, en plus de l'essai `bathyview_symbols`.
  2. **Archive HydroBridge macOS** : `cmake --build build --target hb-package` et un artefact
     `hydrobridge-macos-universal` (sans lui, aucune archive HydroBridge macOS ne sort de la CI : le point e en
     dépend) ; l'artefact de BathyView ne prend plus que `dist/BathyView-*.tar.gz`.
  Recommandation : appliquer les deux (modification ci-dessous, à poser telle quelle avec
  `git apply` après avoir enregistré le bloc dans un fichier).

```diff
--- a/.github/workflows/build.yml
+++ b/.github/workflows/build.yml
@@ -131,7 +131,7 @@
     name: macOS 11+ universel (libs, HydroBridge, BathyView)
     runs-on: macos-15
     env:
-      WX_VERSION: 3.2.8   # 3.2.6 ne compile plus avec le SDK de Xcode 16.4 ; ABI 3.2 : le plugin utilise le wx d'OpenCPN
+      WX_VERSION: 3.2.9   # celui d'OpenCPN 5.14.2 (ci/macos-universal-deps.sh), compilé comme lui sans assertions (T15)
       MACOSX_DEPLOYMENT_TARGET: '11.0'
     steps:
       - uses: actions/checkout@v5
@@ -143,7 +143,7 @@
         uses: actions/cache@v5
         with:
           path: ~/wx-universal
-          key: wx-${{ env.WX_VERSION }}-universal-macos11-v1
+          key: wx-${{ env.WX_VERSION }}-universal-macos11-nodebug-v1
       - name: wxWidgets universel (arm64 + x86_64, macOS 11)
         if: steps.wxcache.outputs.cache-hit != 'true'
         run: |
@@ -156,7 +156,8 @@
             --with-macosx-version-min=11.0 --with-opengl \
             --with-libpng=builtin --with-libjpeg=builtin --with-libtiff=builtin \
             --with-zlib=builtin --with-expat=builtin --with-regex=builtin \
-            --without-liblzma --disable-webview --disable-mediactrl
+            --without-liblzma --disable-webview --disable-mediactrl \
+            --disable-debug --disable-debug_flag
           make -j"$(sysctl -n hw.ncpu)"
           make install
       - name: Outil mcap (essai hydrobridge_raw)
@@ -176,10 +177,17 @@
           lipo -info build/plugins/bathyview/libBathyView_pi.dylib
           otool -L build/plugins/bathyview/libBathyView_pi.dylib
           cmake --build build --target pd-package
+          cmake --build build --target hb-package
       - uses: actions/upload-artifact@v6
         with:
           name: bathyview-darwin-wx32
-          path: dist/*.tar.gz
+          path: dist/BathyView-*.tar.gz
+          if-no-files-found: error
+      # HydroBridge pour un essai à la main sur un Mac (T15) : pas de publication
+      - uses: actions/upload-artifact@v6
+        with:
+          name: hydrobridge-macos-universal
+          path: dist/HydroBridge-*.tar.gz
           if-no-files-found: error
 
   # BathyView : VS 2022 x86, wxWidgets 32 bits et msvcp140.dll d'OpenCPN 5.14 (empreinte contrôlée, D10)
```

**e) Paquets d'essai** (sans release ni publication) : tirés des artefacts de la CI (`gh run download`) une fois la
CI verte avec d 2, rangés dans `dist/` (hors du dépôt) : `BathyView-0.1.0-dev.<n>_darwin-wx32-10-universal.tar.gz`
et `HydroBridge-0.1.0-dev.<n>_macos-universal.tar.gz`. L'envoi au testeur est fait par l'auteur.
  Recommandation : envoyer les deux fichiers et le guide au testeur, avec la consigne de ne pas les diffuser.
  État (2026-12-09) : CI verte sur toutes les plateformes, macOS compris (run 48289774246, commit `62bd6cb` ;
  73 essais macOS dont `bathyview_symbols`, `bathyview_symbols_defaut`, `bathyview_macos`, `hydrobridge_macos`).
  La première CI avait trouvé `hydrobridge` signé en partie seulement (corrigé). Paquet BathyView prêt :
  `dist/t15/BathyView-0.1.0-dev.101_darwin-wx32-10-universal.tar.gz` (`<api-version>1.21</api-version>`).
  L'archive HydroBridge macOS attend d 2.

**f) `Alire.txt`** (racine, hors suivi git : une seule ligne, l'adresse d'AnchorHold Web Viewer) : son contenu est
repris dans [`bathyview/idees.md`](bathyview/idees.md) avec les demandes du testeur.
  1. **Le supprimer.**
  2. Le garder.
  Recommandation : 1 (suppression d'un fichier local non suivi : à votre accord, § 6.2 point 6).

**Réponse de l'auteur (2026-12-09) à Q49** : oui aux recommandations — a guide validé tel quel ; b 1 (commande
`xattr` dans Terminal, « Ouvrir quand même » en recours ; signature Developer ID à reconsidérer à la première
publication) ; c noté ; d 1 et d 2 (modification de `.github/` appliquée par l'auteur) ; e envoi des deux fichiers et
du guide par l'auteur ; f `Alire.txt` déjà supprimé par l'auteur.
  État final (2026-12-09) : CI verte partout avec la modification d (run 48296427933, commit `cd8ce44`, wxWidgets
  3.2.9 sans débogage ; 73 essais macOS réussis). Paquets prêts dans `dist/t15/` (hors dépôt) :
  `BathyView-0.1.0-dev.104_darwin-wx32-10-universal.tar.gz` et `HydroBridge-0.1.0-dev.104_macos-universal.tar.gz` ;
  numéros remplis dans le guide.

## Q50 — 2026-12-09 — T14e : mosaïque du sonar latéral envoyée à BathyView en tuiles (§ 6.2, points 1, 4 et 5)

La mosaïque calculée par `hydrobridge sonar --mosaique` arrive maintenant dans BathyView sans import : HydroBridge
l'envoie en tuiles (messages `tiles`, contrat C2 v0.18), BathyView la range dans sa base d'imagerie. Essayé sur le
set T14d de HydroSim : 126 tuiles servies identiques au GeoTIFF, et dans BathyView une source identique au pixel près
à l'import du même GeoTIFF. Ce qui suit est visible ; j'ai appliqué mes recommandations pour avancer, tout se change
sans toucher au calcul. (La tâche nommait cette question Q49 ; Q49 existait déjà, pour T15.)

**a) Nom et présentation de la source dans BathyView.**
  1. **Une source d'imagerie par mosaïque** (appliqué), classe « Direct » pendant la session, nommée
     « Direct 2026-11-26 10:00 mosaïque hds.sl2 SIMULATION » (date et heure du premier ping, journal d'origine,
     SIMULATION si simulée) ; description « Mosaïque du sonar latéral de HydroBridge, session …, journal … ; pixel
     … × … m, affichage … – … niveau ». Mosaïque recalculée : la source est remplacée (même nom).
  2. Une seule source d'imagerie par session, toutes mosaïques réunies.
  Recommandation : 1 (même choix qu'un GeoTIFF par journal, Q48 e 1 ; chaque écran a ses réglages).

**b) Option de commande.**
  1. **Aucune option** (appliqué) : toute mosaïque de la session est servie ; `rejeu --servir` l'annonce au départ
     (« mosaïque servie après le rejeu : … ») et donne à la fin le nombre de tuiles envoyées.
  2. Option `--sans-mosaique` (`--no-mosaic`) de `rejeu --servir` pour ne servir que les sondes.
  Recommandation : 1 (BathyView ne la reçoit que s'il s'abonne ; 2 possible plus tard si l'envoi gêne).

**c) Moment de l'envoi.**
  1. **Service** : mosaïques de la dernière session envoyées dès qu'elles sont écrites (dossier `sonar` relu toutes
     les 5 s), puis à tout client qui se connecte ; **`rejeu --servir`** : une fois les sondes rejouées, avant la fin
     de session (appliqué).
  2. `rejeu --servir` : mosaïque envoyée dès le départ (la carte se remplit avant les sondes).
  Recommandation : 1 (ordre naturel : la mosaïque vient du post-traitement, après le levé).

**d) Fréquence et taille des lots** (contrat C2 § 8 point 14).
  1. **Au plus 64 tuiles par message** ; mosaïque calculée après coup envoyée d'un trait, aussi vite que la file du
     client reste sous 1 Mio ; plus tard, produit qui change en direct (V3) : au plus un message par seconde et par
     produit (appliqué). BathyView range ce qu'il reçoit au plus toutes les 2 s, tout de suite au dernier lot.
  2. Un message par seconde dans tous les cas (126 tuiles : 2 s au lieu d'un trait).
  Recommandation : 1.

**e) Transport zlib** (contrat C2 § 8 point 18). Mesures sur PC (mosaïque du set T14d, 4 729 × 1 678 pixels à
0,10 m, 126 tuiles au niveau 20) : 7,88 Mio bruts → 3,56 Mio compressés (rapport 2,2 : une mosaïque est bruitée) ;
découpage et compression 0,40 s ; envoi et réception en boucle locale 0,06 s ; décompression 0,03 s.
  1. **Garder zlib** (appliqué) : la compression est faite une fois par version de la mosaïque ; à 10 Mbit/s
     (Wi-Fi faible), 3,6 Mio passent en 3 s environ contre 6,6 s sans compression.
  Reste à faire par l'auteur, quand il le pourra : lancer `rejeu --servir` sur un **Raspberry Pi 4** avec BathyView
  sur un autre ordinateur **en Wi-Fi**, et me donner les lignes « mosaïque servie… » et « tuiles envoyées… » et le
  temps d'apparition de la mosaïque dans BathyView. Point 18 rouvert si la compression y dépasse quelques secondes.
  Recommandation : 1, mesure sur le Raspberry Pi à faire.

**f) Faux « fond » à l'import d'une mosaïque de HydroBridge** (constaté en T14e). L'import d'imagerie de BathyView
prend pour un fond uniforme à retirer toute valeur qui couvre plus du quart du bord de l'image ; sur la mosaïque du
set T14d, le niveau 1 (le plus sombre) l'est, et ses pixels sont retirés à l'import. Les tuiles reçues, elles,
gardent toutes les valeurs (0 seul = absent).
  1. **Laisser ainsi** (appliqué) : l'envoi direct est juste ; l'import garde sa règle, utile pour les GeoTIFF
     extérieurs à fond noir ou blanc.
  2. À l'import, ne pas chercher de fond quand le GeoTIFF déclare une valeur sans donnée (`GDAL_NODATA`, ce que
     HydroBridge écrit) : import et envoi donnent alors la même chose.
  Recommandation : 2 (petit changement de BathyView, que je ferai si vous l'acceptez).

**g) Conversion avec la session.** Quand la session « Direct » est convertie en source normale (bouton existant),
ses mosaïques deviennent aussi des sources normales (classe « HydroBridge », même nom sans « Direct »). Aucun
nouveau bouton.
  Recommandation : garder ainsi.

**h) Textes visibles ajoutés** (décidés par moi) : HydroBridge « mosaïque servie après le rejeu : <fichier>, N
tuiles au niveau Z (… Mio compressés) », « tuiles envoyées : M messages, N tuiles, … octets compressés », « mosaïque
servie à BathyView : <fichier>, N tuiles au niveau Z » (journal du service) ; BathyView « mosaïque », la description du point a, « Direct : imagerie »
et « Direct : conversion de l'imagerie » (nom du travail en cours sur la base). Anglais et russe faits. À changer si un mot ne vous
convient pas.

**Réponse de l'auteur (2026-12-09) à Q50** : oui aux recommandations — a 1, b 1, c 1, d 1, e 1 (mesure sur
Raspberry Pi 4 en Wi-Fi à faire par l'auteur), **f 2** (l'import ne cherche pas de fond quand le GeoTIFF déclare
une valeur sans donnée : à faire au début de T14f), g gardé, h noté. Rien d'autre à changer.

## Q51 — 2026-12-09 — T14f : sondes des journaux d'écran et couches « Intensité du fond » / « Dureté du fond » (§ 6.2, points 1 et 4)

`hydrobridge sonar --sondes` fait maintenant des sondes avec les attributs de fond (`bi`, `e1`, `e2`) à partir d'un
journal `.sl2` / `.sl3`, les écrit dans un `.hbj` et les sert à BathyView, qui en tire deux couches d'imagerie
(Q46 c 1, normalisation Q46 d 1). Sur le set de nature du fond de HydroSim (vase / roche), corrélation avec la dureté
vraie : **0,94 (`bi`) et 0,95 (`e1`) sur la voie primaire**, 0,78 (`bi`) sur la DownScan ; vase et roche séparées
de 5 à 6 écarts-types sur la voie primaire. Ce qui suit est visible ; j'ai appliqué mes recommandations pour avancer,
tout se change sans toucher au calcul.

**a) Forme de la commande.**
  1. **Option `--sondes` (`--soundings`) de `hydrobridge sonar`** (appliqué), combinable avec `--mosaique` et
     `--levier` ; résultat `<session>\sonar\<journal>[_SIMULATION].sondes.hbj` ; remplacé seulement avec
     `--remplacer`.
  2. Commande à part `hydrobridge attributs`.
  Recommandation : 1 (même recalage, même navigation, même recette que la mosaïque).

**b) Noms des couches dans BathyView.** Deux couches d'imagerie **par flux** (un journal, une voie) :
  « Direct 2026-11-26 10:00 intensité du fond hds.sl2/0 200 kHz SIMULATION » et « … dureté du fond … » ; à l'import
  du `.hbj` ou à la conversion de la session : classe « HydroBridge », même nom sans « Direct ». Le capteur
  `<journal>/<voie>` n'est pas traduit (c'est un nom de fichier et un numéro).
  1. **Ainsi** (appliqué).
  2. Nom de voie en clair (« primaire », « DownScan ») au lieu du numéro.
  Recommandation : 1 pour l'instant ; 2 si les numéros gênent (petit changement).

**c) Texte d'information de la couche** (description de la source) : « Intensité du fond (bi) de la session
HydroBridge …, flux … ; moyenne de … sondes par mailles de 2,0 m (… mailles), affichage … – … dB ; valeurs
relatives, à comparer pour un même sondeur et une même voie ».
  Recommandation : garder ainsi.

**d) Palette.**
  1. **Palette de l'imagerie de BathyView** (appliqué), étirement 2 – 98 % propre à chaque couche.
  2. Palette à part pour la dureté (du bleu, meuble, au rouge, dur), avec sa légende.
  Recommandation : 1 maintenant ; 2 avec la légende de l'imagerie si vous la voulez (à décider avec l'interface).

**e) Maille de la grille : 2 m** (appliqué). Une sonde par ping sur une empreinte de quelques mètres : plus fin
laisse des trous entre les passages, plus gros efface les petites zones. Recommandation : 2 m, réglage plus tard si
besoin.

**f) Dureté affichée en dB** (10·log10 `e1`, appliqué) : `e1` va de 1e-4 à 0,5 ; en dB l'étirement reste lisible.
Recommandation : garder ainsi.

**g) Pas de couche `e2`** (appliqué) : le second écho n'est dans l'échelle de l'écran qu'en eau peu profonde (sur
HydroSim, 39 pings sur 615) ; `e2` reste dans le `.hbj` et les messages. Recommandation : pas de couche tant que
l'échelle ne le permet pas.

**h) Sondes des journaux aussi dans la bathymétrie.** BathyView range ces sondes comme toutes les sondes de la
session (source « Direct » de profondeurs) : si le même sondeur envoyait déjà sa profondeur en NMEA, les profondeurs
sont **en double** (même fond, deux flux).
  1. **Ainsi** (appliqué) : le flux du journal est un capteur à part, qu'on peut retirer ou ne pas convertir.
  2. BathyView ne range des flux 3000 à 4095 que les attributs (pas de profondeurs).
  Recommandation : 1 (la position du journal recalée est meilleure que celle du NMEA de l'écran) ; 2 si le
  doublon gêne.

**i) Immersion du transducteur.** Prise du sondeur du registre qui a servi au recalage ; inconnue : profondeurs sous
le transducteur, sondes douteuses, avertissement.
  1. **Ainsi** (appliqué).
  2. Ajouter plus tard `--immersion <m>`, comme `--levier`.
  Recommandation : 1, puis 2 avec l'entrée « écran » du registre (T14g, Q48).

**Réponse de l'auteur (2026-12-09) à Q51** : oui aux recommandations — a 1, b 1, c gardé, d 1, e 2 m, f gardé, g pas
de couche `e2`, h 1, i 1 (`--immersion` plus tard avec l'entrée « écran » du registre, T14g). Rien à changer.

## Q52 — 2026-12-10 — T14g : échogramme en relecture, écrans du registre, `--immersion` (§ 6.2, points 1, 4 et 5)

La page de HydroBridge a un onglet **« Échogramme »** (Q46 b 1) : les journaux `.sl2` / `.sl3` relus par
`hydrobridge sonar` s'y affichent en bandes empilées, avec un curseur qui donne l'heure GNSS recalée, la position
(navigation de HydroBridge), la profondeur, la fréquence et la portée. Les réglages ont une section **« Écrans »**
(Q48, Q51 i) que `hydrobridge sonar` prend avant le sondeur du registre ; nouvelle option **`--immersion`**.
Mesures (PC, journal HydroSim de 3 min 25, 615 pings par voie) : un écran de 1600 × 300 pixels se rend en 9 ms
(journal entier) ou 2 ms (10 s), PNG compris en 20 ms ; image de 15 à 145 Ko. Ce qui suit est visible ; j'ai
appliqué mes recommandations pour avancer.

**a) Place du panneau.** Onglet « Échogramme » entre « État » et « Réglages » (adresse `#echogram`, favori possible
sur la tablette).
  1. **Ainsi** (appliqué).
  2. Page à part (`/echogramme`), hors des onglets.
  Recommandation : 1.

**b) Bandes.** Une bande par voie présente, de haut en bas : primaire, secondaire, DownScan (180 pixels, profondeur
sous le transducteur de 0 à la portée du journal), puis le latéral (240 pixels, **bâbord en haut, tribord en bas**,
distance de −portée à +portée ; voies 3 / 4 séparées : 140 pixels chacune). Nom et fréquence en haut à gauche,
graduations à droite (haut, milieu, bas). Vue de départ : le journal entier s'il dure moins de 5 min, sinon ses
5 premières minutes.
  Recommandation : garder ainsi.

**c) Palettes.** Rendues par HydroBridge (le navigateur ne fait que placer l'image) :
  1. **Ambre** par défaut (noir → brun → orange → jaune pâle), **gris** au choix (retenu par l'appareil) ; en mode
     nuit, **rouge sur noir** sans choix (le bouton « Nuit » est suivi). Sans donnée : gris bleuté (nuit : noir).
     Fond de l'écran : trait plein cyan (nuit : rouge vif) ; fond lu sur l'image : pointillé vert (ambre) ou
     magenta (gris), rouge en nuit ; case « Fonds » pour les ôter.
  2. Palette « Lowrance » (bleu → jaune → rouge).
  Recommandation : 1 ; 2 si vous voulez retrouver l'aspect de l'écran (palette à ajouter, rien d'autre ne change).

**d) Commandes.** Glisser sur une bande : avancer ou reculer ; molette ou pincement : zoom autour du pointeur ;
flèches ← → : un écran ; touches + / − : zoom ; boutons ◀ − + « Tout » ▶ ; barre de temps du journal entier sous
les bandes (fenêtre visible en bleu, glisser ; un clic hors de la fenêtre la centre). Zoom limité à 20 pings
(et 1 s) par écran.
  Recommandation : garder ainsi.

**e) Curseur.** Un clic sans glisser pose un trait vertical sur toutes les bandes ; dessous : heure (GNSS recalée,
au milliseconde ; sinon heure du journal), position (« navigation de HydroBridge, transducteur » si le bras de levier
est connu, sinon « point de position GNSS » ; « position du journal » tant que la navigation de la session est en
lecture ou si la recette n'a pas de recalage), profondeur de l'écran et fond lu sur l'image, fréquence, portée et
nombre d'échantillons, numéro du ping.
  Recommandation : garder ainsi.

**f) Accès.** Journaux, curseur et images sont en **lecture libre**, comme `fetch` : un appareil non appairé du
réseau du bord voit les journaux relus et les positions. Rien ne se commande ni ne s'écrit par là.
  1. **Lecture libre** (appliqué), comme le reste de l'état.
  2. Appareils appairés seulement.
  Recommandation : 1 (même règle que le direct, Q24) ; 2 si les journaux sont plus privés que la trace.

**g) Section « Écrans » des réglages** (après « Sondeurs ») : par écran, nom (1 à 40 caractères), sondeur par lequel
il envoie sa profondeur (facultatif, par exemple `n2k/2`), immersion, bras de levier avant / tribord / dessous ;
**case vide = inconnu** (rien n'est pris pour 0). Changer les écrans pendant un enregistrement ne coupe pas la session.
  Recommandation : garder ainsi.

**h) Choix du transducteur par `hydrobridge sonar`.** Écran : `--ecran <nom>`, sinon celui lié au sondeur du
recalage, sinon le seul écran du registre. Écrans pris au registre du brut de la session, sinon au fichier de
configuration (celui de `--config`, sinon celui de cette machine). Bras de levier : `--levier`, sinon l'écran, sinon
le sondeur du registre qui a servi au recalage, sinon nul (avertissement). Immersion : `--immersion`, sinon l'écran,
sinon ce sondeur, sinon inconnue (avertissement). Un écran choisi sans bras de levier ni immersion **reprend ceux du
sondeur du recalage** ; la sortie et la recette disent toujours d'où vient chaque valeur.
  1. **Ainsi** (appliqué).
  2. Écran choisi sans valeur : rien n'est repris du sondeur (inconnu, avertissement).
  Recommandation : 1 (le sondeur du recalage est d'ordinaire le même transducteur) ; 2 si vous avez deux écrans
  sur des transducteurs différents.

**i) Options.** `--immersion <m>` (anglais `--draft`), avec `--sondes` seulement, de 0 à 50 m, virgule ou point ;
`--ecran <nom>` (`--écran`, anglais `--display`), avec `--mosaique` ou `--sondes`. Mal employées : code 2.
  Recommandation : garder ainsi.

**j) Chemin du journal dans la recette.** La recette 0.4 garde le chemin complet du journal (`log.path`) pour que
la page le retrouve après un redémarrage ; il contient le nom du compte (`C:\Users\…`). La recette reste dans la
session, sur cette machine ; elle n'est envoyée nulle part.
  Recommandation : garder ainsi.

**k) Curseur sur la carte de BathyView** (conception § 13 point 7) : **proposé, pas fait.** Un message `cursor`
(heure GNSS, position) de HydroBridge vers BathyView montrerait sur la carte l'endroit du curseur, et l'inverse
(clic sur la carte → ping le plus proche). Recommandation : à faire avec la suite de la V2, si vous le voulez.

**Réponse de l'auteur (2026-12-10) à Q52** : oui aux recommandations — a 1, b gardé, c 1, d gardé, e gardé, f 1
(lecture libre), g gardé, h 1, i gardé, j gardé, k curseur partagé à faire avec la suite de la V2. Rien à changer.

## Q53 — 2026-12-10 — T16 : curseur partagé entre l'échogramme de HydroBridge et la carte de BathyView (§ 6.2, points 1, 4 et 5)

Le curseur de l'onglet « Échogramme » (Q52 e) apparaît maintenant sur la carte de BathyView, et un clic droit sur la
carte place le curseur de l'échogramme sur le ping le plus proche (contrat C2 v0.20 : messages `cursor` et
`cursor_at`). Mesures (PC, HydroBridge et client sur la même machine, journal HydroSim de 615 pings) : clic dans la
page → curseur reçu par le client de la carte **1,0 ms** ; demande de la carte → réponse **0,8 à 1,3 ms**, curseur
reçu par la page 1,3 ms ; route d'un journal calculée en 0,1 ms. À ce délai s'ajoute le redessin d'OpenCPN (minuteur
de BathyView : 250 ms au plus). Ce qui suit est visible ; j'ai appliqué mes recommandations pour avancer, tout se
change sans toucher aux messages.

**a) Forme du curseur sur la carte.**
  1. **Cercle (rayon 9 pixels) et croix magenta à halo blanc** au ping, étiquette sur fond sombre à sa droite :
     « Échogramme 10:01:45 UTC · 12,4 m » ; heure du journal s'il n'y a pas de recalage (« 10:01:45 (heure du
     journal) ») ; « · position du journal » si la navigation de HydroBridge n'a pas servi ; « · SIMULATION » si le
     journal est simulé (appliqué). Le magenta ne se confond ni avec les palettes de profondeur ni avec l'imagerie.
  2. Comme 1, plus un trait court dans le sens de la route.
  3. Simple point, sans étiquette.
  Recommandation : 1.

**b) Depuis la carte : outil ou menu.**
  1. **Entrée du menu du clic droit « Échogramme : ping le plus proche »**, visible seulement quand BathyView est
     connecté à HydroBridge (appliqué). Rayon de recherche : 24 pixels à l'échelle de la carte, de 2 à 2 000 m.
  2. Bouton « curseur » dans la barre d'outils, puis clic gauche sur la carte.
  3. Clic gauche avec une touche (Maj + clic).
  Recommandation : 1 (rien de nouveau dans la barre d'outils, pas de conflit avec les clics d'OpenCPN).

**c) Comportement de la page de l'échogramme.**
  1. **Un curseur venu de la carte est suivi** si l'onglet « Échogramme » est ouvert : session et journal choisis
     si besoin, vue centrée sur le ping (largeur de la vue gardée), curseur posé, ligne « Carte : ping le plus proche
     du point choisi dans BathyView, à 2,0 m » ; onglet fermé : gardé et appliqué à la prochaine ouverture de
     l'onglet (la page ne change pas d'onglet d'elle-même). Les curseurs posés par **d'autres pages** sont ignorés
     (deux personnes ne se disputent pas la vue). Bouton **« Retirer le curseur »** sous l'encadré : retire le
     curseur partout (carte comprise) (appliqué).
  2. La page suit aussi les curseurs des autres pages.
  3. La page passe d'elle-même à l'onglet « Échogramme » quand la carte demande un ping.
  Recommandation : 1.

**d) La carte suit-elle le curseur ?**
  1. **Non** : la carte ne se déplace jamais ; si le ping est hors de l'écran, le marqueur n'est simplement pas vu
     (appliqué).
  2. Carte recentrée quand le ping est hors de l'écran.
  3. Réglage « Centrer la carte sur le curseur de l'échogramme ».
  Recommandation : 1 (on peut naviguer avec OpenCPN pendant qu'un équipier relit l'échogramme) ; 3 si vous relisez
  surtout seul, à terre.

**e) Accès.**
  1. **Lecture libre**, comme l'échogramme (Q52 f) et `fetch` (Q24) : tout appareil du réseau du bord peut poser,
     demander ou retirer le curseur ; rien ne se configure ni ne s'enregistre par là (appliqué).
  2. Poser et retirer le curseur réservés aux appareils appairés (BathyView devrait alors s'appairer, ce qu'il ne
     fait jamais aujourd'hui).
  Recommandation : 1.

**f) Abonnement de BathyView.**
  1. **Toujours abonné** quand le direct est activé ; pas de réglage (appliqué).
  2. Case « Curseur de l'échogramme » dans les réglages du direct de BathyView.
  Recommandation : 1 (rien ne s'affiche tant que personne ne pose de curseur).

**g) Durée du marqueur.**
  1. **Tant que la connexion dure** ; retiré par le bouton de la page, ou quand la connexion est perdue (HydroBridge
     le renvoie à la reconnexion) ; dernier curseur gardé en mémoire par HydroBridge seulement (perdu à son
     redémarrage) (appliqué).
  2. Comme 1, plus une entrée « Masquer le curseur de l'échogramme » dans le menu du clic droit de BathyView
     (masqué sur cette carte seulement).
  Recommandation : 1 ; 2 si le marqueur gêne en navigation.

**h) Réponse sans ping.** Bandeau en haut de la carte pendant 5 s : « Échogramme : aucun ping à moins de 60 m »,
« Échogramme : aucun journal relu par HydroBridge », « Échogramme : HydroBridge trop ancien pour cette demande »,
« Échogramme : HydroBridge non connecté », « Échogramme : demande refusée (…) ».
  Recommandation : garder ainsi.

**i) Textes ajoutés** (décidés par moi ; anglais et russe faits) : BathyView « Échogramme : ping le plus proche »,
l'étiquette du point a et les bandeaux du point h ; page de HydroBridge « Carte », « ping le plus proche du point
choisi dans BathyView, à {0} m », « Retirer le curseur » ; messages du service « aucun journal relu », « aucun ping à
moins de {0} m », « demande de curseur invalide ». À changer si un mot ne vous convient pas.

**j) Mode nuit.** Le marqueur et son étiquette gardent leurs couleurs de jour dans BathyView : les couleurs de nuit de
BathyView sont réservées à votre session à part (mémoire « BathyView night colors »). La page de HydroBridge suit
déjà le mode nuit (trait du curseur rouge).

**k) Raspberry Pi** (estimation, non mesuré). Le calcul d'une route est linéaire : 615 pings en 0,1 ms sur PC, donc
un journal d'une heure (≈ 50 000 pings par voie) ≈ 10 ms sur PC et 50 à 100 ms sur un Raspberry Pi 4 (5 à 10 fois
plus lent), une seule fois par journal ; ensuite la recherche ≈ 1 à 5 ms. Sur le réseau du bord en Wi-Fi, ajouter
5 à 30 ms d'aller-retour. **Première demande sur un journal jamais ouvert** : HydroBridge vérifie d'abord son
empreinte SHA-256 (comme l'onglet « Échogramme ») : environ 2 s par Go sur PC, 5 à 10 s par Go sur Raspberry Pi 4.
Reste à faire par l'auteur, quand il le pourra : relire un journal sur le Raspberry Pi et noter dans le journal
d'OpenCPN (opencpn.log) la ligne « BathyView : curseur de l'échogramme, réponse de HydroBridge en … ms ».

- **Recommandation d'ensemble** : a 1, b 1, c 1, d 1, e 1, f 1, g 1, h gardé, i noté, j session de nuit à part,
  k mesure à faire sur le Raspberry Pi.
- **Essai de l'auteur (2026-12-11, Windows)** : tout fonctionne (marqueur avec et sans OpenGL, clic droit, bandeau,
  textes anglais et russes) ; aller-retour vu par BathyView 1,9 à 3,5 ms (PC). Sous Windows, `opencpn.log` est dans
  `C:\ProgramData\opencpn\` et écrit en Windows-1252 : lire avec `Select-String … -Encoding Default`
  (Windows PowerShell 5) ou `-Encoding 1252` (PowerShell 7).

**Réponse de l'auteur (2026-12-11) à Q53** : oui aux recommandations — a 1, b 1, c 1, d 1, e 1, f 1, g 1, h gardé,
i noté, j session de nuit à part. Rien à changer. k : mesure sur Raspberry Pi reportée (pas de Raspberry Pi sous la
main pour l'instant).

## Q54 — 2026-12-11 — T17 : import d'un XYZ de plus de 2 Go, mémoire (§ 6.2, points 1, 2 et 4)

Retour d'un testeur (2026-12-11) : un XYZ de plus de 2 Go échoue après un long délai sur « Not enough Memory ».
Sa capture et ses réponses (système, import dans la base ou couche, colonnes, nombre de points) ne sont pas encore
arrivées. Ce que dit le code :
- « Not enough memory… » est l'anglais de « Mémoire insuffisante : augmenter la taille de cellule », le seul
  message de BathyView qui commence ainsi en dehors des archives 7z et du netCDF ; il venait de la lecture d'un
  fichier pour l'import (lecture entière, ou lecture par blocs au-delà de 200 Mo), sur `std::bad_alloc`.
- Les **colonnes personnalisées étaient déjà lues par blocs** (le refus de `custom` dans `IsStreamable` vise la
  vue calculée de la base, qui n'a pas de fichier) ; les grilles **ESRI ASCII** ne l'étaient pas : c'est fait.
- Défaut trouvé et corrigé : le **comblement des trous d'un levé maillé** gardait toutes les tuiles comblées en
  mémoire jusqu'à la fin de la passe ; mesure avec l'ancien code sur la grille de l'essai (XYZ de 2,14 Go) : **626 Mo** de pointe au lieu de 228 Mo,
  et davantage pour un levé maillé plus étendu ; dans le fil de la base, l'exception n'était pas attrapée
  (OpenCPN se serait fermé, sans message). Ce n'est donc pas forcément ce qu'a vu le testeur : sa capture le dira.
  Le nouveau parcours donne la même base au pixel près (empreinte comparée).
- **Couche affichée sans import** : n'existe plus dans BathyView (couches fichiers retirées, tout passe par la
  base) ; la seule couche est la vue de la base, bornée par l'écran. Rien à décider ici.
- **Mesures (Windows x86, hors d'OpenCPN)** : XYZ standard de 2,14 Gio (79 millions de sondes, grille 9190 × 9190
  à trous) importé en 107 s, **mémoire de pointe 228 Mo** ; colonnes personnalisées (point-virgule, virgule
  décimale, entête, colonne de texte) de 4,29 Gio importé en 261 s, **241 Mo** ; progression jusqu'à 100 % dans les
  deux cas ; base identique à celle d'un petit fichier découpé au début du gros (rangées communes) et identique
  entre les deux formats. Dans OpenCPN s'ajoute sa propre mémoire (cartes) : sous Windows 32 bits, 2 Go en tout.

Ce qui suit est visible ; j'ai appliqué mes recommandations, tout se change sans toucher au reste.

**a) Messages de mémoire épuisée** (anglais et russe faits) :
  - import : « Mémoire insuffisante pour importer ce fichier ; la base n'est pas modifiée. Fermer d'autres
    programmes ou des cartes, ou découper le fichier, puis réessayer » ;
  - mise en grille (vue de la base, marée FES2022) : « Mémoire insuffisante pour la mise en grille : augmenter la
    taille de cellule ou réduire la zone affichée ».
  Recommandation : garder ainsi (l'ancien « augmenter la taille de cellule » était trompeur pour un import).

**b) Seuil de l'avertissement** (fichiers lus d'un bloc seulement : GeoTIFF, TIN LandXML, traces ; mémoire estimée
avant de lire = sondes estimées sur le premier Mo × 16 octets + 200 Mo) :
  1. **600 Mo en 32 bits (OpenCPN Windows), 4 Go en 64 bits** (appliqué).
  2. 400 Mo en 32 bits (plus prudent : OpenCPN chargé de cartes laisse souvent moins de 1 Go d'un seul tenant).
  3. 1 Go en 32 bits.
  Recommandation : 1. Les fichiers texte lus par blocs ne sont jamais concernés.

**c) Fichier lu d'un bloc qui dépasse le seuil** : fenêtre tout de suite, avant toute lecture :
  « Ces fichiers ne peuvent être lus que d'un bloc, et leur lecture dépasserait la mémoire disponible pour
  BathyView : • nom : 2.31 Go, environ 85.0 millions de sondes, environ 1.47 Go de mémoire pour le lire en entier
  (limite 600 Mo). Les lire quand même ? L'import échouera probablement (sans danger pour la base). « Non » : ces
  fichiers sont laissés de côté, les autres sont importés. Conseil : découper le fichier, ou l'enregistrer en XYZ
  texte (lu par blocs, sans limite de taille). » — boutons Oui / **Non** (par défaut).
  1. **Avertir avec ce choix** (appliqué).
  2. Refuser sans choix.
  3. Ne rien dire (ancien comportement : échec après la lecture).
  Recommandation : 1 (l'estimation peut se tromper ; un échec ne touche plus ni OpenCPN ni la base).

**d) Taille des blocs** : inchangée (au-delà de 200 Mo de texte, blocs de 4 millions de sondes) : 228–241 Mo de
pointe mesurés.
  1. **Garder** (appliqué).
  2. Blocs de 1 million de sondes en 32 bits : pointe estimée vers 130 Mo (non mesuré), import un peu plus lent.
  Recommandation : 1 ; 2 si la capture du testeur montre un échec pendant la lecture par blocs dans OpenCPN.

**e) Paquet d'essai et phrase pour le testeur** (envoi par vous) : paquets BathyView **`dev.122`** de la CI verte (run
48763467788), prêts dans `dist/t17/` (hors dépôt) : Windows `BathyView-0.1.0-dev.122_msvc-wx32-10.tar.gz`, macOS
`…_darwin-wx32-10-universal.tar.gz`, Debian / Raspberry Pi OS (x86_64, arm64, armhf) ; à choisir selon son système,
importés par *Options › Plugins › Importer*. Phrase proposée (anglais) :
  « Please try again with this test build: import the same XYZ file into the database (Data management ›
  Import). BathyView now reads files over 200 MB in blocks and should stay around 250 MB of memory whatever the
  size; progress should go to 100 %. If it still fails, please send the exact message, your system and OpenCPN
  version, the import settings (column format) and how many points the file has. »
  En français : « Merci de réessayer avec ce paquet d'essai : importer le même XYZ dans la base (Gestion des
  données › Importer). Au-delà de 200 Mo, BathyView lit maintenant le fichier par blocs et devrait rester vers
  250 Mo de mémoire quelle que soit sa taille, progression jusqu'à 100 %. En cas d'échec, envoyer le message exact,
  le système et la version d'OpenCPN, le format des colonnes et le nombre de points. »

- **Recommandation d'ensemble** : a gardé, b 1, c 1, d 1, e envoi du paquet et de la phrase.

**Réponse de l'auteur (2026-12-11) à Q54** : oui aux recommandations — a gardé, b 1 (600 Mo en 32 bits, 4 Go en 64 bits),
c 1 (avertissement avec choix, « Non » par défaut), d 1 (blocs inchangés), e envoi des paquets `dev.122` et de la
phrase au testeur par l'auteur. Rien à changer.

## Q55 — 2026-12-11 — T18 : données de Nouvelle-Zélande (LINZ) : marée et NZGeoid2016 (§ 6.2, points 1, 3, 4 et 5)

Demande de l'auteur : intégrer, comme pour la France, les données ouvertes de LINZ promises au testeur
néo-zélandais : prédictions de marée des ports principaux et différences des ports secondaires (réduction des sondes
au zéro des cartes local), NZGeoid2016 (hauteurs GNSS / RTK).

Ce que j'ai pu vérifier : les pages de LINZ (linz.govt.nz, geodesy.linz.govt.nz) refusent toute lecture automatique
(erreur 403) ; je n'ai pas pu lire le format des fichiers CSV de marée, ni la licence exacte, ni les niveaux de marée
des ports. D'après les résultats de recherche : prédictions des ports principaux en **CSV par port et par année**
(heures et hauteurs des pleines et basses mers au zéro des cartes) ; ports secondaires en **PDF seulement**
(différences d'heure et rapport de marnage) ; NZGeoid2016 publié par LINZ sur GitHub
(`linz/New-Zealand-Quasigeoid-2016-various-formats`, dont `NZGeoid2016.gtx`, 15 Mo) et par PROJ (`nz_linz`).

Ce que ferait BathyView (proposition) :
- **Marée** : nouvelle source « Prédictions LINZ » à côté de REFMAR et NOAA CO-OPS : le CSV annuel du port est
  téléchargé, la hauteur entre pleine et basse mer est calculée par la méthode recommandée par LINZ (courbe en
  cosinus, à confirmer), puis appliquée à l'heure de chaque sonde comme les hauteurs d'eau observées ; port
  secondaire : heures et hauteurs déduites du port principal par ses différences.
- **NZGeoid2016** : entrée du catalogue des données externes (téléchargement depuis le GitHub de LINZ, empreinte
  SHA-256), convertie en surface. Le géoïde donne NZVD2016 au-dessus de l'ellipsoïde ; pour passer d'une hauteur
  RTK au zéro des cartes, il faut en plus **le zéro des cartes par rapport à NZVD2016 à chaque port** (niveaux de
  marée publiés par LINZ, à confirmer) ; entre les ports, interpolation à définir.

**a) Calendrier.**
  1. **Envoyer tout de suite au testeur le paquet `dev.122`** (correction de la mémoire, indépendante), en lui
     annonçant les données LINZ dans un paquet suivant.
  2. Attendre T18 pour lui envoyer un seul paquet.
  Recommandation : 1 (T18 demande plusieurs jours et des informations de LINZ que je ne peux pas lire seul).

**b) Ports secondaires** (PDF seulement) :
  1. **Table des différences recopiée une fois dans le catalogue** (fichier JSON mis à jour sans nouvelle version
     du plugin), avec citation de LINZ ; vérification croisée sur quelques ports.
  2. Ports principaux seulement dans un premier temps.
  Recommandation : 2 d'abord, 1 ensuite si le testeur travaille près d'un port secondaire.

**c) Zéro des cartes et RTK** : 
  1. **Décalage zéro des cartes / NZVD2016 du port le plus proche** (constant autour du port, distance affichée).
  2. Surface interpolée entre les ports (plus lisse, moins sûre loin des côtes).
  3. NZGeoid2016 seul, hauteurs ramenées à NZVD2016 (pas au zéro des cartes).
  Recommandation : 1, si LINZ publie ces décalages ; sinon 3 en attendant.

**d) À me fournir** (copier-coller depuis un navigateur, ou fichiers enregistrés hors du dépôt) : un CSV de
prédictions (Auckland, 2026) et l'adresse de son lien ; la page des niveaux de marée des ports principaux
(« standard port tidal levels ») ; la page des ports secondaires (une page PDF suffit) ; la licence et la phrase
d'attribution demandée par LINZ. À vérifier aussi : le téléchargement du CSV depuis BathyView (un serveur qui refuse
les lectures automatiques pourrait refuser le plugin) ; je l'essaierai dès que j'aurai l'adresse.

**e) Textes et place dans l'interface** : groupe « Nouvelle-Zélande » dans *Données externes* (comme « France »),
source de marée « Prédictions LINZ (port) » dans l'onglet *Marée* et à l'import ; textes proposés avec T18.
  Recommandation : ainsi.

**Réponse de l'auteur (2026-12-11) à Q55** : développement reporté (T18, plus tard) ; a 1 : le paquet `dev.122` part
tout de suite au testeur, les données LINZ suivront. b à e restent ouverts jusqu'à la reprise de T18.


## Q56 — 2026-12-11 — T19 : V3 de HydroBridge (mosaïque en direct, sonars ouverts, contacts, formats, exports) (§ 6.2, points 1, 2, 4 et 5)

Plan et découpage : `docs/hydrobridge/taches/T19-v3.md` (la consigne disait T17 / Q54, numéros déjà pris). Première
étape faite, sans rien de visible : **T19a**, mosaïque calculée au fil des pings dans `libs/sonar`. Les questions
ci-dessous décident des étapes suivantes ; rien n'est appliqué tant qu'elles ne sont pas tranchées (T19a n'a ni
texte ni réglage).

Mesures de T19a (journal HydroSim du set aux cibles, latéral ± 40 m, 5 pings/s, pas 0,10 m) : écart à la mosaïque
de post-traitement, en niveaux de gris 0 à 255, sur toute sa zone. Avec 150 pings passés et aucun ping suivant :
écart moyen **9,6**, médian 6, 95 % des pixels à moins de **32** ; corrélation 0,95. Un ping apparaît **13 pings**
après sa réception (2,6 s à 5 pings/s, environ 1 s à 15 pings/s). Calcul : **0,5 ms par ping** sur PC, estimé
**2,5 à 4 ms sur un Raspberry Pi 4**, soit moins de 6 % d'un cœur à 15 pings/s. Les écarts se concentrent après les
demi-tours : la fenêtre passée garde alors la ligne précédente.

**a) Mosaïque en direct : compromis entre retard et fidélité.**
  1. **Fenêtre passée seulement** (150 pings) : retard de 13 pings, écart moyen 9,6.
  2. Fenêtre passée + 25 pings suivants : retard de 37 pings (7 s à 5 pings/s, 2,5 s à 15 pings/s), écart moyen 7,9.
  3. Fenêtre passée + 50 pings suivants : retard de 62 pings, écart moyen 6,7.
  Dans tous les cas, la mosaïque en direct est **provisoire** : à la fin du levé, `hydrobridge sonar --mosaique`
  (égalisation symétrique, navigation recalée) la remplace dans BathyView (même produit, `rev` changé).
  Recommandation : 1 (on voit ce qui passe sous le bateau ; la qualité vient du post-traitement).

**b) Quand les tuiles partent vers BathyView.**
  1. **Toutes les tuiles changées, au plus une fois par seconde** : la fauchée s'affiche en continu ; une tuile
     peut être renvoyée plusieurs fois (la dernière remplace la précédente dans la base de BathyView).
  2. Seulement les tuiles **réglées**, que plus aucun ping ne touche depuis 100 pings (7 à 20 s) : moins
     d'envois, mais la fauchée apparaît avec ce retard.
  Recommandation : 1 (le débit reste faible : quelques tuiles par seconde, environ 3 ms de compression par
  tuile sur PC ; à mesurer sur Raspberry Pi en T19b).

**c) Contraste de la mosaïque en direct.**
  1. **Étirement calculé sur les 300 premiers pings, puis figé** pour la session : les niveaux d'une tuile envoyée ne
     changent plus.
  2. Étirement fixe (niveaux 50 à 150 autour du niveau égalisé 100), sans attendre.
  3. Étirement recalculé en continu : toute la mosaïque est renvoyée à chaque changement (trop lourd en mer).
  Recommandation : 1.

**d) Matériel : sonars ouverts.** L'auteur a-t-il, ou compte-t-il acheter, un **Blue Robotics Ping** (sondeur, liaison
  USB-série) ou un **Cerulean Omniscan 450 SS** (sonar latéral, Ethernet) ? Et un Raspberry Pi (4 ou 5) pour
  mesurer les temps ?
  1. **Pas de matériel pour l'instant** : tout se fait sur HydroSim (flux simulé du protocole Ping, demande HS-1) ;
     essais réels plus tard, chez l'auteur ou un testeur.
  2. Achat d'un Ping (le moins cher) pour valider le décodeur.
  3. Achat d'un Omniscan 450 SS (le seul des deux qui donne une mosaïque).
  Recommandation : 1, puis 2 ou 3 seulement si un testeur n'en a pas.

**e) Ordre des sonars ouverts.**
  1. **Protocole commun et les deux appareils dans la même étape (T19c)**, mosaïque en direct de l'Omniscan en
     T19d.
  2. Ping seul d'abord (sondes en direct), Omniscan ensuite.
  Recommandation : 1 (même trame ; l'Omniscan est la raison de la mosaïque en direct).

**f) Contacts : où on les repère et qui les valide.**
  1. **Dans la page de HydroBridge** : clic droit sur l'échogramme (voie latérale) → « Contact ici » (type : épave,
     roche, structure, autre ; nom ; note) ; taille estimée par l'ombre et vignette tirée de la mosaïque ;
     envoyés à BathyView (`contacts`), qui les affiche (symbole par type, étiquette) et où l'utilisateur les valide
     ou les rejette (sa surcouche, D8) ; export GPX.
  2. Comme 1, plus un repérage depuis la carte de BathyView (clic droit sur la mosaïque → contact demandé à
     HydroBridge).
  3. Détection automatique proposée (état « proposé »), validée par l'opérateur.
  Recommandation : 1 maintenant, 2 ensuite, 3 avec la classification (T19i).

**g) Exports recherche et partage.**
  1. **Fichiers seulement** : sondes et attributs en CSV (colonnes du `.hbj`), mosaïques en GeoTIFF (existant),
     contacts en GPX et GeoJSON, recette en JSON ; **CSB de l'OHI** écrit en fichier, jamais envoyé par HydroBridge
     (l'utilisateur choisit de le transmettre).
  2. Comme 1, plus le format Parquet (bibliothèque tierce lourde, Apache Arrow, ou écrivain propre).
  3. Comme 1, plus un envoi direct au DCDB de l'OHI depuis HydroBridge.
  Recommandation : 1 (aucune donnée ne part sans un geste de l'utilisateur ; Parquet si un chercheur le demande).

**h) Classification des fonds (T19i).**
  1. **Plus tard**, après les contacts : classes non supervisées tirées de `bi`, `e1`, `e2` et de la texture de la
     mosaïque, nommées par l'utilisateur ; méthode de PINGMapper (licence MIT) comme référence.
  2. Classes supervisées apprises sur des prélèvements de l'utilisateur.
  3. Pas de classification dans OpenBathy (laissée à BathyCleanAI ou à d'autres outils).
  Recommandation : 1.

**i) Autres journaux.**
  1. **Humminbird et Garmin (T19f) après les sonars ouverts**, XTF / JSF ensuite (T19g).
  2. Humminbird et Garmin **avant** les sonars ouverts (beaucoup de plaisanciers les ont ; essais déjà possibles
     sur HydroSim).
  Et : l'import direct de ces journaux dans BathyView (sans HydroBridge, comme les `.sl2` aujourd'hui) est-il voulu ?
  Recommandation : 2 pour l'ordre (aucun matériel ni prérequis HydroSim), import direct dans BathyView oui, comme les
  `.sl2`. Fichiers d'essai réels dans le dépôt public : non, sauf accord écrit (vie privée), comme en Q46 e.

**j) Demandes pour HydroSim** (faites par l'auteur dans une session à part, sur HydroSim ; rien n'y est changé par
  OpenBathy) :
  - **HS-1, avant T19c / T19d** : appareils simulés « Ping » (sondeur : distance et profil) et « Omniscan 450 SS »
    (deux bords, profils mono, réglages), qui émettent le protocole Ping (trames `BR`, somme de contrôle) au rythme
    des pings sur série virtuelle, UDP et TCP ; vérité habituelle (`truth_nav`, `truth_depth`, `truth_sidescan`,
    `truth_targets`) ; enregistrement fichier des octets émis ; un set qui passe sur les cibles de `essai_cibles_sl`.
  - **HS-2, avant T19g, facultatif** : écrivains XTF et JSF des mêmes pings que le `.sl2` d'un set.
  - Contacts : **rien à faire** (`truth_targets.csv` et `truth_sidescan.csv` suffisent).
  Recommandation : HS-1 maintenant si T19c suit T19b ; HS-2 plus tard.

**Réponse de l'auteur (2026-12-11) à Q56** : oui aux recommandations — a 1 (150 pings passés, aucun suivant ; la
mosaïque de post-traitement remplace la mosaïque en direct), b 1 (tuiles changées, au plus une fois par seconde),
c 1 (étirement des 300 premiers pings, puis figé), d 1 (pas de matériel ; HydroSim), e 1 (Ping et Omniscan ensemble
en T19c), f 1 maintenant (repérage dans la page de HydroBridge, validation dans BathyView, GPX), 2 puis 3 plus tard,
g 1 (fichiers seulement ; CSB jamais envoyé), h 1 (plus tard, non supervisée), i 2 (Humminbird et Garmin **avant**
les sonars ouverts ; import direct dans BathyView oui ; pas de fichiers réels dans le dépôt), j : HS-1 et HS-2 faits
par l'auteur dans HydroSim ; Claude dit quand les envoyer. Ordre retenu : T19b → T19f → T19c → T19d → T19e → T19g →
T19h → T19i. **HS-1** à faire avant T19c (dès maintenant, en parallèle de T19b et T19f) ; **HS-2** avant T19g.

**Note (2026-12-11) sur Q56 j — HS-1 fait dans HydroSim** (v0.9.5, session à part de l'auteur ; HydroSim lu sans
modification) : set `sets/essai_ping_cibles.json` (« Données SIMULÉES », mêmes fond, cibles, trajectoire et graine que
`essai_cibles_sl`) avec un Ping 1D 115 kHz (`distance` 1212 et `profile` 1300, 10 pings/s, UDP 127.0.0.1:9090, copie
`ping1d.bin`) et un Omniscan 450 SS (`os_ping_params` 2197 puis `os_mono_profile` 2198, voie 0 bâbord puis voie 1
tribord, 40 m, 1 000 points, 5 pings/s, TCP 127.0.0.1:51200, copie `omniscan450.bin`), position et cap en NMEA 0183
(UDP 10110, `$PHBSIM`) ; vérité `truth_nav`, `truth_depth`, `truth_sidescan`, `truth_targets`. Hypothèses de HydroSim
à garder réglables dans le décodeur (non publiées, à confirmer sur un appareil réel) : `pwr_results` en u16, voie 0 =
bâbord, `transducer_heading_deg` −90 / +90, pas de `device_information` pour l'Omniscan, ports 9090 et 51200. Le
`.sl2` du set T14d est inchangé (empreintes de non-régression identiques). **À utiliser en T19c et T19d**, pas en
T19b. HS-2 reste à faire avant T19g.

## Q57 — 2026-12-11 — T19b : mosaïque en direct sur relecture d'un journal, commande et affichage (§ 6.2, points 1 et 4)

T19b est fait (tâche T19, « T19b ») avec Q56 a 1, b 1, c 1. Pour que la mosaïque en direct puisse s'essayer (essai
`hydrobridge_sonar_live` et essai à l'œil dans BathyView), il fallait un moyen de lancer la relecture d'un journal :
**une option a été ajoutée, la plus petite possible**, à la commande qui sert déjà une session rejouée :
`hydrobridge rejeu <session> --servir [--vitesse <x>] --sonar <journal>` (aide, tables anglaise et russe,
`ligne-de-commande.md`, `command-line.md`). Rien d'autre n'est visible (ni page web, ni réglage, ni texte dans
BathyView). Elle peut être retirée ou renommée sans rien casser. Les choix ci-dessous ne sont **pas appliqués**.

Mesures (journal HydroSim du set T14d, ± 40 m, 5 pings/s, pas 0,10 m ; PC, MSVC x64) : un ping apparaît dans
BathyView **3,2 s en moyenne** après son heure (3,8 s au plus) : 2,6 s de placement (13 pings), 0,5 s d'attente de
l'envoi suivant, 0,07 s de calcul et de transit ; **5,9 tuiles par seconde, 141 Kio/s** (environ 1,2 Mbit/s) ; chaque
tuile est envoyée 20 fois en moyenne pendant qu'elle se remplit ; compression 2,7 ms par tuile ; rien n'est envoyé
pendant la première minute (contraste calculé sur les 300 premiers pings, Q56 c 1).

**a) Forme de la commande.**
  1. **Garder `rejeu --servir --sonar <journal>`** (un journal par option, répétable) : on choisit ce qu'on relit.
  2. Sans option : `rejeu --servir` relit en direct tous les journaux de la session qui ont une recette « sonar »
     (déjà recalés), au lieu d'envoyer leur mosaïque de post-traitement à la fin.
  3. Les deux : 2 par défaut, `--sonar` pour un journal sans recette.
  Recommandation : 1 (le cas courant reste la mosaïque de post-traitement, plus fidèle ; la relecture en direct sert
  surtout à essayer et à montrer).

**b) Débit sur le réseau du bord.** 1,2 Mbit/s par mosaïque en direct à 5 pings/s (davantage à 15 pings/s ou avec un
  pas plus fin) : sans souci en filaire ou en Wi-Fi local ; lourd pour une liaison lente (radio, 4G partagée).
  1. **Tel quel** (une fois par seconde, Q56 b 1).
  2. Cadence réglable (1 à 10 s) dans la configuration, sans page.
  3. Envoyer seulement les tuiles réglées (Q56 b 2) quand la file d'un client dépasse un seuil (client lent).
  Recommandation : 1 maintenant ; 2 si un testeur sur liaison lente le demande.

**c) Affichage dans BathyView.** La mosaïque en direct apparaît comme toute mosaïque de la session (source « Direct
  … mosaïque hds.sl2 », marquée SIMULATION si besoin), puis la mosaïque de post-traitement la remplace sous le même
  nom.
  1. **Rien de plus** (le groupe « Direct » dit déjà que la source est provisoire).
  2. Mention « (en cours) » dans le nom de la source tant que `final` n'est pas reçu (texte nouveau de BathyView, tables
     anglaise et russe).
  Recommandation : 1.

**d) Page de HydroBridge.** La page ne montre pas encore la mosaïque en direct (état : pings, tuiles, débit).
  1. **Plus tard, en T19d** (sonars ouverts : la mosaïque en direct sert alors pendant un vrai levé), une ligne d'état
     dans l'onglet « Échogramme » ou « État ».
  2. Maintenant.
  Recommandation : 1.

**Ajout (2026-12-11, après le premier essai à l'œil de l'auteur : « rien ne se passe dans OpenCPN »).** Les tuiles
sont bien arrivées : la base de BathyView contient trois sources « Direct 2026-11-26 10:01 mosaïque hds.sl2
SIMULATION » (une par rejeu, 189 à 197 tuiles chacune, port de Brest, 48,3790 – 48,3805 N, 4,4928 – 4,4864 W). Deux
causes, antérieures à T19b, rendent l'essai invisible :

**e) Ordre des sources en direct dans BathyView.** Chaque rejeu servi est une nouvelle session (nouvel UUID), donc une
  nouvelle source ; comme toute source nouvelle (règle de l'import), elle est rangée **en dernier** (rang max + 1) :
  la mosaïque d'un deuxième rejeu se construit **sous** celle du premier, déjà complète, et ne se voit pas.
  1. **Une source « Direct » nouvelle est rangée en tête** (les données du levé en cours sont celles qu'on regarde) ;
     les sources importées gardent la règle actuelle.
  2. Tel quel ; l'utilisateur retire ou range les anciennes sources « Direct » lui-même.
  3. Un nouveau rejeu du même journal remplace la source « Direct » d'un rejeu précédent de la même session d'origine.
  Recommandation : 1 (petit changement de BathyView, sans texte nouveau) ; 3 à revoir avec la conversion des
  sessions.

**f) Position du bateau pendant un rejeu.** Le rejeu ne renvoie à OpenCPN que les phrases NMEA 0183 du brut, telles
  quelles (Q20) ; la session du set T14d n'a que la dorsale NMEA 2000 : aucun bateau ne bouge dans OpenCPN et la carte
  ne va pas à la mosaïque.
  1. **Pour l'essai : la carte est placée à la main** (rien à changer) ; plus tard, HydroBridge pourrait écrire des
     phrases `RMC` / `HDT` à partir de sa navigation (toutes sources) pour OpenCPN.
  2. HydroBridge écrit dès maintenant `RMC` et `HDT` de sa navigation quand le brut n'a pas de position en NMEA 0183
     (fonction nouvelle, réglage du renvoi).
  Recommandation : 1 maintenant, 2 à décider avec T19d (sonars ouverts : leur navigation viendra souvent d'ailleurs que
  de phrases NMEA 0183).

**Réponse de l'auteur (2026-12-11) à Q57** : essais à l'œil réussis (mosaïque qui se construit dans BathyView) ; oui
aux recommandations — a 1 (`rejeu --servir --sonar <journal>` gardé), b 1 (une fois par seconde), c 1 (rien de plus
dans BathyView), d 1 (état dans la page de HydroBridge en T19d), e 1 (source « Direct » nouvelle en tête : **fait**
le 2026-12-11), f 1 (carte placée à la main pour l'essai ; `RMC` / `HDT` écrits par HydroBridge à décider avec T19d).

## Q58 — 2026-12-11 — T19f : journaux Humminbird et Garmin, textes et import dans BathyView (§ 6.2, points 1 et 4)

T19f est fait (tâche T19, « T19f ») : `libs/sonar` lit les journaux **Humminbird** (`.DAT` et dossier des `.SON` /
`.IDX` ; variantes 9xx, Helix, Solix, Onix) et **Garmin `.RSD`** derrière la même interface que les `.sl2` ;
recalage, sondes, mosaïque, mosaïque en direct, attributs de fond et échogramme marchent sans changement.
Avec Q56 i (« import direct dans BathyView oui, comme les `.sl2` »), ce qui suit a été **appliqué comme
prolongement direct de l'existant** (même règle que Q57) ; à confirmer ou à changer :
- message « Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD) » (au lieu de « (formats SL2 et
  SL3) ») ; aides de `hydrobridge sonar` et `rejeu --sonar`, phrase de la page « Écrans » ; anglais, russe ;
- BathyView, imagerie : filtres « Imagerie » et « Journaux de sondeur » étendus à `*.dat` / `*.rsd`, bulle d'aide
  « Journaux Lowrance / Simrad / B&G .sl2 / .sl3, Humminbird .DAT (dossier des .SON à côté), Garmin .RSD : sonar
  latéral (StructureScan, SideImaging, SideVü) assemblé en mosaïque », pas de la mosaïque « des journaux de
  sondeur » ;
- BathyView, bathymétrie : ces journaux s'importent aussi en **traces** (profondeurs), comme les `.sl2` : filtres
  « Bathymétrie » et « Traces de sondeur » avec `*.dat` / `*.rsd`, `.rsd` dans « Ajouter un dossier… », bulle
  « Journaux de sondeur (.sl2, .sl3, Humminbird .DAT, Garmin .RSD) et GPX » du décalage sonde / GPS. Un `.dat` est
  lu comme journal Humminbird **seulement si son contenu en est un** (entête binaire de 64, 96 ou 100 octets, ou
  balises Onix) ; un `.dat` de points XYZ reste lu comme avant.

**a) Fichier à désigner pour un journal Humminbird.** L'écran enregistre `R00012.DAT` et un dossier `R00012/`.
  1. **Le `.DAT`** (dossier à côté), dans HydroBridge comme dans BathyView (appliqué) ; « Ajouter un dossier… » de
     BathyView prend les `.DAT` Humminbird qu'il trouve.
  2. Le dossier aussi (choix d'un dossier dans la boîte d'import d'imagerie).
  Recommandation : 1 (c'est le fichier que les logiciels connus demandent ; le dossier se perd plus facilement).

**b) Journal Humminbird incomplet.** Un bord latéral absent (`B002.SON` ou `B003.SON` effacé) donne une mosaïque
  d'un seul bord, avec une remarque (`Notes`) que la commande `sonar` n'affiche pas encore ; un `.SON` coupé arrête la
  lecture du journal entier à cet endroit (comme un `.sl2` coupé).
  1. **Tel quel**, et la commande `sonar` affiche ces remarques (ligne « remarque : … », texte nouveau).
  2. Tel quel, sans rien afficher de plus.
  Recommandation : 1 (petit ajout ; le dire vaut mieux qu'une mosaïque à moitié vide sans explication).

**c) Sommes de contrôle des `.RSD`.** Elles sont vérifiées (règle du dépôt) : un enregistrement abîmé arrête la
  lecture à cet endroit, avec « enregistrement à l'octet … : somme de contrôle (CRC) des données fausse ». La
  bibliothèque sait lire sans vérifier.
  1. **Tel quel** (vérifiées, pas d'option) ; on verra avec un vrai journal abîmé.
  2. Option `--sans-controle` de `hydrobridge sonar` (texte nouveau).
  Recommandation : 1.

**d) Journaux réels.** Aucun journal Humminbird ou Garmin réel n'a servi (essais sur ceux de HydroSim, dont les
  encodeurs ont été validés sur de vrais fichiers). Hypothèses à confirmer sur un vrai journal : pas de 2 cm des
  échantillons Humminbird, ordre des bords et des faisceaux, champs Solix et Onix, voies Garmin autres que SideVü
  (ClearVü, Panoptix non lus). Un fichier réel prêté **hors du dépôt** (essai local, rien de publié) suffirait.
  Recommandation : demander un journal de chaque à un testeur, essayé localement seulement (Q46 e, Q56 i).

**Réponse de l'auteur (2026-12-11) à Q58** : essais à l'œil des mosaïques `.DAT` et `.RSD` dans BathyView réussis ;
oui aux recommandations — a 1 (le `.DAT`, déjà appliqué), b 1 (**fait** : `sonar` affiche « remarque : … » pour
chaque remarque de lecture et pour une lecture arrêtée avant la fin ; anglais, russe), c 1 (CRC toujours vérifiés,
pas d'option), d (journaux réels prêtés par un testeur, essayés localement, hors du dépôt). Essai de bout en bout de
`rejeu --servir --sonar` avec ces journaux ajouté (`hydrobridge_sonar_live`). Bande vide sous le bateau (± 0,2 ×
hauteur d'eau) : gardée telle quelle (comme les `.sl2`).

## Q59 — 2026-12-12 — T19c : connexion sonar au protocole Ping, réglages et textes (§ 6.2, points 1 et 2)

Contexte : T19c fait (connexion `ping1d` / `omniscan450`, brut, état, `info`, `rejeu`), sur HydroSim seulement
(Q56 d 1). Tout ce qui suit est **appliqué en attendant** comme prolongement direct de Q36 b (un `format` de
connexion de plus, choisi dans la même liste) ; rien n'est encore fait des pings en direct (T19d).

**a) Noms et textes.** Réglage `"format": "ping1d"` ou `"omniscan450"` ; page : « Sonar — Ping 1D (protocole
  Ping) », « Sonar — Omniscan 450 SS (protocole Ping) » dans la liste des formats ; au choix du format, transport
  proposé : UDP 9090 (Ping 1D) ou TCP 127.0.0.1:51200 (Omniscan), ports du set de HydroSim. État de la connexion :
  « {n} trames · {n} sommes fausses · {n} octets perdus · {n} resynchronisations · {n} messages inconnus », « simulé »,
  « appareil de type …, logiciel … », « {n} pings · dernière distance : … (confiance … %) » ou « {n} pings (deux bords)
  · {n} incomplets · portée … m, … points par bord », « Messages reçus : … » ; renvoi : « Sonar : jamais renvoyé » (réglages) et « Sonars non renvoyés : … (OpenCPN ne
  lit pas le protocole Ping) » (état, ajouté après l'essai à l'œil).
  `info` / `rejeu` : « sonar <nom> (Ping 1D) : … trames, … sommes fausses, … octets perdus, … » et lignes des pings.
  1. **Tel quel.**
  2. Autres noms (par exemple `blueping1d`, « Écho-sondeur Ping »).
  Recommandation : 1 (les noms des appareils tels que vendus).

**b) Ports proposés.** Les vrais appareils : Ping 1D en série (115 200 bauds) ou par le pont UDP de BlueOS (port
  9090 habituel) ; Omniscan 450 en TCP sur son adresse IP (port réel à lire dans la documentation de Cerulean ;
  51200 est celui de HydroSim). Liaison série de l'Omniscan, s'il y en a une : ≥ 230 400 bauds (20 Kio/s à 5 pings/s).
  1. **Garder ces propositions** (l'adresse reste à saisir pour l'Omniscan).
  2. Ne rien proposer.
  Recommandation : 1.

**c) Démarrage de l'appareil.** HydroBridge n'envoie rien : HydroSim diffuse seul. Un vrai Ping 1D attend
  `continuous_start` (id 1400) pour diffuser ; un vrai Omniscan attend un `os_ping_params` avec `enable` à 1 (portée,
  gain, rythme). Ce serait le premier envoi de HydroBridge vers un instrument.
  1. **Plus tard, avec le matériel** (T19d ou après) : un réglage « démarrer l'appareil » et ses paramètres, essayés
     sur un appareil prêté.
  2. Maintenant, sur HydroSim seulement (HydroSim devrait alors attendre la commande : demande HS à part).
  3. Jamais : l'utilisateur démarre l'appareil avec le logiciel du fabricant (Ping Viewer, SonarView) et HydroBridge
     écoute (deux logiciels sur le même appareil : possible en UDP seulement).
  Recommandation : 1 (rien d'utile sans appareil réel ; 3 reste possible en attendant).

**d) Hypothèses de HydroSim.** Points de l'Omniscan en u16, voie 0 = bâbord, cap des transducteurs −90 / +90, pas
  de `device_information` : réglables dans `libs/sonar`, pas dans `hydrobridge.json`.
  1. **Pas de réglage visible** tant qu'un appareil réel ne les a pas contredites.
  2. Réglages avancés dans `hydrobridge.json` (`ping_pwr_bits`, `ping_port_channel`).
  Recommandation : 1.

**e) Partage.** Le brut garde les octets du sonar tels que reçus (texte annoncé par l'appareil, type et version de
  logiciel de `device_information`) ; rien n'est envoyé ailleurs. Un brut partagé (Q46) contient donc ces octets.
  1. **Tel quel** (comme les phrases NMEA, qui portent déjà les identifiants des appareils).
  2. Les retirer à l'export d'une session partagée.
  Recommandation : 1.

**Réponse de l'auteur (2026-12-12) à Q59** : oui aux recommandations — a 1 (noms et textes tels quels, ligne
« Sonars non renvoyés » comprise), b 1 (transports proposés gardés), c 1 (démarrage de l'appareil plus tard, avec le
matériel : rien n'est émis vers l'appareil d'ici là), d 1 (hypothèses de HydroSim sans réglage visible), e 1 (octets
du sonar gardés tels quels dans un brut partagé). Tout était déjà appliqué : rien à changer.

## Q60 — 2026-12-12 — T19d : sonars ouverts en direct, page et réglages (§ 6.2, points 1, 2 et 4)

Contexte : T19d fait (branche `t19d`) : sondes du Ping 1D avec attributs, mosaïque en direct de l'Omniscan,
échogramme en direct dans l'onglet « Échogramme », en direct comme en rejeu servi (recette « direct » 0.12).
Essais faits dans le cloud sur les seules données préparées du dépôt (`tests/libs/data/sonar/t19d`,
`hydrobridge_open_sonar`) ; Q59 a reçu sa réponse (a 1 … e 1). Tout ce qui suit est **appliqué en attendant**
(provisoire) et se change sans toucher au calcul.

**a) Échogramme en direct dans la page.** Liste « Journal » de l'onglet : les sonars de l'enregistrement en cours en
  tête (« ping1d · en direct », « omniscan · en direct », « · SIMULATION » au besoin), choisis d'office à
  l'ouverture de l'onglet ; vue des 60 dernières secondes, voies relues chaque seconde ; la vue suit le dernier ping
  tant que son bord droit est au bout (reculer arrête le suivi, revenir au bout le reprend) ; ligne d'état :
  « Recalage : en direct (heure GNSS de HydroBridge) · durée … · {n} pings reçus · {n} sans navigation · {n} oubliés
  (mémoire) » ; « En attente des pings du sonar… » tant qu'aucun ping n'est arrivé ; curseur : « Heure … UTC
  (GNSS) », position du transducteur, profondeur de l'appareil et fond lu sur l'image (Ping 1D), sans numéro de
  ping ; le curseur posé est montré sur la carte de BathyView comme celui d'un journal relu (`alignment` « live »,
  `ping` −1 : contrat C2 v0.22). Les entrées disparaissent à la fin de l'enregistrement.
  1. **Tel quel.**
  2. Onglet ou bouton « Direct » à part, journaux relus seuls dans la liste.
  3. Autre durée de vue (30 s, 2 min) ou pas de suivi automatique.
  Recommandation : 1 (même écran que les journaux relus ; ce qui n'a pas pu être vu à l'œil dans le cloud : voir
  « À faire en local » de la demande de fusion).

**b) Mémoire de l'échogramme en direct.** 32 Mio d'échantillons par connexion (Ping 1D : environ 4 h 30 à 10 pings/s
  et 200 points ; Omniscan : environ 2 h 15 à 5 pings/s et 800 points), les plus anciens oubliés ; rien n'est écrit
  (le brut garde toutes les trames : un rejeu servi refait l'échogramme) ; perdu à l'arrêt de l'enregistrement.
  1. **Tel quel.**
  2. Taille réglable dans `hydrobridge.json`.
  3. Échogramme du direct relisible après l'arrêt (relecture du brut de la session).
  Recommandation : 1 (3 plus tard si le besoin apparaît).

**c) Sondes du Ping 1D.** Flux « Sondeur <connexion> (Ping 1D, <transport>) », voie 0, 115 kHz ; immersion, décalage
  et latence réglés dans « sounders » sous le **nom de la connexion** (clé), comme un sondeur NMEA sous son émetteur ;
  sonde = distance de l'appareil + immersion (pilonnement non compensé, comme les autres sondeurs) ; distance 0
  (fond non trouvé) : ni sonde ni attribut ; **confiance de l'appareil non utilisée** (toute distance > 0 gardée,
  notée « confidence: unused » dans la recette).
  1. **Tel quel.**
  2. Seuil de confiance (par exemple 50 % : sonde « douteuse » en dessous), réglable.
  Recommandation : 1 tant qu'un appareil réel n'a pas montré de distances fausses à confiance faible (les données de
  HydroSim n'en ont pas : 13 pings aberrants sur 1 550, tous à confiance 100 %).

**d) Attributs du fond en direct.** `bi`, `e1`, `e2` de chaque ping calculés comme en post-traitement (PingBottom,
  T14f) mais **bruts** : la normalisation de T14f demande toute la voie (pente sur la session), impossible en direct
  (noté `normalize: false` dans la recette). `e2` (2ᵉ écho, au double de la profondeur) est le plus souvent inconnu :
  la portée automatique du Ping 1D (24,4 m pour 15 m d'eau dans les données) ne l'atteint pas.
  1. **Tel quel** (valeurs brutes, `e2` inconnu quand il est hors de portée).
  2. Normalisation glissante (sur les N derniers pings) : valeurs qui changent au cours du levé.
  Recommandation : 1.

**e) Mosaïque en direct de l'Omniscan.** Mêmes règles que la mosaïque en direct de T19b (Q56 a 1, b 1 : étirement
  figé après 300 pings placés, au plus un envoi par seconde, `final` à l'arrêt de l'enregistrement) ; produit
  `mosaic`, journal = nom de la connexion, voie 5, 450 kHz ; identifiant stable (session + connexion) ; bras de levier
  = décalage réglé pour la connexion dans « sounders » (une immersion y est exigée par le format, sans usage ici) ;
  pings sans navigation : échogramme seulement. Aucune mosaïque de post-traitement ne la remplace (pas de journal).
  1. **Tel quel.**
  2. Mosaïque de post-traitement du brut (`sonar --mosaique` sur une connexion du brut) : tâche à part.
  Recommandation : 1 (2 à décider plus tard).

**f) Curseur demandé depuis la carte (`cursor_at`).** Cherché parmi les journaux relus seulement, pas dans les pings
  en direct.
  1. **Plus tard**, après l'essai à l'œil de l'échogramme en direct.
  2. Maintenant (route des pings en direct gardée en mémoire).
  Recommandation : 1.

**g) Données d'essai manquantes pour juger** (rien n'a été inventé) :
  - cibles : seule `epave_A` a assez d'échos dans la fenêtre (78) ; `roche_B` (4 pings) et `bloc_C` (2) donnent une
    tache trop petite : leurs écarts sont affichés, pas jugés ;
  - `e2` : 2 pings sur 1 550 seulement (portée de l'appareil), valeur non jugée ;
  - aucun ping « sans fond » (distance 0) ni appareil réel (trames de `device_information`, confiance faible) ;
  - pas de vérité des attributs (`bi`, `e1`) pour le Ping 1D : présence et calcul seulement.
  1. **Refaire les données** avec `tools/make_t19d_data.py` sur une fenêtre plus longue et un set dont la portée
     du Ping 1D atteint le 2ᵉ écho et qui a des pings sans fond (à faire avec HydroSim, en local).
  2. Garder les données telles quelles.
  Recommandation : 1 (demande à HydroSim si le set ne permet pas de pings sans fond).

**Réponse de l'auteur (2026-12-12) à Q60** : oui aux recommandations — a 1 (échogramme en direct dans la page tel
quel), b 1 (32 Mio par connexion, rien d'écrit), c 1 (confiance non utilisée tant qu'un appareil réel n'a pas montré
de distances fausses), d 1 (attributs bruts, `e2` inconnu hors de portée), e 1 (mosaïque de l'Omniscan telle quelle ;
post-traitement du brut à décider plus tard), f 1 (`cursor_at` dans les pings en direct plus tard), g 1 (données de
T19d à refaire avec HydroSim, en local : fenêtre plus longue, portée du Ping 1D qui atteint le 2ᵉ écho, pings sans
fond). Tout était déjà appliqué : rien à changer dans le code.

## Q61 — 2026-12-12 — T19g : journaux XTF et EdgeTech JSF, textes, import dans BathyView, choix de lecture (§ 6.2, points 1 et 4)

T19g est fait dans le cloud (branche `t19g`, tâche T19, « T19g ») : `libs/sonar` lit les journaux **XTF** et
**EdgeTech JSF** derrière la même interface que les `.sl2` ; `hydrobridge sonar` (recalage par la route,
`--mosaique`) les accepte sans changement de code. **Rien de visible n'a été changé** en dehors des messages
nouveaux des journaux abîmés (« Journal XTF illisible : … », « paquet à l'octet … : … », etc., anglais et russe,
comme en T19f). Effet de bord : dans BathyView, un `.xtf` ou un `.jsf` choisi avec « Tous les fichiers » dans l'import
d'imagerie s'importe déjà en mosaïque (la bibliothèque le reconnaît).

**a) Textes de HydroBridge.** Le message « Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD) »,
  l'aide de `hydrobridge sonar` (« <journal .sl2 | .sl3 | .DAT | .RSD> », liste des journaux) et celle de
  `rejeu --sonar` ne citent pas ces formats. La page « Écrans » parle du transducteur d'un **écran** : un XTF ou un
  JSF vient d'un sonar de levé, sans écran du registre (bras de levier par `--levier`).
  1. **Étendre** : « (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF) » ; aides « … , Garmin .RSD ;
     sonar latéral XTF, EdgeTech .JSF » ; page « Écrans » inchangée ; anglais, russe.
  2. Tel quel (formats lus sans être annoncés).
  Recommandation : 1.

**b) Import dans BathyView.**
  1. **Imagerie** : filtres « Imagerie » et « Journaux de sondeur » étendus à `*.xtf;*.jsf`, bulle d'aide « …,
     sonar latéral XTF et EdgeTech JSF » ; **pas d'import en traces** (bathymétrie) : ces fichiers ne donnent que la
     hauteur du poisson au-dessus du fond, pas une profondeur.
  2. Imagerie et traces (la « profondeur » serait la hauteur au-dessus du fond : fausse pour un poisson remorqué).
  3. Rien (import par « Tous les fichiers » seulement).
  Recommandation : 1.

**c) Paire latérale montrée en voie 5.** Un XTF ou un JSF peut porter deux fréquences (ex. 300 et 900 kHz). La
  voie 5 (mosaïque, recalage, échogramme par défaut) prend la paire de **plus basse fréquence** (plus de portée,
  comme le 455 kHz des écrans) ; l'autre paire est lue en voie 500 (échogramme seulement).
  1. **Plus basse fréquence** (appliqué).
  2. Plus haute fréquence (plus fin, moins loin).
  3. Option `--frequence` de `hydrobridge sonar` (texte nouveau).
  Recommandation : 1, et 3 le jour où un utilisateur le demande.

**d) Niveaux des échantillons de 2 ou 4 octets.** Ramenés à 8 bits (comme les `.sl2`) par une échelle
  logarithmique (6 dB = 16 niveaux) et une référence automatique (les 0,5 % d'échos les plus forts des premiers pings
  à 240). La mosaïque est ensuite égalisée comme toujours.
  1. **Tel quel**, sans réglage visible (la bibliothèque sait fixer la référence).
  2. Option de réglage du gain (texte nouveau).
  Recommandation : 1.

**e) Poisson remorqué.** La position lue est celle du capteur si le fichier la donne (sinon celle du navire) ; le
  « layback », l'immersion et la longueur de câble ne sont pas utilisés ; avec la navigation de HydroBridge, la
  mosaïque place le sonar au bras de levier fixe de `--levier`, ce qui est faux pour un poisson qui suit à 30 m.
  1. **Tel quel** pour le moment (sonar de coque juste ; poisson : prendre la navigation du journal, déjà corrigée par
     le logiciel d'acquisition) ; une tâche à part si un utilisateur a un poisson.
  2. Avertissement dans `sonar` quand la position du capteur diffère de celle du navire (texte nouveau).
  Recommandation : 1, puis 2 avec la tâche à part.

**f) Spécification XTF et fichiers réels.** La spécification de Triton (aujourd'hui Exail) n'a pas pu être lue
  depuis le cloud (sites refusés) : les champs viennent des structures de pyxtf (MIT). Aucun vrai XTF ni JSF n'a
  servi. Hypothèses à confirmer : ordre des échantillons bâbord XTF (du loin vers le centre), fréquence en kHz,
  facteur de poids, voies au-delà de 6, premier paquet au premier multiple de 1 024 octets.
  1. **L'auteur télécharge la spécification XTF** (PDF de Triton / Exail) sur son poste, et une session locale
     compare les positions des champs ; **un vrai XTF et un vrai JSF prêtés** (testeur), essayés localement, hors du
     dépôt (comme Q58 d) ; HS-2 dans HydroSim pour la comparaison des mosaïques.
  2. Attendre un retour d'utilisateur.
  Recommandation : 1.

**Réponse de l'auteur (2026-12-13) à Q61** : oui aux recommandations. **Appliqué** : a 1 (message « Journal sonar non
reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF) » ; aides de `sonar` et de `rejeu --sonar` ;
`docs/hydrobridge/ligne-de-commande.md` et `command-line.md` ; page « Écrans » inchangée ; anglais, russe) ; b 1
(BathyView : filtres « Imagerie » et « Journaux de sondeur » avec `*.xtf;*.jsf`, bulle d'aide « …, Garmin .RSD,
journaux XTF et EdgeTech .JSF : sonar latéral (…, sonars de levé) » ; pas d'import en traces) ; c 1, d 1, e 1 : déjà
en place, rien à changer. f 1 : instructions des essais en local dans `docs/hydrobridge/taches/T19g-essais-locaux.md`
(aides `test_sonar_xtf --decrire` / `--comparer`, contrôle croisé `tools/xtf_check.py` avec pyxtf, message proposé
pour HS-2 dans HydroSim).

## Q62 — 2026-12-13 — Affichage de l'échogramme dans la page de HydroBridge (§ 6.2, point 1)

Contexte : demande de l'auteur après l'essai à l'œil de T19d (2026-12-13) : « on ne peut que zoomer en horizontal
mais pas en vertical ; pouvoir augmenter ou diminuer la taille de la fenêtre qui affiche l'échogramme ; idéalement
afficher ensemble les échogrammes existants (par exemple l'imagerie latérale de l'Omniscan et le sondeur du Ping 1D),
l'utilisateur choisissant les fenêtres affichées, leur disposition et leur ordre ». État actuel (onglet
« Échogramme ») : un seul journal à la fois ; bandes de hauteur fixe (sondeur 180 px, voies 3 et 4 140 px,
latéral 240 px) ; molette = zoom du temps seulement ; l'axe vertical va du haut de la voie à la **plus grande
portée vue** dans tout le journal (capture du Ping 1D : bande jusqu'à 48,8 m pour 14 m d'eau et une portée de
21,3 m dans la vue). Rien n'est encore fait : la question porte sur ce qu'il faut faire.

**a) Zoom vertical.**
  1. **Molette avec Maj (ou geste à deux doigts vertical)** : zoom de la profondeur autour du pointeur ; glisser
     vertical avec Maj : déplacer ; double-clic : retour à la bande entière ; zoom propre à chaque bande.
  2. Deux champs « de … à … m » par bande.
  3. En plus de 1 ou 2 : **échelle automatique** : la bande s'arrête à la plus grande portée **de la vue** (et non
     du journal), recalculée à chaque déplacement.
  Recommandation : 1 + 3 (3 par défaut, 1 pour aller plus près ; 2 se fait mal sur tablette).

**b) Hauteur des bandes.**
  1. **Poignée sous chaque bande** (tirer pour agrandir ou réduire), hauteur gardée par le navigateur.
  2. Taille commune « petite / moyenne / grande ».
  Recommandation : 1.

**c) Plusieurs échogrammes à la fois.**
  1. **Plusieurs journaux (et sonars en direct) cochés dans une liste**, leurs bandes **empilées sur un même axe du
     temps** (heure GNSS) : un seul zoom horizontal, un seul curseur montré dans toutes les bandes ; chaque bande
     (journal × voie) peut être cachée et déplacée (ordre par glisser ou flèches) ; la disposition est gardée par
     le navigateur (rien dans `hydrobridge.json`).
  2. Comme 1, avec en plus une **disposition en colonnes** (par exemple latéral à gauche, sondeur à droite).
  3. Fenêtres séparées (un onglet du navigateur par échogramme), sans lien entre elles.
  Recommandation : 1 d'abord (le temps commun est ce qui sert pour comparer deux appareils) ; 2 si le besoin reste
  après l'essai.

**d) Quand.**
  1. **Tâche à part « T19j : affichage de l'échogramme »**, page seulement (aucun matériel, aucune donnée nouvelle :
     essais sur `tests/libs/data/sonar/t19d` et les journaux de T14), faite **juste après la fusion de T19d**,
     avant T19e.
  2. Après T19i (fin du plan T19).
  Recommandation : 1 (petite, dans l'écran utilisé à chaque essai ; le zoom et la mise en page se jugent à l'œil, en
  local, comme T19d).

Note : question écrite d'abord sous le numéro Q61, déjà pris par la session de T19g (Q61 du 2026-12-12, branche
`t19g`) ; renumérotée Q62 le 2026-12-13.

**Réponse de l'auteur (2026-12-13) à Q62** : oui aux recommandations — a 1 + 3 (molette avec Maj pour zoomer la
profondeur, double-clic pour revenir à la bande entière, échelle automatique sur la plus grande portée de la vue par
défaut), b 1 (poignée sous chaque bande, hauteur gardée par le navigateur), c 1 (plusieurs journaux et sonars en
direct cochés, bandes empilées sur un même axe du temps GNSS, un zoom et un curseur communs, bandes cachables et
déplaçables, disposition gardée par le navigateur ; colonnes plus tard si besoin), d 1 (tâche **T19j**, page
seulement, juste après la fusion de T19d, avant T19e).

## Q63 — 2026-12-14 — T19g : écarts trouvés avec les XTF et JSF de HydroSim (HS-2) (§ 6.2, points 1 et 4)

Contexte : suite locale de T19g. HydroSim 0.9.6 (HS-2) écrit un XTF et un JSF qui recopient, ping pour ping, le `.sl2`
de l'écran du set de T14d (`tools/make_t19g_data.py`) ; l'essai `hydrobridge_sonar_mosaic` et la lecture croisée
`sonar_sllib` les comparent au `.sl2` et à la vérité. Tout le reste concorde (champs, heure, position, portée,
fréquence, échantillons ; `DECISIONS`, 2026-12-14). Trois écarts ; **rien n'a été changé** dans les lecteurs ni dans
`hydrobridge sonar` : les essais affichent les écarts « connus » et restent verts.

**a) Ordre des échantillons du bord bâbord XTF.** `SonarLog` suppose le bâbord rangé **du large vers le nadir**
  (hypothèse de T19g, tirée de pyxtf) ; HydroSim l'écrit **du nadir vers le large**, comme le tribord. Mesuré : les
  750 pings du XTF de HydroSim ne correspondent au `.sl2` qu'avec le bord bâbord retourné. La spécification (rév. 42,
  § 3.2.1, lue dans la copie de HydroSim) dit seulement « For odd-numbered channels, the sample order is reversed.
  This is done so that the channels will display in a conventional manner in the waterfall window », sans dire si les
  voies sont comptées à partir de 0 ou de 1, ni si l'inversion est faite dans le fichier ou à l'affichage. Un des deux
  logiciels a tort ; sur un vrai fichier, l'erreur met la colonne d'eau au bord extérieur de la fauchée bâbord et les
  objets bâbord à la mauvaise distance de la route.
  1. **Trancher sur un vrai XTF** : ouvrir le XTF NBP0505 (ou un autre) dans BathyView et regarder la mosaïque
     (guide `T19g-essais-locaux.md`, B3 : colonne d'eau au centre ou au bord extérieur côté bâbord) ; puis corriger
     celui qui a tort : le lecteur (une ligne de `SonarLogXtf.cpp`, et l'essai) ou HydroSim (session HydroSim).
  2. Suivre HydroSim tout de suite (lecteur changé sans vrai fichier).
  3. Garder le lecteur et demander à HydroSim d'écrire le bâbord du large vers le nadir.
  Recommandation : 1 (seul un vrai fichier fait foi ; dix minutes avec le fichier déjà essayé le 2026-12-13).

**b) Recalage par la route avec la position du capteur.** XTF et JSF donnent la position du **capteur** (ici le
  transducteur, à 3,5 m en arrière de l'antenne) ; `SonarLog` la préfère à celle du navire (Q61 e). Le recalage par la
  route la compare à la piste de l'**antenne** : il se trompe du bras de levier le long de la route divisé par la
  vitesse (mesuré **−1,12 s** pour 3,5 m à 3,1 m/s ; 0,005 s vrai) ; la mosaïque est alors décalée de 3,5 m le long de
  la route. Pour un poisson remorqué à 30 m, l'erreur serait d'une dizaine de secondes.
  1. **Recalage avec la position du navire** quand le fichier la donne (XTF : `ShipXcoordinate` / `ShipYcoordinate`),
     la position du capteur restant celle de la mosaïque par la navigation du journal ; quand le fichier n'a que la
     position du capteur (JSF, XTF sans position du navire) : piste de HydroBridge portée au transducteur par le bras
     de levier (`--levier` ou registre) avant la comparaison ; sans bras de levier connu, recalage fait et
     avertissement nouveau « positions du capteur : recalage décalé du bras de levier ; donner --levier ».
  2. Toujours la position du navire pour le recalage ; rien pour les fichiers qui n'ont que le capteur (biais gardé).
  3. Tel quel ; l'utilisateur impose `--decalage` (aide de `sonar` complétée).
  Recommandation : 1 (juste pour un sonar de coque comme pour un poisson dont le fichier porte la position du navire ;
  un texte nouveau).

**c) Deux journaux de même nom.** `hydrobridge sonar` nomme la recette et la mosaïque d'après le nom du journal sans
  son extension : `ligne.xtf` puis `ligne.jsf` (ou `.sl2` et `.sl3` du même écran, comme dans le set `essai_xtf_jsf` de
  HydroSim, `hds_pro_SIMULATED.*`) donnent le même `ligne_SIMULATION.sonar.json` ; le second est refusé (« une recette
  de ce journal existe déjà … --remplacer »). Les fichiers d'essai ont des noms distincts.
  1. **Tel quel** (refus clair, cas rare avec de vrais appareils).
  2. Extension dans le nom des produits quand le radical est déjà pris (`ligne.jsf_SIMULATION.sonar.json`).
  3. Extension toujours dans le nom (change le nom des recettes existantes).
  Recommandation : 1, puis 2 si un testeur le rencontre.

**Réponse de l'auteur (2026-12-14) à Q63** : oui aux recommandations. **Appliqué** : b 1 — le recalage par la route
prend la position du navire quand le journal la donne (XTF ; JSF sans le drapeau « position interpolée » : d'après la
description d'EdgeTech, sa position est alors la dernière reçue par Discover, pas celle du sonar) ; sinon il compare la
position du capteur à la piste de HydroBridge portée au transducteur par le bras de levier (`--levier`, désormais
accepté sans `--mosaique`, sinon l'écran du registre) ; sans bras de levier : recalage fait et avertissement
« positions du capteur : recalage décalé du bras de levier ; donner --levier » (anglais, russe). Mesuré sur HydroSim :
XTF à 0,4 ms de l'heure vraie, JSF avec `--levier` à 1 ms (−1,12 s avant). c 1 : tel quel. **Reste a 1** : essai de
l'auteur sur un vrai XTF (NBP0505, guide `T19g-essais-locaux.md`, B3 : colonne d'eau au centre ou au bord extérieur de
la fauchée bâbord) ; selon le résultat, correction du lecteur (une ligne de `SonarLogXtf.cpp` et l'essai) ou de
HydroSim.

**Q63 a tranchée (2026-12-16, essai de l'auteur sur le vrai XTF NBP0505)** : `test_sonar_xtf --decrire` : « colonne
d'eau (2 790 pings avec hauteur) : bâbord côté centre 113,9, côté large 186,7 ; tribord côté centre 116,8, côté large
184,1 : sombre au centre des deux côtés, bâbord dans le bon sens ». **Le lecteur est juste** (bâbord XTF rangé du
large vers le nadir) ; c'est **HydroSim** qui doit écrire le bâbord XTF du large vers le nadir (session HydroSim), puis
une session locale refait les données de T19g (`tools/make_t19g_data.py`) et retire l'« écart connu » des essais
(`portMirrored` de `hydrobridge_sonar_mosaic`, `tools/sonarlog_check.py`). Le lecteur n'est pas changé.

## Q64 — 2026-12-17 — T20 : filtre des sondes aberrantes, édition manuelle des sondes, bande blanche de Mike (§ 6.2, points 1 et 4)

**Contexte.** Retour de Mike (11 et 13/12/2026, OpenCPN 5.14.2 Windows, XYZ commercial « WCoast » de 0 à 700 m ;
données privées, jamais copiées) : sondes isolées trop hautes ou trop basses le long des routes (sondeur aéré), qui
font des traits de couleur fausse ; une bande blanche horizontale et un bord blanc en escalier. **Partie technique
faite** (`core/SpikeFilter`, `core/SoundingEdits`, `BathyDb::applyEdit`, essais `test_core`) ; rien n'est encore
visible : le filtre est **arrêté** et il n'y a **ni réglage ni outil** dans l'interface tant que tu n'as pas choisi.

Ce qui est fait :
- filtre à l'import des nuages (pas des grilles) : chaque sonde comparée à ses voisines de la même route (fenêtre de
  31 sondes, pente locale retirée) puis à la surface locale des routes voisines (plan ajusté sur 3 × 3 cases) ; seuil
  = 0,5 m + 10 % de la profondeur + 4 × dispersion locale + 2 × pente × espacement ; les sondes rejetées sont
  **rangées à part** dans la base (jamais supprimées) et comptées dans l'analyse de la source ;
- éditions manuelles : un polygone, « rejeter » ou « rétablir », sources visées par leur nom (ou toutes) ; rangées en
  surcouche (`BathyView_edits.json` du dossier de la base, une par UUID) et **réappliquées à chaque import ou
  réimport** ; elles l'emportent toujours sur le filtre ; une édition recalcule la grille, la surface interpolée et
  la fusion de la zone touchée seulement (résultat identique au réimport, vérifié au pixel) ;
- essais (levé simulé avec canyon de 500 m sur 1 km, 562 pics connus) : **98,0 % des pics retrouvés** (aération
  97,4 %, double écho 100 %, écho de surface 100 %), **0,000 % de fausses alarmes** (plateau, flancs à 0,5 de pente,
  fond et bords du canyon) ; cible tenue.

**a) Filtre par défaut.**
  1. **Actif par défaut pour les nuages** (levés en routes, journaux), jamais pour les grilles ; les sources déjà
     importées ne changent pas (réimport pour l'appliquer).
  2. Arrêté par défaut ; l'utilisateur l'active.
  3. Proposé à chaque import d'un nuage (question).
  Recommandation : 1 (le cas de Mike ; aucune sonde perdue : elles restent affichables et rétablies d'un geste).

**b) Réglages dans la fenêtre d'import** (cadre « Nature du levé »).
  1. **Une case « Écarter les sondes aberrantes »**, un seuil (« % de la profondeur » et « m », 10 % et 0,5 m), une
     case « Comparer aussi aux routes voisines » ; fenêtre, dispersion et pente non montrées (valeurs ci-dessus).
  2. Tous les réglages (fenêtre, coefficients, case et coupure de route).
  3. Aucun réglage, seulement la case.
  Recommandation : 1.

**c) Compromis de temps d'import** (§ 6.2, point 4). L'essai entre routes demande, pour un fichier lu par blocs
  (plus de 200 Mo), **une lecture de plus du fichier**. Mesure sur un XYZ simulé (voir DECISIONS, 2026-12-17) :
  XYZ simulé de 12 millions de sondes (329 Mo, lu par blocs, Windows x86) : import en **414 s sans filtre, 450 s
  avec** (+ 36 s, **+ 9 %**, lecture de plus comprise) ; mémoire de pointe 484 → 582 Mo.
  1. **Les deux essais par défaut** (le second rattrape les longues rafales : 96,4 % → 98,0 % des pics).
  2. Le long des routes seul par défaut, l'autre en option.
  Recommandation : 1.

**d) Afficher les sondes rejetées.**
  1. **Couche « Sondes rejetées »**, masquée par défaut, case dans l'onglet de la base : petites croix (rouge :
     filtre, violet : édition), profondeur chiffrée au survol ; nombre affiché dans la liste des sources.
  2. Seulement le nombre, sans affichage sur la carte.
  Recommandation : 1.

**e) Outil d'édition.**
  1. **Bouton « Éditer les sondes… » de Gestion des données** : tracé d'un polygone sur la carte (clic par sommet,
     double-clic pour fermer, Échap pour annuler), puis « Rejeter » ou « Rétablir » ; sources visées : celles
     sélectionnées dans la liste (par défaut) ou toutes ; liste des éditions de la base (date, action, sources) avec
     « Supprimer l'édition » — qui **réimporte** les sources concernées (le seul retour exact en arrière).
  2. Même outil sans liste des éditions.
  Recommandation : 1.

**f) Textes nouveaux** (anglais et russe dans les tables) : analyse de la source « ; filtre des sondes aberrantes :
  seuil 10 % de la profondeur + 0.5 m, fenêtre de 31 sondes, case de 50 m » et « ; sondes rejetées : N (filtre : N
  le long des routes, N entre routes ; éditions : N rejetées, N rétablies) » ; étape « : recherche des sondes
  aberrantes » ; tâches « Rejet des sondes d'une zone », « Rétablissement des sondes d'une zone » ; erreurs
  « Édition des sondes : polygone invalide », « … : base de profondeurs seulement », « Éditions des sondes : format
  inconnu », « … : version non prise en charge », « … : lecture impossible de ». À valider avec l'interface.

**g) Bande blanche et bord en escalier de Mike : non reproduits comme défaut du code.** Vérifié :
  - lecture par blocs du XYZ : une ligne coupée entre deux tampons est recollée ; lecture entière et par blocs
    identiques au pixel (essais T17 et T20) ;
  - limites de tuiles et niveaux de détail : la vue reprend la source plus grossière là où le niveau manque, jamais
    de trou entre tuiles trouvé ;
  - profondeurs hors de la palette (vers 700 m) : couleur du **dernier seuil** (bleu foncé dans la palette par
    défaut ; mais **presque blanc** dans « Carte marine (paliers) » au-delà de 20 m et très pâle dans « ENC OpenCPN
    (S-52) » au-delà de l'isobathe profonde) ;
  - référence verticale : avec une référence d'origine LAT ou ellipsoïde, les sondes hors de la couverture de la
    surface (nœuds de 1/120°, ~0,9 km, tuiles de 0,25°) étaient **écartées sans le dire** (message seulement si tout
    le levé l'était) : trou à bord en escalier possible ; **leur nombre est maintenant ajouté à l'analyse de la
    source** (« ; N sondes écartées hors de la couverture de la référence verticale », texte nouveau, f) ; zéro des
    cartes et niveau moyen : jamais de trou (zéro des cartes à défaut 0) ;
  - « sans donnée » : NaN et valeurs NODATA écartées à la lecture ; **0 est gardé** comme une vraie sonde de 0 m
    (avec le filtre, un 0 au milieu de fonds de 100 m est rejeté comme écho de surface) ;
  - **mécanisme reproduit** (`test_core --bande`) : là où les routes sont plus espacées que la distance
    d'interpolation D (automatique, d'après l'analyse du levé), il n'y a pas de surface entre elles : une **bande
    vide** parallèle aux routes (horizontale si elles sont est-ouest), où l'on voit la carte d'OpenCPN en dessous
    (blanche en eau profonde sur une ENC) ; mesuré : 0 rangée vide entre des routes à 60 m, 1 369 sur 1 396 entre
    des routes à 160 m (D = 120 m), en lecture entière comme par blocs ; le bord du levé suit alors les fins de
    routes (escalier).
  Questions pour Mike (sans ses données) : palette employée ; la bande est-elle vide (on voit la carte dessous) ou
  colorée en blanc ; espacement des routes à cet endroit et D affichée dans l'analyse de la source ; référence
  verticale choisie à l'import. **En attente de sa réponse.**

**Réponse de l'auteur (2026-12-17) à Q64** : a **2** (filtre arrêté par défaut, l'utilisateur l'active ; jamais pour
les grilles) ; b à f : oui aux recommandations (b 1, c 1, d 1, e 1, f textes tels quels) ; g : en attente de Mike.

## Q65 — 2026-12-18 — T19j : détails de l'affichage de l'échogramme que Q62 ne fixe pas (§ 6.2, points 1 et 4)

Contexte : T19j applique Q62 (zoom vertical, échelle automatique sur la vue, poignée de hauteur, plusieurs journaux
sur un axe du temps GNSS commun). Q62 ne dit pas où vont les contrôles ni quelques comportements visibles ; voici
les choix réels, avec ma recommandation. Le reste (calcul de l'échelle, stockage dans le navigateur, dessin) est
technique et noté dans `docs/DECISIONS.md`.

**a) Liste des journaux et bandes cachées.**
  1. Le menu « Journal » devient une **liste « Journaux » à cases** (sonars en direct d'abord, puis les journaux
     de la session ; « SIMULATION », « en direct », « introuvable » comme aujourd'hui) ; **sous chaque journal coché,
     une case par voie** (Primaire, Latéral…) : décocher une voie cache sa bande. Chaque bande a aussi un bouton ✕
     (« Cacher cette bande ») qui décoche sa voie.
  2. Liste des journaux seule ; bandes cachées par ✕, remontrées par une ligne « Bandes cachées : … » (un bouton par
     bande).
  Recommandation : 1 (un seul endroit pour tout ce qui est montré ; rien à chercher pour remontrer une bande).

**b) Déplacer une bande.** Étiquette de la bande (en haut à gauche, comme aujourd'hui) avec deux boutons ▲ ▼ et une
prise ⠿ à saisir pour la glisser (souris ou doigt).
  1. **▲ ▼ et prise ⠿** dans l'étiquette. 2. ▲ ▼ seulement.
  Recommandation : 1 (Q62 demande glisser ou flèches ; les flèches suffisent sur un petit écran).

**c) Sessions.**
  1. **Une session à la fois** (menu « Session » gardé) plus les sonars en direct ; changer de session retire les
     journaux de l'autre (la disposition de chaque journal reste gardée et revient quand on le recoche).
  2. Journaux de plusieurs sessions mêlés.
  Recommandation : 1 (deux sessions de jours différents laisseraient un axe du temps presque vide).

**d) Journal sans heure GNSS** (recalage impossible : « heures et positions du journal »).
  1. **Daté** (heure UTC du journal connue) : placé à l'heure du journal, son étiquette dit « heure du journal, non
     recalée » ; **sans date** (heure relative seulement) : montrable **seul** ; sa case est grisée avec « sans
     date : à montrer seul » quand un autre journal est coché, et inversement.
  2. Tout journal non recalé montrable seul.
  Recommandation : 1 (les journaux d'écran datés sont souvent à moins d'une seconde près ; l'étiquette le dit).

**e) Gestes au doigt et à la souris** (Q62 : Maj + molette, Maj + glisser, double-clic).
  1. **Deux doigts** : écartés surtout à la verticale → zoom de la profondeur ; surtout à l'horizontale → zoom du
     temps (comme aujourd'hui) ; déplacés ensemble à la verticale → déplacer en profondeur ; **double appui** →
     bande entière. Sur un pavé tactile, le défilement vertical à deux doigts reste le zoom du temps (c'est une
     molette) ; avec Maj, zoom de la profondeur.
  2. Comme 1, plus des boutons « + − » de profondeur dans chaque bande.
  Recommandation : 1 (pas de boutons de plus sur des bandes déjà chargées ; le double appui ramène toujours).

**f) Poignée de hauteur.** Barre de 12 px sous chaque bande (trait au milieu, pointeur ↕) ; hauteur de 60 à
1 000 px ; double-clic (double appui) sur la poignée → hauteur de départ (sondeur 180, voies 3 et 4 140,
latéral 240 px).
  1. **Ainsi.** 2. Sans le double-clic.
  Recommandation : 1.

**g) Curseur demandé depuis la carte de BathyView sur un journal non coché.**
  1. **Le journal est coché** (ses bandes s'ajoutent en bas) et la vue est centrée sur le ping, comme aujourd'hui.
  2. Rien ne change ; message « journal non affiché ».
  Recommandation : 1 (c'est le comportement actuel, où le journal choisi change).

**h) Remise à zéro.** Bouton « Disposition par défaut » (ordre, hauteurs, voies cachées, zoom de profondeur ;
journaux cochés inchangés).
  1. **Oui.** 2. Non.
  Recommandation : 1 (une disposition gardée par le navigateur doit pouvoir se défaire sans vider le navigateur).

**i) Textes nouveaux** (traduits en anglais et en russe) : « Journaux », « Cacher cette bande », « Monter »,
« Descendre », « Glisser pour déplacer la bande », « Tirer pour changer la hauteur (double-clic : hauteur de
départ) », « Disposition par défaut », « heure du journal, non recalée », « sans date : à montrer seul »,
« Maj + molette : zoom de la profondeur · Maj + glisser : déplacer · double-clic : bande entière »
(ligne d'aide sous les bandes), « profondeur zoomée » (étiquette d'une bande hors échelle automatique), « Aucun
journal coché. ». Étiquette d'une bande : « <journal> · <voie> · <fréquence> » (+ « · SIMULATION »).
  1. **Tels quels.** 2. À reprendre.
  Recommandation : 1.

**Réponse de l'auteur (2026-12-18) à Q65** : oui aux recommandations — a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1,
i 1.

## Q66 — 2026-12-18 — « Échogramme : ping le plus proche » ne trouve pas les pings des sonars en direct (§ 6.2, point 1)

Contexte : à l'essai du direct rejoué (T19d, port 10120), l'entrée du clic droit trouve un ping seulement à tribord
et dans la première moitié du virage ; ailleurs : « Échogramme : aucun ping à moins de … m ». C'est le comportement
prévu par T16, pas un défaut de la correction du 18/12 : HydroBridge cherche le ping le plus proche **dans les
journaux relus de la session** (ici `hds.sl2`, 10:00:00 → 10:03:24 UTC), et mesure la distance à **la route du
bateau** (position de chaque ping de la voie de référence), à moins de 24 pixels de la carte. Les sonars **en
direct** (Omniscan, Ping 1D), montrés dans l'échogramme depuis T19j, n'ont pas de route : la mosaïque de l'Omniscan
couvre donc des zones (bâbord, fin du virage) où aucun ping n'est cherché. Recouvrement de `hds.sl2` et du direct :
10:02:40 → 10:03:24, d'où « avant la moitié du virage ».

**a) Pings des sonars en direct.**
  1. **Cherchés aussi** : une route par sonar en direct de la session (tenue à jour au fil des pings, même fonction
     de position) ; le plus proche de tous les journaux et sonars l'emporte ; le curseur se pose sur la bande du
     direct (la vue cesse d'avancer seule, comme un glisser vers le passé).
  2. Journaux relus seulement (comme aujourd'hui) ; message plus clair : « aucun ping d'un journal relu à moins de
     … m (sonars en direct non cherchés) ».
  Recommandation : 1 (le direct est le cas d'usage à bord ; la mosaïque montrée sur la carte vient de lui).

**b) Clic dans la fauchée d'un sonar latéral** (loin de la route, mais sur l'image du fond insonifié par ce ping).
  1. **Ping dont la fauchée couvre le point** (portée de chaque côté, côté bâbord ou tribord), le plus proche de la
     route en cas de plusieurs ; rayon de 24 pixels gardé pour les autres voies.
  2. Distance à la route seulement (comme aujourd'hui) : il faut cliquer près de la trace du bateau.
  Recommandation : 1 (on clique sur l'image de la mosaïque, rarement sur la trace).

Matériel : aucun. Textes nouveaux : seulement en a 2 (traduits en anglais et en russe).

**Réponse de l'auteur (2026-12-18) à Q66** : oui aux recommandations — a 1 (pings des sonars en direct cherchés
aussi), b 1 (clic dans la fauchée d'un sonar latéral). Travail fait dans une autre session.

## Q67 — 2026-12-18 — Q66 : un clic sur la mosaïque tombe sur une autre trace plus proche (§ 6.2, point 1)

Contexte : Q66 appliquée (a 1, b 1), essayée à l'œil (port 10120, rejeu de T19d). Depuis la correction, toutes les
demandes trouvent un ping (`opencpn.log` : « ping trouvé »), mais un clic sur l'image de l'Omniscan, loin de sa
trace, renvoie souvent **un autre ping** : `hds.sl2` (levé T14f, trace à environ 10 m au nord de celle du direct,
dans le rayon de 24 px ≈ 14 m à 1:2 500), l'autre branche du virage, ou le Ping 1D. La règle appliquée, « le plus
proche du point l'emporte » (Q66 a 1), fait gagner toute trace dans le rayon contre la fauchée. Mesure (clics à
20 m de chaque bord, 9 instants) : 8 sur 18 trouvent le ping de l'Omniscan visé ; 10 une autre trace
(`hds.sl2` 5, Ping 1D 3, autre branche de l'Omniscan 2).

Vu aussi : le curseur de `hds.sl2` « qui recule » quand on avance dans son échogramme suit le vrai trajet de ce levé
simulé (280 m vers l'est, demi-tour, retour 19 m plus au sud) : pas un défaut.

**Priorité entre la fauchée et le rayon :**
  1. **Fauchée d'abord** : point sur l'image d'un sonar latéral ⇒ ce ping (plusieurs fauchées : le plus proche de sa
     route) ; rayon seulement hors de toute fauchée. Un clic sur la trace de `hds.sl2` posée sur la mosaïque donne
     l'Omniscan.
  2. **Trace tout près d'abord, puis fauchée, puis rayon** : un ping à moins d'un tiers du rayon (8 px) l'emporte ;
     sinon la fauchée qui couvre le point ; sinon le plus proche dans le rayon. Viser une trace reste possible.
  3. Comme aujourd'hui : le plus proche du point.
  Recommandation : 2 (on clique sur l'image pour la fauchée, sur le trait pour une trace).

Matériel : aucun. Textes : aucun.

**Réponse de l'auteur (2026-12-18) à Q67** : 2 (trace à moins d'un tiers du rayon, puis fauchée, puis rayon).

## Q68 — 2026-12-19 — T19d, suite : le 2ᵉ écho du Ping 1D n'est pas atteignable avec HydroSim (demande HS-3) (§ 6.1)

Contexte : données de T19d refaites avec HydroSim 0.9.15 (Q60 g 1, branche `t19d-suite`) : fenêtre de 190 à 680 s,
navire à 3 nœuds et Omniscan à 10 pings/s (roche_B 26 échos, bloc_C 13, épave 323), aération du Ping 1D (193 pings
sans fond sur 4 900). Roche, bloc et pings sans fond sont maintenant **jugés** dans `hydrobridge_open_sonar` et dans
l'essai croisé. **`e2` ne l'est pas** : HydroSim n'a pas de réglage de portée pour le Ping 1D, son échelle est
toujours automatique (`pingdev.py` : `auto_range_m`, 1,4 × profondeur arrondie aux 10 pieds supérieurs, plafonnée à
`max_range_m`) ; le 2ᵉ écho (au double de la profondeur) n'entre dans le profil que par moins de 3 m d'eau environ.
Dans les nouvelles données : 0 ping au 2ᵉ écho atteignable hors aberrants (les 12 qui l'atteignent sont des
aberrants « surface » à moins de 1,5 m). Ce qui est jugé aujourd'hui : `e2` **inconnu** sur les 4 664 sondes dont le
2ᵉ écho sort du profil (Q60 d 1). Rien n'a été inventé.

**a) Demande HS-3 à HydroSim** (session à part, sur HydroSim) :
  1. **Mode manuel du Ping 1D** : dans la connexion `ping` d'un appareil `ping1d`, `"range_m"` (et facultatif
     `"scan_start_m"`, 0 par défaut) : échelle fixe du profil au lieu de l'échelle automatique, comme le mode manuel
     de l'appareil réel (portée réglée par l'utilisateur dans Ping Viewer) ; `scan_start` / `scan_length` des
     messages `distance` (1212) et `profile` (1300) portent ce réglage ; une distance au-delà de la portée : pas de
     fond (distance 0, confiance 0) ; vérité inchangée. Puis `tools/make_t19d_data.py` règle `range_m` = 35 m (fond
     de 11 à 17 m : 2ᵉ écho dans le profil) et l'essai juge `e2` : présent sur les pings où il est dans le profil, au-dessus
     du niveau qui le précède (traîne du 1er écho).
  2. Ne rien demander : `e2` jugé le jour où un appareil réel (ou un journal réel du Ping 1D) est disponible.
  Recommandation : 1 (prérequis noté pour la reprise de l'essai de `e2` ; la portée automatique reste le défaut).

**b) Défaut vu dans HydroSim** (pas un besoin d'OpenBathy) : un nom de set avec un accent (« Essai croisé T19d »)
  arrête HydroSim à la première phrase `$PHBSIM` (`encoders/nmea0183.py`, `frame` : `encode("ascii")`,
  `UnicodeEncodeError`). Contourné ici par un nom sans accent (`tools/croise_t19d.py`).
  1. **Corriger dans HydroSim** : accents remplacés (ou retirés) dans `$PHBSIM`, ou refus du set par
     `hydrosim check` avec un message clair.
  2. Laisser tel quel.
  Recommandation : 1.

Matériel : aucun. Textes : aucun.

**Réponse de l'auteur (2026-12-21) à Q68** : oui aux recommandations — a 1 (HS-3 : portée manuelle `range_m` du
Ping 1D dans HydroSim, l'échelle automatique restant le défaut), b 1 (accent dans le nom d'un set corrigé dans
HydroSim). Changements faits par l'auteur dans une session à part sur HydroSim ; ensuite, ici : `range_m` = 35 m dans
`tools/make_t19d_data.py`, données de T19d refaites, valeur de `e2` jugée dans `hydrobridge_open_sonar`.

## Q69 — 2026-12-21 — T19e : contacts, détails d'interface que Q56 f ne fixe pas (§ 6.2, points 1 et 4)

Contexte : Q56 f 1 fixe le principe (clic droit sur la voie latérale → « Contact ici », type, nom, note, taille par
l'ombre, vignette, validation dans BathyView, export GPX). Rien n'est codé : aujourd'hui, un `fetch` de contacts ne
renvoie que `fetch_end`, le bouton droit agit comme le gauche dans l'échogramme (il pose le curseur), et BathyView
ignore les messages `contacts`. Les formats, les fichiers et la table de la base sont techniques (`docs/DECISIONS.md`).

Précision à attendre de la hauteur par l'ombre : formule appliquée aux ombres **vraies** de HydroSim
(`truth_sidescan`, donc avant toute erreur de lecture à l'écran), hauteur médiane de tous les pings, puis du ping le
plus favorable :

| Cible (hauteur vraie) | T19e : pings, médiane, maximum | T19d : pings, médiane, maximum |
|---|---|---|
| épave_A (3 m) | 8 : 2,72 m, 2,78 m | 237 : 2,52 m, 3,10 m |
| roche_B (2 m) | 3 : 1,59 m, 1,81 m | 26 : 1,54 m, 1,85 m |
| bloc_C (1 m) | 1 : 0,78 m | 13 : 0,80 m, 0,91 m |

La hauteur est donc plutôt **sous-estimée de 10 à 25 %**. Dans T19e, le bloc n'a d'ombre vraie que sur **un** ping.

**a) Menu du clic droit sur une bande latérale** (journal ou direct).
  1. **Petit menu de la page** : « Contact ici… » et « Curseur ici » ; sur un contact déjà posé : « Modifier le
     contact… », « Supprimer le contact… ». Au doigt : **appui long** (0,6 s sans bouger). Autres voies : seulement
     « Curseur ici ». Appareil non appairé : « Contact ici… » grisé avec « Appairer cet appareil pour ajouter un
     contact » (le contrat réserve déjà les éditions aux appareils appairés ; la lecture reste libre).
  2. Le clic droit ouvre directement la fenêtre, sans menu.
  Recommandation : 1.

**b) Fenêtre « Contact ici ».** Elle montre dans tous les cas : heure, position, bord et distance, « hauteur du sonar
au-dessus du fond », « SIMULATION » s'il y a lieu ; elle demande type (épave, roche, structure, autre), nom et note.
  1. **Fenêtre avec loupe** : image agrandie de l'échogramme autour du point (environ ± 10 m et ± 20 pings), où se
     mesure l'ombre (point c) ; longueur et largeur en champs facultatifs, saisis à la main. En direct, l'image de la
     fenêtre est figée et la vue cesse d'avancer (comme un curseur, Q66 a). Type au départ : « autre ». Nom vide
     accepté : « Contact 1 », « Contact 2 »…
  2. Fenêtre sans loupe : mesure sur la bande elle-même, fenêtre à côté.
  Recommandation : 1 (une bande de 240 px montre 80 m : une ombre de 2 m n'y fait que 6 px).

**c) Mesure de l'ombre.**
  1. **Deux traits à placer dans la loupe**, « début de l'ombre » et « fin de l'ombre », sur le ping cliqué ; ombre
     grisée entre les deux ; longueur et hauteur calculées pendant le glissement : « Ombre 6,3 m → hauteur ≈ 2,7 m ».
     Tant que les traits ne sont pas placés : « ombre non mesurée », aucune hauteur envoyée.
  2. Comme 1, mais les traits sont **proposés** par HydroBridge (zone sombre derrière l'écho), à corriger.
  3. Longueur de l'ombre saisie en mètres.
  Recommandation : 1 (aucune valeur que l'utilisateur n'a pas mesurée ; 2 pourra venir avec la détection, Q56 f 3).
  Dans les trois cas, la hauteur est écrite avec « ≈ ». Sans hauteur du sonar au-dessus du fond : « hauteur
  impossible : fond non trouvé ».

**d) Contact sans navigation de HydroBridge.**
  1. **Journal non recalé : accepté**, à la position du journal, avec « position du journal » dans la fenêtre et dans
     la note envoyée ; ping **sans aucune position : refusé** (« ping sans position »).
  2. Refusé sans navigation de HydroBridge.
  Recommandation : 1.

**e) Modifier et supprimer dans HydroBridge.**
  1. **Même fenêtre** pour modifier (tout sauf le point ; pour le déplacer : supprimer et refaire) ; suppression après
     confirmation : « Supprimer le contact « Épave ? » ? Il sera aussi retiré de BathyView. » Pas d'annulation.
  2. Comme 1, plus déplacement du point dans la loupe.
  Recommandation : 1.

**f) Liste des contacts dans la page.**
  1. **Sous les bandes de l'onglet « Échogramme »**, contacts de la session choisie : nom, type, heure, hauteur,
     journal, boutons « Voir » (coche le journal et centre la vue), « Modifier », « Supprimer » ; au-dessus, « Exporter
     GPX ». Sur les bandes latérales : petit symbole et nom à la place du contact, avec une case « Contacts » à côté
     de « Fonds ».
  2. Un onglet « Contacts » à part.
  Recommandation : 1 (on repère et on relit au même endroit).

**g) Contenu du GPX de HydroBridge.** HydroBridge ne connaît pas les choix faits dans BathyView (D8).
  1. **Tous les contacts de la session**, un point (`wpt`) chacun : nom, type, heure, note, hauteur estimée ; nom
     précédé de « SIMULATION » s'il y a lieu. Un contact **rejeté dans BathyView y figure donc aussi** ; la page le
     dit sous le bouton.
  2. Comme 1, plus un export GPX dans BathyView (contacts validés seulement), à faire avec T19h.
  Recommandation : 2 (T19e livre le premier ; le second va avec les autres exports).

**h) Quels contacts partent vers BathyView.** Aujourd'hui HydroBridge ne sert que la session en cours (ou la
dernière), alors que la page permet de relire une session plus ancienne.
  1. **Session servie, plus toute session où un contact est ajouté ou modifié** depuis la page : le contact part tout
     de suite si BathyView est connecté, sinon à sa prochaine connexion.
  2. Contacts de la session servie seulement ; ceux d'une ancienne session par GPX.
  3. Contacts de toutes les sessions du dossier des données, à chaque connexion.
  Recommandation : 1 (un contact posé en relisant un ancien levé arrive sur la carte, sans tout renvoyer).

**i) Symboles sur la carte de BathyView.** Ils ne doivent pas se confondre avec ceux des cartes officielles.
  1. **Pastille ronde de 22 px à halo blanc avec un dessin par type** (coque, rocher, carré, point) ; la couleur et le
     bord donnent l'état : **proposé** orange, bord en tirets ; **validé** vert, bord plein ; **rejeté** gris, barré.
     Couleurs de nuit : session à part, comme Q53 j.
  2. Symboles des cartes marines (INT 1) pour l'épave et la roche.
  Recommandation : 1 (un contact personnel n'est pas une donnée officielle ; l'état se lit aussi sans les couleurs).

**j) Étiquettes sur la carte.**
  1. **Nom et hauteur** (« Épave ? · ≈ 2,7 m »), « · SIMULATION » s'il y a lieu, à partir de l'échelle 1:20 000 ;
     en dessous, symboles seuls. Unités d'OpenCPN (m ou pieds).
  2. Toujours affichées. 3. Jamais ; détail dans la fenêtre seulement.
  Recommandation : 1.

**k) Valider ou rejeter dans BathyView.**
  1. **Fenêtre « Contacts »**, non modale comme « Éditer les sondes », ouverte par le bouton « Contacts… » de l'onglet
     « Données » ou par l'entrée « Contacts… » du clic droit sur la carte (contact le plus proche sélectionné, à moins de
     24 px). Liste : nom, type, état, hauteur, date, session ; vignette, position et note du contact choisi ; boutons
     « Valider », « Rejeter », « Remettre à proposé », « Centrer ». Nom, type et note non modifiables ici.
  2. Comme 1, plus un double-clic sur le symbole de la carte.
  3. Entrées « Valider » et « Rejeter » directement dans le menu du clic droit.
  Recommandation : 1 (le double-clic sert déjà au tracé des zones et à OpenCPN).

**l) Affichage des contacts rejetés.**
  1. **Cachés de la carte**, toujours dans la liste (grisés) ; cases « Contacts » (cochée) et « Contacts rejetés »
     (décochée) dans l'onglet « Données ».
  2. Toujours sur la carte, grisés et barrés.
  Recommandation : 1.

**m) Contact changé ou supprimé par HydroBridge après votre choix.**
  1. **Changé** : nouvelles valeurs affichées, votre choix gardé, « modifié depuis votre choix » dans la liste.
     **Supprimé** : retiré s'il était « proposé » ; s'il était validé ou rejeté, **gardé** avec « supprimé dans
     HydroBridge », et un bouton « Retirer » dans la fenêtre.
  2. Supprimé : toujours retiré, même validé.
  Recommandation : 1 (rien de ce que vous avez décidé ne disparaît par un geste fait sur un autre appareil). La
  confirmation du point e devient alors : « Il sera aussi retiré de BathyView, sauf s'il y a été validé ou rejeté. »

**n) Vignette.**
  1. **Carré de la mosaïque, 128 × 128 px** autour du contact (environ 13 m de côté au pas de 0,10 m), nord en haut ;
     montrée dans les fenêtres, pas sur la carte. En direct, la mosaïque suit de 13 pings : la vignette arrive un peu
     après le contact. Sans mosaïque : « pas de vignette (mosaïque absente) ».
  2. Comme 1, plus une vignette tirée de l'échogramme quand la mosaïque manque.
  Recommandation : 1.

**o) Textes** : ceux cités ci-dessus, en français, traduits en anglais et en russe.
  1. **Tels quels.** 2. À reprendre.
  Recommandation : 1.

Matériel : aucun. HydroSim : rien à lui demander pour l'instant (HS-4 reste mise de côté).

- **Recommandation d'ensemble** : a 1, b 1, c 1, d 1, e 1, f 1, g 2, h 1, i 1, j 1, k 1, l 1, m 1, n 1, o 1.

**Réponse de l'auteur (2026-12-21) à Q69** : oui aux recommandations — a 1, b 1, c 1, d 1, e 1, f 1, g 2 (GPX de
HydroBridge maintenant ; GPX des contacts validés de BathyView avec T19h), h 1, i 1, j 1, k 1, l 1, m 1, n 1, o 1.

## Q70 — 2026-12-22 — T19e : zoom et déplacement dans la loupe, dessin de l'objet (§ 6.2, points 1 et 4)

Contexte : essai à l'œil de T19e réussi (page et BathyView). Demandes de l'auteur pour la fenêtre « Contact ici » /
« Modifier le contact » de la page : zoomer et dézoomer la loupe, déplacer la zone zoomée ; **dessiner** l'objet en
plus de le pointer, pour l'affiner. Aujourd'hui la loupe est figée (environ ± 10 m et ± 20 pings autour du point) ;
dans la loupe, un clic pose un trait d'ombre et un glissement déplace le trait le plus proche. Longueur et largeur se
saisissent à la main. Corrigé au passage (technique) : lignes vides dans les vignettes tirées d'une mosaïque calculée
après coup (pixels laissés vides par le découpage en tuiles, désormais comblés comme dans la base de BathyView).

**a) Zoom et déplacement dans la loupe.**
  1. **Mêmes gestes que les bandes** : molette = zoom autour du pointeur (Maj + molette : profondeur seule) ;
     glisser **hors d'un trait** = déplacer la vue ; clic sans bouger = poser un trait, glisser un trait = le déplacer
     (comme aujourd'hui) ; au doigt : deux doigts pour zoomer et déplacer. Boutons « + », « − » et « Vue de départ ».
     Image redemandée au service après chaque changement, comme dans les bandes. Limites : de quelques pings sur 2 m
     jusqu'à ± 60 s et toute la portée.
  2. Boutons « + », « − » et flèches seulement (aucun geste nouveau).
  Recommandation : 1.

**b) Dessin de l'objet.** Mode choisi par deux boutons au-dessus de la loupe : « Ombre » (aujourd'hui) et « Contour ».
  1. **Contour** : clics successifs dans la loupe = sommets d'un polygone autour de l'écho de l'objet (double-clic ou
     clic sur le premier sommet pour fermer ; glisser un sommet pour le déplacer ; « Effacer le contour »). Chaque
     sommet est placé au sol par le service (même calcul que le point du contact). Le contour **remplace** alors :
     la **position** du contact (centre du contour), **longueur et largeur** (plus grand côté et plus petit côté du
     rectangle le plus serré autour du contour, champs toujours modifiables à la main). Le contour est gardé avec le
     contact, **envoyé à BathyView** (champ `outline` du message `contacts`, contrat C2 v0.24, protocole 2.0
     inchangé), dessiné sur la carte autour de la pastille à partir de 1:5 000 (même couleur que la pastille, trait fin)
     et écrit dans le GPX (description). Le pointage seul reste possible.
  2. **Deux traits de mesure** (« longueur », « largeur ») au lieu d'un polygone : remplissent les champs, sans contour
     gardé ni envoyé à BathyView ; position inchangée.
  3. Contour dans la page seulement (longueur, largeur et position), non envoyé à BathyView.
  Recommandation : 1. Limite à connaître : l'image est déformée (temps en abscisse, distance oblique en
  ordonnée) ; le contour au sol dépend de la vitesse et du cap aux pings des sommets, et la hauteur du sonar ne
  corrige pas un fond en pente. Essai : contour de l'épave de T19d (20 × 5 m) comparé à `truth_targets`.

**c) Quand.**
  1. **D'abord clore T19e** tel qu'essayé (WSL, commit, envoi, CI), puis a et b en « T19e, suite » (même session si
     possible), avec un nouvel essai à l'œil.
  2. Tout ensemble avant le commit.
  Recommandation : 1 (T19e essayée et bonne : la garder à part ; la suite touche le contrat et BathyView).

- **Recommandation d'ensemble** : a 1, b 1, c 1.

**Réponse de l'auteur (2026-12-22) à Q70** : oui aux recommandations — a 1, b 1, c 1. Hauteur de l'épave non enregistrée
pendant son essai à l'œil : l'auteur revérifie (« Enregistrer » cliqué ou non).

**Suite (2026-12-23)** : faite (loupe zoomable et déplaçable, modes « Ombre » / « Contour », contrat C2 v0.25 ;
guide [`T19e-suite-essai-local.md`](hydrobridge/taches/T19e-suite-essai-local.md)). Essai à l'œil de l'auteur
réussi. Remarque de l'auteur : le contour sur la carte de BathyView ne colle pas exactement à l'épave vue dans
la loupe. Expliqué : la carte montrait la mosaïque **du direct** (navigation vraie) alors que le contour vient du journal
`hds.sl2`, placé avec la position du journal (non recalée, environ 3 m d'écart) ; superposé à la mosaïque du journal, le
contour tombe sur l'écho de l'épave. La forme change aussi : parallélogramme dans la loupe (temps × oblique),
rectangle d'environ 21 × 5 m au cap 55–60° sur la carte, comme la vraie épave. Rien à changer.

## Q71 — 2026-12-23 — T19h : exports pour la recherche, interface et contenu (§ 6.2, points 1, 3, 4 et 5)

Contexte : Q56 g 1 fixe le principe (fichiers seulement, rien ne part sans un geste, CSB jamais envoyé, pas de
Parquet). Rien n'est codé. Existent déjà : la commande `hydrobridge export` (CSV, Q28 et Q40 b), le GPX des contacts
dans la page (Q69 f), la mosaïque GeoTIFF et la recette de chaque journal relu dans `<session>/sonar/`, mais sans
moyen de les prendre depuis la page. Déjà décidé, non reposé : BathyView aura un export GPX de ses contacts
**validés** (Q69 g 2).

**État du format CSB de l'OHI** (vérifié le 2026-12-23) :
- publication B-12 : l'édition **3.0.0** est la dernière dont l'adoption est confirmée (États membres, 2022) ; une
  « 3.1.0 » est citée dans un document de travail de 2025 (CSBWG16), sans trace d'adoption trouvée ;
- codage des fichiers : schéma du groupe de travail, niveau **3.1.0, révision 2024-04** (« GeoJSON CSB 3.1 »), indiqué
  comme actif et recommandé par le DCDB ; le guide d'envoi du DCDB (2025) montre encore l'ancienne forme 3.0 ;
- deux formes : un GeoJSON qui contient tout, ou un CSV `LON,LAT,DEPTH,TIME` avec ses métadonnées dans un JSON à part ;
- obligatoires : nom de l'organisme (« Trusted Node »), **adresse électronique**, identifiant du bateau
  `PRÉFIXE-UUID`, licence **CC0 1.0** (domaine public), logiciel et version, référence des profondeurs et des
  positions. Le préfixe est convenu avec le DCDB, qui refuse un identifiant qu'il ne connaît pas. Nom, longueur et
  MMSI / IMO du bateau sont facultatifs ;
- le format n'a **aucun champ « données simulées »**.

**a) Où sont les exports dans la page.**
  1. **Nouvel onglet « Exports »** (entre « Échogramme » et « Réglages ») : choix de la session (toutes celles du
     dossier des données, aussi sans journal sonar), intervalle de temps facultatif (« du … au … », UTC ; vide :
     toute la session), puis une ligne par produit avec son bouton « Télécharger » : « Sondes (CSV) », « Mosaïques
     (GeoTIFF) » (une par journal relu), « Contacts (GPX) », « Contacts (GeoJSON) », « Recettes (JSON) », « CSB de
     l'OHI ». Un produit absent est grisé avec la raison (« aucune mosaïque : hydrobridge sonar --mosaique »).
     L'intervalle vaut pour les sondes, les contacts et le CSB ; mosaïques et recettes sont toujours entières. Le
     bouton GPX de l'onglet « Échogramme » reste.
  2. Boutons ajoutés sous les bandes de l'onglet « Échogramme » : rien pour une session sans journal sonar.
  3. Pas de page : ligne de commande seulement.
  Recommandation : 1.

**b) Où vont les fichiers.**
  1. **Téléchargés par le navigateur** de l'appareil (tablette comprise) ; rien n'est ajouté dans le dossier de la
     session. En ligne de commande : écrits à côté de la session ou à l'endroit donné, comme aujourd'hui.
  2. Écrits par HydroBridge dans `<session>/exports/`, à recopier ensuite.
  Recommandation : 1 (avec un Raspberry Pi, le fichier arrive là où est l'utilisateur).

**c) Qui peut exporter depuis la page.** Une trace complète montre le port d'attache et les habitudes du bateau.
  1. **Lecture libre** sur le réseau du bord pour tout sauf le CSB, comme les sondes, l'échogramme et le GPX
     aujourd'hui ; **CSB et ses réglages : appareils appairés seulement** (ils contiennent une adresse électronique).
  2. Tous les exports réservés aux appareils appairés (le GPX actuel le deviendrait aussi).
  Recommandation : 1 (les mêmes sondes sont déjà lisibles sans appairage ; 2 n'ajouterait qu'une protection
  apparente).

**d) CSV : séparateur et décimale.**
  1. **Inchangé : virgule et point décimal** (Q28 c), mêmes colonnes et mêmes noms, un seul format pour la commande et
     la page. Un Excel en français l'ouvre mal d'un double-clic (à importer par « Données → À partir d'un fichier
     texte ») ; Python, R, QGIS et BathyView le lisent directement.
  2. Comme 1, plus un choix « Pour Excel en français » (point-virgule, virgule décimale), que l'import automatique de
     BathyView ne reconnaîtrait pas.
  Recommandation : 1. L'heure reste au format ISO 8601 à la microseconde (`time_utc`).

**e) CSV : quelles sondes.**
  1. **Une case « Avec les sondes rejetées »**, décochée ; les douteuses sont toujours écrites (colonne `quality`).
     Un CSV pour les sondes de la session, et un par journal d'écran relu (`….sondes.hbj`), jamais mélangés.
  2. Toujours toutes les sondes, rejetées comprises.
  Recommandation : 1 (même règle que la commande).

**f) Noms des fichiers** (`<session>` : nom du dossier de session ; `<journal>` : nom du journal relu).
  1. `<session>_sondes.csv`, `<session>_<journal>_sondes.csv`, `<session>_<journal>_mosaique.tif`,
     `<session>_contacts.gpx`, `<session>_contacts.geojson`, `<session>_recettes.json`, `<session>_csb.geojson` ;
     avec un intervalle, `_<début>-<fin>` ajouté avant l'extension ; **`_SIMULATION` imposé** pour des données
     simulées. Le GPX actuel (`contacts_<session>.gpx`) prend ce nom.
  2. Mêmes noms en anglais (`_soundings`, `_mosaic`…).
  Recommandation : 1 (comme `.sondes.hbj` et `.mosaique.tif`, déjà en français).

**g) Recettes.**
  1. **Un seul JSON par session** : chaque `.sonar.json` tel quel, et pour les sondes ce que dit l'entête du `.hbj`
     (version, recette, capteurs, simulé), complété par les réglages gardés dans le brut quand il est là (bras de
     levier, latences, incertitudes). Jamais de chemin de la machine ni de jeton.
  2. Les `.sonar.json` séparés, sans rien sur les sondes du direct.
  Recommandation : 1.

**h) CSB : métadonnées et vie privée.**
  1. **Anonyme par défaut.** Bloc « CSB de l'OHI » dans l'onglet « Exports », gardé dans `hydrobridge.json`.
     À remplir : « Organisme (Trusted Node) », « Adresse électronique de contact », « Préfixe donné par le DCDB » ;
     sans eux, pas de fichier, et la page dit ce qui manque. L'UUID du bateau est **tiré au hasard au premier usage**,
     sans lien avec l'identifiant d'installation (sinon on pourrait rapprocher le fichier CSB d'un brut partagé), puis
     toujours le même. Facultatifs, vides au départ : type et longueur du bateau, marque et modèle du sondeur, nom,
     MMSI ou IMO, avec « Le nom et le MMSI identifient votre bateau publiquement ». Remplis par HydroBridge : logiciel
     et version, références des profondeurs et des positions, position du sondeur, immersion, fréquence. Rien de tout
     cela n'est écrit dans le brut.
  2. Comme 1, mais les champs sont redemandés à chaque export et jamais gardés.
  Recommandation : 1.

**i) CSB : licence et avertissement.** La licence CC0 est imposée par l'OHI et ne se reprend pas une fois les données
publiées.
  1. **Case à cocher à chaque export** : « J'accepte que ces données soient versées au domaine public (CC0 1.0) si je
     les transmets », avec dessous : « HydroBridge n'envoie rien : vous transmettez vous-même le fichier. Il montre où
     et quand le bateau a navigué ; un intervalle de temps permet d'écarter le port. Certains États limitent la
     collecte de sondes dans leurs eaux. »
  2. Texte seul, sans case.
  Recommandation : 1.

**j) CSB : sondes simulées.**
  1. **Écrites, mais marquées et inutilisables pour un envoi** : nom en `_SIMULATION`, identifiant
     `SIMULATION-00000000-0000-0000-0000-000000000000` (inconnu du DCDB, donc refusé par lui), commentaire
     « SIMULATED DATA - DO NOT SUBMIT ». Organisme et adresse remplacés par des valeurs d'essai.
  2. Refusées dans la page ; possibles en ligne de commande avec `--simulation`, marquées comme en 1.
  3. Toujours refusées (le format ne serait essayé que par des données fabriquées dans les essais).
  Recommandation : 1 (même règle qu'en Q28 d, et l'export peut être essayé à l'œil sans bateau).

**k) CSB : quelles sondes, quelle forme.**
  1. **Sondes « valides » seulement** ; rejetées, douteuses, interpolées et à l'estime écartées, leur nombre est
     affiché. **Attention** : les éditions et le filtre de T20 sont faits dans BathyView, et HydroBridge ne les connaît
     pas. Une sonde rejetée dans BathyView **figure donc dans le CSB** ; la page le dit. Forme : **GeoJSON CSB 3.1**
     (un seul fichier, métadonnées comprises).
  2. Comme 1, plus un choix « CSV + métadonnées JSON » (deux fichiers).
  3. Comme 2, et HydroBridge peut lire le fichier `BathyView_edits.json` choisi par l'utilisateur, pour écarter aussi
     les sondes des zones rejetées à la main (pas celles du filtre, qui ne sont que dans la base de BathyView).
  Recommandation : 2 (les deux formes sont acceptées par le DCDB) ; 3 plus tard, si vous transmettez vraiment des
  données.

**l) BathyView.**
  1. **Contacts validés en GPX (Q69 g 2) et en GeoJSON** : bouton « Exporter les contacts validés… » dans la fenêtre
     « Contacts » ; le type de fichier se choisit dans la fenêtre d'enregistrement. Même code que HydroBridge, déplacé
     dans `libs/`. Ni sondes ni CSB depuis BathyView (sa base contient aussi des données de tiers).
  2. GPX seulement.
  Recommandation : 1 (le GeoJSON garde le contour comme un vrai polygone ; coût faible).

**m) GeoJSON des contacts.** Un contact avec contour :
  1. **Un seul objet par contact**, qui réunit le point et le polygone (`GeometryCollection`).
  2. **Deux objets** de même identifiant, un `Point` et un `Polygon`, avec un champ `part` (`point` / `outline`).
  Recommandation : 2 (QGIS sépare proprement points et polygones ; les collections y sont mal prises en charge).
  Champs en anglais comme le CSV : `id`, `kind`, `label`, `note`, `length_m`, `width_m`, `height_m`, `time_utc`,
  `session`, `simulated` ; nom précédé de « SIMULATION » comme dans le GPX.

**n) Textes** : ceux cités ci-dessus, en français, traduits en anglais et en russe.
  1. **Tels quels.** 2. À reprendre.
  Recommandation : 1.

Matériel : aucun. HydroSim : rien à demander pour T19h ; HS-4 (`docs/hydrobridge/taches/HS-4-second-echo.md`) reste à
joindre à la prochaine demande.

- **Recommandation d'ensemble** : a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1, i 1, j 1, k 2, l 1, m 2, n 1.

**Réponse de l'auteur (2026-12-23) à Q71** : oui aux recommandations — a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1, i 1,
j 1, k 2, l 1, m 2, n 1.

Sources : [B-12 éd. 3.0.0](https://iho.int/uploads/user/pubs/bathy/B_12_CSB-Guidance_Document-Edition_3.0.0_Final.pdf),
[schémas CSB](https://csbtools.ccom.unh.edu/assets/schemas/schema_index.html),
[csbschema](https://github.com/CCOMJHC/csbschema),
[guide d'envoi du DCDB](https://www.ncei.noaa.gov/sites/default/files/2025-07/Guidance%20for%20Submitting%20CSB%20Data%20to%20the%20IHODCDB_v2.0%20%283%29.pdf).

## Q72 — 2026-12-24 — T19k : contact repéré depuis la carte, détection automatique (Q56 f 2 et 3) (§ 6.2, points 1 et 4)

Contexte : l'auteur fait passer ces deux points avant T19i. Rien n'est codé.

**Carte.** BathyView n'a qu'un accès en **lecture** à HydroBridge, sans code d'appairage (contrat C2 § 4.2, D8) ; la page
sait déjà ouvrir la fenêtre « Contact ici » (loupe, ombre, contour), et HydroBridge sait trouver le ping qui couvre un
point de la carte (`cursor_at`, Q67).

**Détection, mesurée le 2026-12-24** par un essai rapide hors dépôt (écho plus fort que le fond voisin, suivi d'une zone
plus sombre, sur au moins 2 pings) sur les deux journaux **SIMULÉS** à cibles, 8 min de sonar, 10 passages sur un objet :

| Réglage | Épave (3 m) | Roche (2 m) | Bloc (1 m) | Passages vus | Fausses détections |
|---|---|---|---|---|---|
| prudent | 3 sur 4 | 2 sur 3 | 0 sur 3 | 5 sur 10 | 0 |
| sensible | 3 sur 4 | 3 sur 3 | 0 sur 3 | 6 sur 10 | 2 |

L'épave et la roche sont vues au moins une fois dans chaque journal ; le bloc, visible sur 1 ou 2 pings, jamais. **Les
fausses détections sont sûrement sous-estimées** : le fond simulé n'a ni rides, ni bancs de poissons, ni cailloutis. Seuils
et regroupement choisis sur ces mêmes journaux. Le sonar en direct (Omniscan) n'a pas été mesuré.

**a) Clic droit sur la carte de BathyView : qui crée le contact ?**
  1. **La page de HydroBridge** : l'entrée « Contact ici dans HydroBridge… » demande à la page ouverte d'afficher sa
     fenêtre « Contact ici » sur le ping qui couvre le point ; on y mesure et on enregistre comme aujourd'hui. BathyView
     reste en lecture seule, aucun code à y saisir.
  2. BathyView s'appaire à HydroBridge et a sa propre fenêtre de contact (deuxième loupe à écrire, règle D8 à changer).
  3. Contact propre à BathyView, inconnu de HydroBridge (sans ombre ni ping ; absent des exports de HydroBridge).
  Recommandation : 1.

**b) Aucune page appairée n'est ouverte.**
  1. **BathyView ouvre le navigateur** de son ordinateur sur la page de HydroBridge, à cet endroit ; si ce navigateur n'est
     pas appairé, la page le dit comme aujourd'hui.
  2. BathyView affiche seulement « Ouvrir la page de HydroBridge pour ajouter un contact ».
  Recommandation : 1. Si plusieurs pages appairées sont ouvertes (ordinateur et tablette), toutes proposent le contact par
  un bandeau « Contact demandé depuis la carte : Ouvrir / Ignorer » ; la première qui l'ouvre le retire des autres.

**c) Point couvert par plusieurs passages, ou par aucun.**
  1. **Passage le plus proche**, avec dans la fenêtre « Autre passage (2 sur 3) » pour en changer. Aucun : « Aucun sonar
     latéral à cet endroit ».
  2. Passage le plus proche, sans choix.
  Recommandation : 1 (l'ombre est souvent bien meilleure sur l'un des passages).

**d) Quand la détection travaille.**
  1. **Sur demande**, après le levé : bouton « Chercher des objets » sous les bandes de l'onglet « Échogramme », sur les
     journaux cochés ; jamais lancée seule.
  2. Comme 1, plus en direct pendant le levé.
  3. Automatique à chaque journal relu.
  Recommandation : 1 (2 plus tard, après un essai sur de vraies données).

**e) Ce que devient une détection.**
  1. **Suggestion dans la page seulement** : liste « Suggestions » à part et symbole en pointillé sur les bandes ; « Voir »,
     « Garder… » (ouvre la fenêtre « Contact », puis contact ordinaire envoyé à BathyView), « Écarter » (n'est plus
     proposée). Jamais envoyée à BathyView ni exportée tant qu'elle n'est pas gardée.
  2. Envoyée tout de suite à BathyView comme contact « proposé », où on valide ou rejette.
  Recommandation : 1 (la carte ne se remplit pas de fausses détections ; un « proposé » reste un objet vu par quelqu'un).

**f) Mesures d'une suggestion gardée.**
  1. **Traits de l'ombre déjà placés dans la loupe, à vérifier ou déplacer** ; type « autre » ; hauteur écrite seulement
     quand on enregistre. Pas de contour proposé.
  2. Traits non placés, comme pour un contact fait à la main.
  Recommandation : 1 (l'option annoncée en Q69 c 2 ; rien n'est gardé sans avoir été vu).

**g) Réglage.**
  1. **Liste « Prudente » / « Sensible »**, « Prudente » au départ ; à côté, en permanence : « Aide au repérage : des objets
     peuvent manquer. »
  2. Un seul réglage, sans choix.
  Recommandation : 1.

**h) Sécurité de la navigation.** Le guide et la page disent que l'absence de suggestion ne veut pas dire absence de
danger.
  1. **Phrase de g, et une ligne dans le guide.** 2. Comme 1, plus un avertissement à accepter au premier usage.
  Recommandation : 1.

**i) Textes** cités ci-dessus, en français, traduits en anglais et en russe. 1. **Tels quels.** 2. À reprendre.
  Recommandation : 1.

Matériel : aucun. HydroSim : rien de nécessaire pour T19k ; HS-4 se fait en parallèle, avant T19i.

- **Recommandation d'ensemble** : a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1, i 1.

**Réponse de l'auteur (2026-12-24) à Q72** : oui aux recommandations — a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1, i 1.

## Q73 — 2026-12-24 — T19i : classification des fonds (§ 6.2, points 1 et 4)

Contexte : Q56 h 1 (classes non supervisées, nommées par l'utilisateur). Rien n'est codé. Mesures sur données SIMULÉES :
[`T19i-etude.md`](hydrobridge/taches/T19i-etude.md). L'essentiel :

- le **niveau du latéral, relu dans le journal sans l'égalisation**, sépare les 4 fonds simulés (94 à 99 % de mailles justes) ;
- la **mosaïque actuelle ne le peut pas** (33 à 42 %, le hasard donne 25 %) : l'égalisation efface la nature du fond ;
- `bi` et `e1` séparent vase, sable et fond dur, **pas gravier et roche** ; `e2` ne sert à rien ici ;
- la **texture** ne peut pas être jugée avec HydroSim 0.9.17 ;
- une classe n'est stable qu'à **même appareil, même fréquence, même portée et mêmes réglages**.

PINGMapper classe avec un réseau **entraîné** (supervisé), contrairement à Q56 h 1. La référence devient Hamill et al. 2018.

**a) Où lancer le calcul.**
  1. **Dans HydroBridge, à la demande**, après le levé : bouton « Classer les fonds… » sous les bandes de l'onglet
     « Échogramme », sur les journaux cochés ; aussi en ligne de commande (`sonar --classes`).
  2. Dans BathyView, sur les mosaïques déjà rangées.
  Recommandation : 1 (seul le journal garde le niveau d'origine ; BathyView n'a que l'image égalisée).

**b) Attributs utilisés.**
  1. **Latéral : niveau seul pour l'instant.** Sans latéral : `bi` et `e1` du sondeur, le long de la route seulement. Poids
     de `e2` et de la texture : zéro. Texture ajoutée plus tard si HS-5 montre un gain.
  2. Attendre HS-5 avant de coder.
  3. Tout mélanger dès maintenant (mesuré : le résultat baisse de 94-99 % à 50-68 %).
  Recommandation : 1, et HS-5 faite en parallèle ([`HS-5-texture-du-fond.md`](hydrobridge/taches/HS-5-texture-du-fond.md)).

**c) Sondeur trop grossier** (pas de plus de 2 cm : Ping 1D dès quelques mètres, écrans en eau profonde).
  1. **Refusé** au-delà de 2 cm, avec la raison : « Échantillons trop espacés (17,5 cm) pour classer le fond ». Entre 1 et
     2 cm : accepté, avec « Classes moins sûres en eau profonde » (l'échelle automatique change le pas avec la profondeur).
  2. Accepté avec un avertissement.
  Recommandation : 1 (même dans le meilleur cas, 29 à 45 % des mesures du Ping 1D à 35 m seraient mal classées).

**d) Nombre de classes.**
  1. **Choisi par l'utilisateur, de 2 à 6, 4 au départ** ; changer le nombre refait le calcul.
  2. Trouvé automatiquement (mesuré : 3 à 5 pour 4 fonds).
  Recommandation : 1.

**e) Noms.**
  1. **Dans la page de HydroBridge** : classes rangées de l'écho le plus faible au plus fort, « Classe 1 » à « Classe N » au
     départ ; nom libre, avec une liste d'aide (vase, sable, gravier, roche, herbier, autre). BathyView affiche ces noms et
     les met à jour. Le programme ne propose jamais un nom de lui-même.
  2. Dans BathyView, en surcouche, comme la validation des contacts.
  Recommandation : 1 (un seul endroit ; les exports ont les mêmes noms).

**f) Taille des mailles.** 1. **5 m** (taille mesurée). 2. Réglable de 2 à 20 m. Recommandation : 1.

**g) Couleurs.**
  1. **Six couleurs fixes, lisibles par les daltoniens**, dans l'ordre des classes ; légende avec les noms ; transparence de
     la couche comme pour les autres images.
  2. Couleurs au choix de l'utilisateur, classe par classe.
  Recommandation : 1 (2 plus tard si vous le souhaitez).

**h) Incertitude.**
  1. **Mailles proches de la limite entre deux classes en gris, « Indéterminé »**, avec leur part affichée (« 6 % de mailles
     indéterminées »). Aucun pourcentage de certitude par maille.
  2. Certitude en % au clic (mesuré : trompeuse, un quart des mailles « sûres » peuvent être fausses).
  3. Rien.
  Recommandation : 1.

**i) Journaux classés ensemble.**
  1. **Une session ; journaux cochés de même appareil, fréquence et portée calculés ensemble**, donc mêmes classes. Portée ou
     appareil différent : autre groupe, autre couche, et la page dit que les classes ne se comparent pas.
  2. Plusieurs sessions ensemble.
  Recommandation : 1 (2 demande de savoir que les réglages de l'écran n'ont pas changé, ce que le journal ne dit pas).

**j) Changement de gain pendant le levé** (absent des journaux ; peut créer une fausse limite).
  1. **Avertissement** quand le niveau saute d'un coup sur toute la largeur, avec l'heure ; aucune correction.
  2. Correction automatique (effacerait aussi de vraies limites en travers de la route).
  Recommandation : 1.

**k) Exports** (fichiers seulement, dans la fenêtre d'export de T19h).
  1. **GeoTIFF des classes et légende CSV** (numéro, nom, niveau moyen, surface).
  2. Comme 1, plus les contours en GeoJSON.
  Recommandation : 1.

**l) Phrase de prudence**, toujours visible dans la page et la légende de BathyView, écrite aussi dans les exports.
  1. **« Classes d'écho, non vérifiées : ce n'est pas une nature de fond. À confirmer par un prélèvement ou une image. »**
  2. Comme 1, plus un avertissement à accepter au premier usage.
  Recommandation : 1.

**m) Essai sur de vrais journaux.** Les données simulées ne suffisent pas pour juger la qualité réelle.
  1. **Essai local sur un journal réel que vous choisissez**, lu sur votre disque ; rien dans le dépôt, seuls des chiffres
     sans position dans les documents.
  2. HydroSim seulement ; le guide dit que rien n'a été essayé sur de vrais fonds.
  Recommandation : 1, si vous avez un journal dont vous connaissez le fond.

**n) Textes.** 1. **Tels quels.** 2. À reprendre. Recommandation : 1.

| FR | EN | RU |
|---|---|---|
| Nature du fond (couche) | Seabed type | Тип дна |
| Classer les fonds… | Classify seabed… | Классифицировать дно… |
| Nombre de classes | Number of classes | Количество классов |
| Classe 1 | Class 1 | Класс 1 |
| Indéterminé | Undetermined | Не определено |
| vase, sable, gravier, roche, herbier, autre | mud, sand, gravel, rock, seagrass, other | ил, песок, гравий, скала, морская трава, другое |
| Échantillons trop espacés (17,5 cm) pour classer le fond | Samples too far apart (17.5 cm) to classify the seabed | Слишком большой шаг отсчётов (17,5 см) для классификации дна |
| Classes moins sûres en eau profonde | Classes less reliable in deep water | Классы менее надёжны на большой глубине |
| Classes non comparables : appareil ou portée différents | Classes not comparable: different device or range | Классы несопоставимы: другой прибор или диапазон |
| Niveau changé d'un coup à 10:42 : réglage de l'écran ? | Sudden level change at 10:42: display setting? | Резкое изменение уровня в 10:42: настройка экрана? |
| Classes d'écho, non vérifiées : ce n'est pas une nature de fond. À confirmer par un prélèvement ou une image. | Echo classes, not verified: this is not a seabed type. Confirm with a sample or an image. | Классы эхосигнала, не проверены: это не тип дна. Подтвердите пробой грунта или снимком. |

Matériel : aucun. HydroSim : HS-5, utile mais pas bloquante. Contrat C2 : nouvelle nature `classes`, ajout compatible.

- **Recommandation d'ensemble** : a 1, b 1 (HS-5 en parallèle), c 1, d 1, e 1, f 1, g 1, h 1, i 1, j 1, k 1, l 1, m 1, n 1.

**Réponse de l'auteur (2026-12-24) à Q73** : oui aux recommandations — a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1, i 1, j 1,
k 1, l 1, n 1. **m 2** : pas de journal réel au fond connu ; HydroSim seulement, le guide dit que rien n'a été essayé sur
de vrais fonds. **HS-5** : à envoyer à HydroSim.

## Q74 — 2026-12-24 — T19i : légende des classes de fond dans BathyView, et deux avertissements (§ 6.2, point 1)

Essai à l'œil de l'auteur : « il faudra peut-être revoir la légende ». Corrigé sans question : accents, et une seule
légende par classement (les couches d'un classement remplacé sont retirées).

a) **Présentation de la légende.**
   1. Compacte (recommandé) : couleurs et noms seulement, avec SIMULATION ; la phrase de prudence devient « Classes
      d'écho, non vérifiées » ; appareil, part indéterminée et phrase entière au survol.
   2. Comme maintenant : appareil, noms, part indéterminée et phrase entière.
   3. Dans le bandeau de palette, à la place de l'échelle 0 – 100 % (qui ne s'applique pas aux classes).

b) **Position.** 1. à gauche du bandeau, comme maintenant ; 2. déplaçable à la souris, comme le bandeau (recommandé).

c) **Avertissement « fond uniforme »** quand les classes sont trop proches (0,1 à 0,2 dB sur le fond uniforme simulé).
   1. oui (recommandé) : « Classes très proches : le fond est peut-être uniforme » ; 2. non, guide seulement.

d) **Avertissement « profondeurs différentes »** (67 % de mailles justes quand chaque fond est à sa profondeur, de 6 à
   20 m). 1. oui (recommandé) : « Profondeur très variable : classes moins sûres » ; 2. non, guide seulement.

**Réponse de l'auteur (2026-12-24)** : « oui aux recommandations » : a 1, b 2, c 1, d 1. Codé. Précisions de réalisation :
avec plusieurs couches, la légende compacte garde l'appareil et « Classes non comparables » ; deux sessions du même
appareil affichent « Classes non comparables : sessions différentes » (l'ancien texte, « appareil ou portée différents »,
était faux dans ce cas). « Verrouiller » ne concerne que le bandeau. Les deux avertissements sont dans la page et la ligne
de commande de HydroBridge.

## Q75 — 2026-12-25 — T19i : ajouter la texture au classement des fonds (§ 6.2, point 4)

HS-5 est faite, et la texture montre un gain (Q73 b prévoyait de l'ajouter dans ce cas). Mesures :
[`T19i-etude.md`](hydrobridge/taches/T19i-etude.md) § 8, données SIMULÉES, textures supposées. Question posée parce que
le sens des classes change : deux classes pourront avoir **la même force d'écho** et ne différer que par la texture.

a) **Texture dans le classement** (latéral seulement).
   1. Oui, poids faible de 0,35, pour tous (recommandé) : sable et gravier de même écho 77 → 98 % de mailles justes, fonds à
      des profondeurs différentes 60 à 66 → 89 % ; jusqu'à 2 points perdus quand le fond n'a pas de texture (99 → 97 %).
   2. Oui, avec une case « Tenir compte de la texture » dans la page, décochée au départ.
   3. Non : niveau seul, comme maintenant, jusqu'à un essai sur un vrai journal.

b) **Ordre et affichage des classes**, si a 1 ou a 2.
   1. Toujours rangées de l'écho le plus faible au plus fort, avec une colonne « Texture » (lisse, moyenne, marquée) à côté
      de « Écho (dB) » dans la page (recommandé) ; 2. rien de plus dans la page.

**Réponse de l'auteur (2026-12-25)** : « oui aux recommandations » : a 1, b 1. **Codé, avec un autre calcul du poids** : 0,35
faisait perdre jusqu'à 23 points sur des scènes neuves sans texture, pas 2 comme annoncé en a. Niveau et texture sont
maintenant rapportés à leur bruit (poids 0,8) : 0,8 point perdu au plus sur les neuf scènes neuves (T19i-etude.md § 9).

## Q76 — 2026-12-25 — BathyView suit les couleurs jour, crépuscule et nuit d'OpenCPN (§ 6.2, point 1)

Reportée en Q45, acceptée le 2026-12-25. Seul l'affichage change : base, réglages enregistrés et exports restent les mêmes.

**Vérifié dans l'API 1.21 et le code d'OpenCPN 5.14.2.**
- OpenCPN appelle `SetColorScheme` à chaque changement et une fois au démarrage, mais pas quand BathyView est activé en
  cours de route : le mode est alors lu avec `GetAppColorScheme` (API 1.19 et suivantes). « RGB » est traité comme le jour.
- Rien n'est assombri à notre place sur la carte. OpenCPN multiplie ses cartes MBTiles par 0,8 (crépuscule) et 0,3
  (nuit), et ses propres couleurs (`GetDimColor`) par 0,5 et 0,25. En ENC, le fond profond passe de 212, 234, 238 à
  7, 7, 7 dans les deux modes, et les sondes deviennent claires sur fond noir.
- `DimeWindow` grise les fenêtres, mais laisse des textes foncés sur gris foncé la nuit (contraste 2,0) et ne change ni
  nos courbes, ni nos couleurs fixes. Elle ne fait rien sous macOS ni quand le système est déjà en couleurs sombres.

**Ce que BathyView dessine.**

| Élément | Aujourd'hui | Choix |
|---|---|---|
| Couleurs de profondeur, ombrage, zones interpolées | palette de l'utilisateur | b, h |
| Imagerie : mosaïques, intensité, dureté | gris, cuivre ou sépia | b |
| « Nature du fond » et sa légende | six couleurs et gris, fond de légende sombre | b, d |
| Sondes chiffrées ; isobathes et leurs valeurs | encre foncée à halo blanc ; couleur de l'utilisateur | c |
| Bandeau de palette et de marée | fond sombre, texte blanc | b, c |
| Étiquette de lecture près du curseur | texte foncé sur blanc | c |
| Sondes du direct, sondes rejetées, zone d'édition, contacts, curseur de l'échogramme | couleurs vives, filets blancs | e |
| SIMULATION, GNSS à l'estime, déconnecté, sondes rejetées limitées | texte blanc sur fond de couleur | e |
| Dix fenêtres, dont deux avec une courbe (marée, niveau d'eau) | couleurs du système, courbes sur blanc | f, g |

Maquette (données SIMULÉES, hors dépôt) : fichier donné dans la session. Les valeurs ci-dessous en viennent ; elles
seront ajustées à votre essai à l'œil. Contraste : rapport entre clair et foncé, 1 = invisible.

a) **Réglage.**
   1. Aucun : BathyView suit OpenCPN (recommandé, comme dans Q45).
   2. Une case « Suivre les couleurs d'OpenCPN », cochée au départ.
   3. Deux curseurs, luminosité au crépuscule et la nuit.

b) **Assombrissement des couches et de leurs légendes** (même calcul pour la carte et la légende).
   1. × 0,5 au crépuscule, × 0,25 la nuit, comme les couleurs propres d'OpenCPN (recommandé).
   2. × 0,8 et × 0,3, comme ses cartes MBTiles : au crépuscule, bien plus clair qu'une ENC, dont le fond est noir.

c) **Sondes chiffrées, isobathes et étiquette du curseur.**
   1. Inversées au crépuscule et la nuit, comme en ENC : chiffres clairs à halo noir ; isobathes éclaircies dans leur
      teinte, avec un fin bord noir (recommandé). Contraste des chiffres la nuit : 3,4.
   2. Assombries comme le reste : contraste 1,9 ; isobathes invisibles sur une ENC quand les couleurs sont masquées.

d) **« Nature du fond ».** Avec b seul, le violet de la classe 1 se confond la nuit avec le fond noir de l'ENC
   (contraste 1,0) : on croirait qu'il n'y a pas de donnée.
   1. Luminosité minimale pour les classes trop sombres, même teinte, sur la carte et dans la légende (recommandé).
   2. Comme les autres couches.

e) **SIMULATION, autres bandeaux et symboles** (direct, contacts, curseur de l'échogramme, édition).
   1. Moins assombris que les couches, environ × 0,55 et × 0,4, texte clair (recommandé). SIMULATION reste rouge :
      contraste 7,2 au crépuscule et 5,1 la nuit.
   2. Assombris comme les couches.
   3. SIMULATION garde ses couleurs de jour : très visible, mais éblouit la nuit.

f) **Fenêtres.**
   1. Fond gris d'OpenCPN (`DimeWindow`), textes remis à un contraste d'au moins 3,5, courbes sur fond sombre (recommandé).
   2. `DimeWindow` seule : textes peu lisibles, courbes blanches.
   3. Fenêtres inchangées.

   Dans tous les cas, les messages, le choix de fichier et le choix de couleur restent ceux du système. Sous macOS et quand
   le système est déjà en couleurs sombres, OpenCPN ne touche pas aux fenêtres : seules nos courbes et nos couleurs fixes suivent.

g) **Couleurs dans la fenêtre des réglages** (tableau de la palette, couleur des isobathes, zone de sécurité).
   1. Tableau de la palette assombri comme la carte ; la vraie couleur de jour paraît quand on la modifie, et c'est elle qui
      est enregistrée (recommandé).
   2. Toujours les couleurs de jour : exactes, mais claires la nuit et différentes de la carte.

h) **Palette « ENC OpenCPN (S-52) ».**
   1. Assombrie comme les autres : les cinq teintes restent distinctes (recommandé).
   2. Vraies couleurs S-52 du crépuscule et de la nuit : identiques à l'ENC, mais la nuit ses quatre teintes d'eau se
      réduisent à deux.

- **Recommandation d'ensemble** : a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1. Aucun texte nouveau dans l'interface.

**Réponse de l'auteur (2026-12-25)** : « oui aux recommandations » : a 1, b 1, c 1, d 1, e 1, f 1, g 1, h 1.

Précisions de réalisation : les **sondes du direct** (rangées en e) suivent l'assombrissement des couches, pour garder les
mêmes couleurs que le bandeau ; leur contour et les sondes rejetées suivent e. Les isobathes sont réglées sur la luminosité
perçue (contraste d'au moins 2 sur leur bord noir). Les boutons « couleur des isobathes » et « zone de sécurité » montrent la
couleur de jour ; seul le tableau de la palette est assombri. L'image d'un contact est assombrie comme la mosaïque.

**Codé le 2026-12-25** ; essai à l'œil de l'auteur sous Windows : « l'affichage m'a l'air bon ». Contrôles : MSVC x86 et x64,
WSL (GCC 12, GCC 14, Clang 19, Clang ASan + UBSan), 0 avertissement ; CI verte sur les 9 plateformes (commit `cafb5e4`,
run 51803169882).

## Q77 — 2026-12-26 — Paquet d'essai dev.200 pour les testeurs (§ 6.2, points 1, 3 et 5)

Demande de l'auteur : un paquet d'essai de BathyView et de HydroBridge, comme `dev.122` (Q54). Source : commit `cafb5e4`, le
dernier de `main` avec une CI verte (run 51803169882, n° 200). Tout est dans `dist/dev.200/` (hors dépôt), avec
`SHA256SUMS.txt`. **Rien n'est envoyé ni publié** : l'envoi est fait par vous.

| Paquet | Origine |
|---|---|
| BathyView : Windows, macOS, Debian 12 et 13 (x86_64, arm64), Debian 12 armhf | CI |
| HydroBridge macOS universel | CI |
| HydroBridge Windows x64 et Linux x86_64 (Debian 12) | compilés ici depuis le même commit (87 essais réussis sur chacun) : la CI les essaie, mais n'en garde pas de paquet |
| HydroBridge Raspberry Pi (arm64) | **aucun** : essayé par la CI, paquet non gardé, non compilé ici |

**a) Plateformes.**
  1. **À chacun le fichier de son système**, BathyView et HydroBridge ; Raspberry Pi : BathyView seul.
  2. BathyView seul pour tous ; HydroBridge à ceux qui le demandent.
  3. Attendre un HydroBridge pour Raspberry Pi (voir b).
  Recommandation : 1 (HydroBridge est annoncé comme facultatif dans le message).

**b) Paquets HydroBridge gardés par la CI** (Windows x64, Debian 12 x86_64 et arm64). Ils seraient téléchargeables depuis la page
publique des Actions par tout compte GitHub, comme ceux de BathyView et de HydroBridge macOS.
  1. **Oui, pour le prochain paquet d'essai** (celui-ci part tel quel).
  2. Oui, maintenant : nouvelle CI, tous les fichiers changent de numéro.
  3. Non : compilation locale à chaque fois, sans Raspberry Pi.
  Recommandation : 1.

**c) Testeurs.** Le dépôt ne connaît que ceux-ci ; je ne sais pas si certains sont la même personne, ni ce qu'ils ont répondu
depuis.

| Testeur | Fichiers | À essayer d'abord |
|---|---|---|
| Mike (Windows, OpenCPN 5.14.2) | Windows | réimporter le levé « WCoast » avec le filtre des sondes aberrantes ; questions sur la bande blanche (Q64 g) |
| Testeur macOS (T15) | macOS | l'import et le chargement de BathyView, le lancement de HydroBridge (aucun résultat noté depuis `dev.104`) |
| Testeur du XYZ de plus de 2 Go (Q54) | selon son système | le même import, si `dev.122` n'a pas été essayé (aucun retour noté) |
| Baikal (levé d'un lac déjà fourni pour PersonalDepth) | selon son système | **à qui demander d'abord un journal de sonar latéral** au fond connu, au moins par endroits, si son sondeur en a un |

  1. **Ces testeurs seulement**, par message privé.
  2. En plus, un appel aux journaux de sonar latéral sur le forum, sans le paquet (texte à écrire).
  3. Paquet et appel sur le forum.
  Recommandation : 1 d'abord ; 2 si personne n'a de journal au fond connu.
  À me dire : d'autres testeurs, et qui a un sonar latéral.

**d) Ce qu'on demande à tous**, dans cet ordre :
  1. un vrai journal de sonar latéral dont la nature du fond est connue (aucun n'a encore servi à juger les classes de fond, Q73 m) ;
  2. l'installation et un import habituel ;
  3. les couleurs de nuit sous macOS et Linux (vues sous Windows seulement, Q76).
  Recommandation : ainsi. Seul le point 1 est mis en tête du message.

**e) Journaux reçus.** Le message promet : envoyés à vous seul, privés, jamais dans le dépôt. Je propose de les ranger dans
`D:\Bathymetry\Essais\journaux-testeurs\` et de n'écrire dans les documents que des chiffres sans position ni nom.
  1. **Ainsi.** 2. Autre endroit.
  Recommandation : 1.

**f) Messages** (dans `dist/dev.200/messages/`, pas dans le dépôt public) : `message-testeurs.md` (français et anglais) et
`message-mike.md` (anglais, à ajouter pour Mike : filtre, quatre questions sur la bande blanche ; il dit qu'elle n'a pas été
reproduite et que ce paquet ne prétend pas la corriger).
  1. **Tels quels.** 2. À reprendre.
  Recommandation : 1, après votre lecture.

- **Recommandation d'ensemble** : a 1, b 1, c 1, d ainsi, e 1, f 1.

**Mise à jour (2026-12-27)** : `dev.201` remplace `dev.200` (ajouts pour la Nouvelle-Zélande, Q78). Source : commit `920494b`,
CI verte (run 52113009989, n° 201). Fichiers dans `dist/dev.201/`, mêmes origines que ci-dessus (HydroBridge Windows et Linux
compilés ici, 87 essais réussis sur chacun). Pas de release GitHub (décision de l'auteur). Les points a à f valent pour `dev.201` ;
le message pour Mike a en plus une partie sur les marées et trois questions (port le plus proche, GPS RTK, marée du fichier
« WCoast »).

**g) Libellé de la source de marée** (interface) : il dit encore « Marégraphe en ligne : hauteur observée (France, États-Unis) ».
  1. **« Marégraphe ou port en ligne (France, États-Unis, Nouvelle-Zélande) »**, dans le prochain paquet.
  2. Le laisser.
  Recommandation : 1. En attendant, le message pour Mike le signale.

**Réponses de l'auteur (2026-12-27) à Q77** : messages envoyés à Mike (avec `dev.201`) et à Baikal (sans fichier : on lui
demande d'abord son système et ses instruments ; les fichiers et une notice suivront) ; b : oui, la CI garde les paquets
HydroBridge Windows x64, Linux x86_64 et arm64 ; g : « Marégraphe ou port en ligne », sans pays (d'autres seront ajoutés).
Reste : les autres testeurs (c).

## Q78 — 2026-12-27 — T18 : Nouvelle-Zélande (LINZ, GeoNet, NZGeoid2016), avant l'envoi à Mike (§ 6.2, points 1 et 4)

**Décisions de l'auteur (2026-12-27)** : pas de release GitHub pour l'instant ; ajouter avant l'envoi à Mike les
prédictions LINZ (1), les marégraphes GeoNet (2), NZGeoid2016 (3) et les ports secondaires (4). T18 (Q55) est reprise.

**Fait** : 1 à 4 (voir DECISIONS, 2026-12-27).

**a) Ports secondaires** : CSV de l'almanach 2026-27 fourni par l'auteur (2026-12-27) ; 273 ports ajoutés, 32 laissés de
  côté (données incomplètes chez LINZ). Table à refaire chaque année, en juillet.

**b) Textes et place à valider à l'œil** : réseaux « GeoNet — Nouvelle-Zélande, hauteurs mesurées » et « LINZ —
  Nouvelle-Zélande, marée prédite » dans la fenêtre des marégraphes ; « NZVD2016 (altitudes de Nouvelle-Zélande) :
  NZGeoid2016 » en dernier dans « Z du fichier » ; NZGeoid2016 dans *Données externes* ; avertissement « zéro du
  marégraphe estimé d'après les prédictions LINZ sur ± 7 jours ».
  Recommandation : ainsi.

**c) Mode « le plus proche ».**
  1. **Marégraphe mesuré s'il est à moins de 30 km, sinon port prédit le plus proche.**
  2. Toujours la prédiction, le marégraphe seulement s'il est choisi.
  Recommandation : 1.

**d) Zéro estimé de GeoNet** (compromis visible) : les effets de la météo de plus de deux semaines environ sont perdus.
  1. **Garder, avec l'avertissement affiché.**
  2. Ne garder que les prédictions LINZ.
  Recommandation : 1.

**Réponse de l'auteur (2026-12-27) à Q78** : b à d, oui aux recommandations (b ainsi, c 1, d 1). Premier essai à l'œil :
NZGeoid2016 téléchargé ; LINZ sans marée, « En attente de données affichées » (base vide) : la marée du centre de la carte
est maintenant calculée sans données. Second essai à l'œil réussi (2026-12-27). Contrôle à Leigh contre 6 marées publiées par
LINZ (1er et 2 janvier 2026) : 0 à 5 min, 6 à 12 cm trop bas.

## Q79 — 2026-12-27 — Notice d'essai pour Baikal, et marée du direct sur un lac (§ 6.2, points 1, 3, 4 et 5)

Brouillon : `dist/notice-baikal/HydroBridge-BathyView-test-guide_dev.202_DRAFT.pdf` (hors dépôt, anglais, 4 pages ; source dans
`source/`). Rien n'est envoyé. Étapes suivies dans HydroBridge `dev.201` (même code que le commit `2f99b88`), BathyView
compilé ici avec le nouveau libellé de marée, et OpenCPN 5.14.2 en anglais ; données de HydroSim, position inventée. Non
essayé : port série, passerelle réelle, macOS, Linux, installation des paquets.

**a) Version envoyée.** `dev.201` affiche encore l'ancien libellé de la marée ; « Online tide gauge or port » vient après.
  1. **Envoyer `dev.202`** (commit `2f99b88`, CI n° 202 verte, HydroBridge pour Raspberry Pi compris) : la notice est écrite pour lui.
  2. Envoyer `dev.201` et remettre l'ancien libellé dans la notice.
  Recommandation : 1.

**b) Marée du direct sur un lac** (défaut trouvé en préparant la notice). Avec « Stations de marée OpenCPN », choix de départ,
le direct prend la station la plus proche **sans limite de distance** : la session simulée en plein Atlantique a été corrigée
avec la marée de Flores (Açores). Sur un lac, les profondeurs rangées seraient fausses ; le brut reste juste. La notice donne un
contournement vérifié : source « FES2022 maillé » sans atlas, d'où « sans marée ».
  1. **Corriger avant l'envoi** : choix « Sans marée (lac, rivière) » dans l'onglet Marée, et pas de station à plus de 30 km en
     direct (seuil de l'avertissement actuel) ; la notice est alors simplifiée.
  2. Envoyer avec le contournement, corriger ensuite.
  3. Laisser ainsi.
  Recommandation : 1, Baikal ayant déjà fourni un levé de lac.

**c) Parties à compléter** (cadres orange en tirets) : système et installation en tête, instruments à la fin.
  1. **Ainsi.** 2. Tout regrouper en tête. 3. Tout regrouper à la fin.
  Recommandation : 1 (l'installation se fait en premier).

**d) Captures de la page de HydroBridge** : fond sombre, comme à l'écran.
  1. **Telles quelles.** 2. Plus petites, pour économiser l'encre si la notice est imprimée.
  Recommandation : 1.

**e) Présentation** : pas de nom d'auteur, de contact ni de logo ; les noms des programmes ne sont pas dits provisoires (le
premier message le dit déjà).
  1. **Ainsi.** 2. Ajouter votre nom ou un contact (à me donner).
  Recommandation : 1.

**Réponse de l'auteur (2026-12-27) à Q79** : d'accord avec a (version corrigée, donc le paquet qui suivra `dev.202`), b 1, c 1,
d 1, e 1. b codé : « Sans marée (lac, rivière) » dans l'onglet *Marée* ; en direct et pour les journaux de HydroBridge, station
OpenCPN à plus de 30 km jamais utilisée, distance donnée dans la ligne *Source*. Essai à l'œil de l'auteur attendu.
Premier essai à l'œil (2026-12-27) : « Sans marée » et les autres sources réussis ; FES2022 restait sur « En attente de données
affichées » avec une base vide (exclu depuis Q78) : calculé maintenant autour du centre de la carte. Second essai réussi (2026-12-27).
Paquet d'essai `dev.203` (commit `d6d260d`, CI n° 203 verte) rangé dans `dist/dev.203/`, notice et brouillon du deuxième message
à jour. Réponses du testeur reçues : les deux cadres de la notice sont remplis (2026-12-28), envoi par l'auteur. À suivre : BathyView
n'est essayé qu'avec OpenCPN 5.14.2, pas avec la branche 5.15.
**Paquet à envoyer : `dev.204`** (commit `a017f84`, CI n° 204 verte), dans `dist/dev.204/`, avec l'outil de rejeu `nmea-replay.zip`.
Il remplace `dev.203`, dont HydroBridge ne relisait pas un brut coupé par un arrêt brutal (données intactes, relues par `dev.204`).

## Q80 — 2026-12-28 — T21 : sondes 3D des `.sl3` (StructureScan 3D), à l'import (§ 6.2, points 1 et 4)

Lecture acceptée le 2026-12-27 ; tâche écrite : `docs/hydrobridge/taches/T21-sondes-3d-sl3.md`. Sur les deux journaux étudiés, les
sondes sont trop hautes, surtout sur les bords (environ 3 m pour 15 m d'eau). Rien n'est codé. T21a et T21b (lecture et calcul,
sans interface) peuvent commencer sans ces réponses.

**a) Import**
  1. **Case « Sondes 3D de la fauchée (approchées) », décochée**, montrée seulement si le journal en contient.
  2. Cochée d'office.
  Recommandation : 1. Décochée, l'import reste celui d'aujourd'hui.

**b) Largeur gardée**, de part et d'autre de la verticale
  1. **Réglable, 45° par défaut**, 70° au plus. À 45°, la fauchée fait deux fois la profondeur.
  2. 70°, comme l'article : plus large, bords faux.
  Recommandation : 1.

**c) Calage au centre** sur la profondeur du sondeur
  1. **Automatique, valeur affichée après l'import.**
  2. Jamais : sondes de l'appareil telles quelles.
  Recommandation : 1. Il corrige le centre, pas la courbure des bords.

**d) Montage** : inversion des bords et angle de montage
  1. **Dans la fenêtre d'import**, visibles quand la case de a est cochée.
  2. Pas de réglage au début.
  Recommandation : 1.

**Réponse de l'auteur (2026-12-28) à Q80** : a 1, b 1, c 1, d 1.
Essai à l'œil réussi (2026-12-28). Codé : case décochée à chaque import, ± 45°, calage affiché dans les informations de la source,
inversion et angle de montage. Paquet suivant `dev.205` (commit `2e32d91`, CI n° 205 verte) : sans T21, pour Mike.

## Q81 — 2026-12-29 — GCC 15 en local, et OpenCPN 5.14.2 sur Ubuntu 26.04 (CLAUDE.md, installations)

GCC 15 est maintenant disponible en local (Ubuntu 26.04 et SDK Flatpak, `docs/essais-locaux.md`).

**a) GCC 15 dans la règle « avant chaque envoi » de CLAUDE.md**
  1. **Ubuntu 26.04 ajouté à la règle** (`Ubuntu2604`, après les deux Debian) ; Flatpak seulement si l'on touche au paquet, à CMake
     ou à l'interface de BathyView.
  2. Les deux à chaque envoi.
  3. Rien de plus : GCC 15 reste contrôlé par la CI.
  Recommandation : 1. Un seul avertissement propre à GCC 15 a été vu jusqu'ici, mais la CI ne compile pas HydroBridge avec lui.

**b) PPA d'OpenCPN dans `Ubuntu2604`**, pour y essayer le paquet Ubuntu de BathyView dans OpenCPN 5.14.2
  1. **L'ajouter**, dans cette distribution seulement.
  2. Ne pas l'ajouter : le paquet Ubuntu reste jamais essayé dans OpenCPN.
  Recommandation : 1.

**Réponse de l'auteur (2026-12-29) à Q81** : a 1, b 1. Règle ajoutée à CLAUDE.md ; PPA ajouté, paquet Ubuntu essayé dans OpenCPN 5.14.2.

## Q82 — 2026-12-29 — Essai du paquet Windows 64 bits dans OpenCPN x64 (§ 6.2, installation sur le poste)

Le paquet `msvc-64` (`dev.212`) a été essayé dans OpenCPN 5.15 x64 sur une machine jetable de GitHub (workflow
`essai-opencpn-x64`, run 52520314407) : import par `opencpn-cmd`, chargement, dessin OpenGL en rendu logiciel (surface, isobathes,
sondes, bandeau), fermeture. Il reste à essayer l'import par la fenêtre d'OpenCPN, l'import d'un XYZ, les fenêtres de BathyView
et une vraie carte graphique. Rien n'a été installé sur le poste.

**Pourquoi ne pas lancer OpenCPN x64 à côté du 5.14** (lu dans le code d'OpenCPN `ac7918b` et 5.14.2 ; cas des deux ensemble non essayé) : les deux
partagent `C:\ProgramData\opencpn` (réglages, journal, routes) et `%LOCALAPPDATA%\opencpn\plugins`.
- La DLL de BathyView porte le même nom en 32 et 64 bits : importer un paquet remplace l'autre.
- L'OpenCPN x64 refuse les plugins 32 bits du 5.14 et laisse un témoin d'échec dans `C:\ProgramData\opencpn\load_stamps`. Le 5.14
  lit ce témoin et refuse à son tour ces plugins, jusqu'à leur réinstallation ou l'effacement du témoin.
- L'installeur x64 propose de mettre à jour l'installation trouvée, donc de désinstaller le 5.14 ; « en parallèle » l'évite.

**a) Où faire l'essai**
  1. **Bac à sable Windows** (déjà activé sur le poste) : Windows jetable, tout disparaît à la fermeture ; ni le 5.14 ni ses
     réglages ne sont touchés. OpenCPN et le composant Visual C++ x64 de Microsoft y seraient installés. Claude prépare le dossier et
     le fichier `.wsb` ; vous regardez l'affichage. Carte graphique partagée avec Windows : OpenGL à confirmer.
  2. Installation sur le poste, en parallèle du 5.14, après copie des deux dossiers partagés, remis en place ensuite.
  3. Pas d'essai sur le poste : rgleason essaie le premier (OpenCPN 5.15 x64), averti de ce qui n'a pas été essayé.
  Recommandation : 1.

**Réponse (2026-12-29)** : 1, bac à sable. Dossier préparé hors du dépôt (`dist/essai-q82-sandbox/`, étapes dans `ESSAI.md`) et lancé
une fois : OpenCPN 5.15 x64 installé et ouvert, OpenGL 4.6 sur la carte graphique (Intel Iris Xe). Import du paquet, import d'un
XYZ, affichage, fermeture et redémarrage : essayés par l'auteur le même jour, tout fonctionne (journal et copie d'écran relus).

## Q83 — 2026-12-31 — T22 : exporter un levé en GeoTIFF (§ 6.2, points 1, 3, 4 et 5)

But : ouvrir un levé de la base dans QGIS, le sauvegarder ou le partager. Rien n'est codé. Maquette (données inventées, hors dépôt) :
`dist/t22/maquette-export.png`.

**Ce que l'étude du code a montré**
- La base garde une profondeur par case, placée au centre de la case : la plus faible sonde pour un import, la **moyenne** pour une
  source « Direct ». Le fichier dira laquelle. Ni incertitude ni nombre de sondes par case.
- **La référence du levé reste exportable sans lien connu avec le niveau moyen** : l'écart ajouté à l'import est retiré à l'export, y
  compris l'écart nul des zones sans surface. Valeurs d'origine retrouvées à 1 ou 2 mm près sur de petites cases. Le refus pour lien
  manquant ne concerne donc que le passage à une **autre** référence.
- Un levé converti à l'import (IGN69 vers zéro des cartes, par exemple) sort au zéro des cartes, pas dans la référence de son fichier.
- La date du levé peut être celle du fichier ou de l'import, quand rien d'autre n'était connu.
- Les réglages d'import enregistrés avec la source contiennent des chemins du poste : ils ne seront jamais écrits.
- Seules les sources venues de HydroBridge portent la marque « simulé » ; un XYZ simulé importé à la main n'est pas reconnu.

```
┌ BathyView — exporter un levé ───────────────────────────────┐
│ Levé                 leve_exemple.xyz                       │
│                      2025-06-14, résolution 1.00 m          │
│ Zone                 (•) Levé entier                        │
│                      ( ) Zone affichée sur la carte         │
│ Référence verticale  [Celle du levé : zéro des cartes    v] │
│ Valeurs              [Altitudes (fond négatif)           v] │
│                      [ ] Inclure les cases interpolées      │
│ Image                8192 × 6144 cases, 192 Mo au plus      │
│─────────────────────────────────────────────────────────────│
│ Avant de partager ce fichier, vérifier la licence du levé : │
│ BathyView ne la connaît pas.                                │
│                                     [Exporter…]  [Annuler]  │
└─────────────────────────────────────────────────────────────┘
```

**a) Que peut-on exporter ?**
  1. **Un levé à la fois.** Bouton grisé si plusieurs sources ou une classe sont choisies.
  2. Plusieurs levés choisis, un fichier chacun dans un dossier.
  3. Aussi la surface fusionnée affichée.
  Recommandation : 1. La fusion mélange des auteurs et des licences ; 2 peut s'ajouter ensuite.

**b) Zone**
  1. **Au choix : levé entier (au départ) ou zone affichée sur la carte.** Carte tournée : rectangle nord en haut qui la contient.
  2. Levé entier seulement.
  Recommandation : 1. Dans les deux cas, résolution complète du levé, même si un fichier `.pdb` est masqué.

**c) Référence verticale**
  1. **Celle du levé au départ ; autres au choix** (zéro des cartes, LAT, niveau moyen, ellipsoïde). Lien manquant sur une partie de la
     zone : message, aucun fichier. Lac : sa référence seulement. Base ancienne non migrée : zéro des cartes seulement.
  2. Celle du levé seulement.
  Recommandation : 1. Pour une autre référence, le fichier cite la surface employée (BathyElli, FES2022, MSS…) et ses auteurs.

**d) Cases interpolées**
  1. **Exclues au départ, case à cocher.** Si elles sont incluses, une deuxième bande marque chaque case : 0 mesurée, 1 interpolée.
  2. Comme 1, mais signalées par une phrase seulement : on ne sait plus lesquelles sont interpolées.
  3. Jamais exportées.
  Recommandation : 1. Les cases comblées entre deux nœuds d'une grille comptent comme mesurées, comme à l'affichage ; le fichier le dit.
  L'affichage des deux bandes dans QGIS est à vérifier à votre essai.

**e) Signe des valeurs**
  1. **Au choix, altitudes au départ** : fond négatif, partie découvrante positive, comme GEBCO et les fichiers BAG de la NOAA.
  2. Au choix, profondeurs au départ : positives vers le bas, comme dans BathyView.
  3. Altitudes seulement.
  Recommandation : 1. Le sens est écrit dans le fichier ; valeurs toujours en mètres.

**f) Projection**
  1. **Web Mercator (EPSG:3857)** : les cases de la base, sans recalcul. Dans QGIS, la taille affichée d'une case dépasse sa taille au sol
     (1,5 fois à 48° de latitude).
  2. WGS84 en degrés : cases recalculées, valeurs déplacées ou répétées.
  Recommandation : 1.

**g) Licence du levé**
  1. **Rappel dans la fenêtre, sans bloquer** (texte de la maquette). Le fichier dit « licence : inconnue de BathyView ».
  2. Case « J'ai le droit de partager ce levé » à cocher.
  3. Aucun rappel.
  Recommandation : 1. Exporter pour soi ne demande pas d'autorisation de partage.

**h) Données simulées**
  1. **`_SIMULATION` imposé dans le nom, `SIMULATION` dans le fichier et dans la fenêtre**, comme pour les contacts.
  2. Export refusé.
  Recommandation : 1.

**i) Bouton**
  1. **« Exporter… » à côté de « Importer… »** dans *Gestion des données*. La rangée est presque pleine à la taille de départ : ses
     boutons passeraient à la ligne quand la place manque.
  2. Même bouton, fenêtre élargie au départ, sans passage à la ligne.
  3. Clic droit sur le levé, sans bouton.
  Recommandation : 1.

**j) Ce que le fichier dit de lui-même**, en anglais pour être lu partout (visible dans les propriétés de la couche de QGIS)
  1. **Nom et date du levé, sens et unité, référence, sorte de valeur, interpolation, licence inconnue, version de BathyView.** Exemple :
     `Survey: leve_exemple.xyz | Date recorded in BathyView: 2025-06-14 | Elevation in metres, positive up | Vertical reference: chart
     datum | Cell value: shoalest sounding | Interpolated cells: excluded | Licence: unknown to BathyView`.
  2. Comme 1, sans le nom ni la date.
  Recommandation : 1. **Jamais** le chemin du fichier d'origine, ni les réglages d'import, ni le nom de l'utilisateur. Le nom du levé est
  souvent celui du fichier importé : il est montré en tête de la fenêtre.

**Décidé sans question (technique)** : écriture dans `libs/geo`, réels de 32 bits, compression sans perte ; mémoire bornée ; au-delà de
4 Gio, variante BigTIFF du format, lue par QGIS et par BathyView ; fichier écrit à part puis renommé, donc rien de partiel après une
annulation, un disque plein ou une erreur ; sondes rejetées non exportées ; progression et « Arrêter » de *Gestion des données*.

**Réponse de l'auteur (2026-12-31) à Q83** : 1 partout (a à j).
Codé. Essai à l'œil de l'auteur réussi (2026-12-31) : OpenCPN, et fichiers exportés ouverts dans QGIS.

## Q84 — 2027-01-01 — T23 : exporter un levé en XYZ (§ 6.2, points 1 et 4)

Demandé par l'auteur le 2027-01-01 ; BAG et S-102 écartés le même jour. Le fichier contient **un point par case**, au centre
de la case (la sonde la moins profonde, ou la moyenne pour le direct) : ce ne sont pas les sondes d'origine, que la base ne garde pas.
Repris de Q83 sans nouvelle question : un levé à la fois, entier ou zone affichée, choix de la référence, altitudes ou profondeurs en
mètres, rappel de la licence, `SIMULATION` dans le nom et le fichier, jamais de chemin local.

| | Question | Options (recommandation en premier) |
|---|---|---|
| a | Coordonnées | **1. longitude et latitude WGS84, en degrés, 8 décimales (environ 1 mm)** ; 2. mètres Web Mercator, comme le GeoTIFF ; 3. mètres UTM, fuseau choisi d'après le levé |
| b | Présentation | **1. `lon lat z` séparés par des espaces, point décimal, après quelques lignes `#` qui donnent le nom, la date, la référence et le sens** (BathyView les saute ; dans d'autres logiciels il faut parfois indiquer le nombre de lignes à sauter) ; 2. données seules dans le `.xyz`, description dans un `.txt` à côté (lu partout, mais les deux fichiers peuvent être séparés) |
| c | Cases interpolées | **1. exclues par défaut ; si on les inclut, 4ᵉ colonne : 0 mesurée, 1 interpolée** ; 2. jamais exportées en XYZ |
| d | Fenêtre | **1. la même fenêtre, avec une liste « Format » en haut : GeoTIFF (par défaut) ou XYZ** ; la taille annoncée devient un nombre de points et une taille, au plus ; 2. un second bouton dans *Gestion des données* |

Un XYZ est bien plus gros qu'un GeoTIFF : environ 35 octets par point, soit 350 Mo pour 10 millions de points.

**Réponse de l'auteur (2027-01-01) à Q84** : b 1, c 1, d 1 ; a : au choix dans la fenêtre, WGS84 (par défaut), Web Mercator ou UTM en mètres.
Codé. Essai à l'œil de l'auteur réussi (2027-01-01).

## Q85 — 2027-01-01 — T24 : exporter la surface fusionnée (§ 6.2, points 1, 3 et 4)

Demandé par l'auteur le 2027-01-01. La surface fusionnée est celle que montre la carte : dans chaque case, la valeur du levé prioritaire
parmi les levés **visibles** ; une valeur mesurée passe avant une valeur interpolée. Un levé grossier voisin d'un levé fin y est répété sur
de petites cases. Repris de Q83 et Q84 : GeoTIFF ou XYZ, choix des coordonnées en XYZ, altitudes ou profondeurs, interpolé exclu par
défaut, jamais de chemin local, `SIMULATION` dans le nom et le fichier dès qu'un levé simulé y contribue.

| | Question | Options (recommandation en premier) |
|---|---|---|
| a | Zone | **1. zone affichée seulement** ; 2. aussi la base entière (fichier vite énorme) |
| b | Taille des cases | **1. liste dans la fenêtre, par défaut celle du levé le plus fin de la zone, avec la taille du fichier annoncée** ; 2. toujours la plus fine ; 3. celle de l'écran |
| c | Référence verticale, commune à tous les levés | **1. zéro des cartes par défaut, les autres au choix** ; 2. niveau moyen par défaut |
| d | Cases sans lien avec cette référence, et lacs | **1. laissées vides, leur nombre est annoncé à la fin** ; 2. export refusé, comme pour un seul levé |
| e | Origine de chaque case | **1. numéro du levé dans une bande (GeoTIFF) ou une colonne (XYZ), et liste des levés (numéro, nom, date) dans le fichier** ; 2. liste des levés seulement ; 3. rien |
| f | Où | **1. même fenêtre, avec un choix en haut : « Levé sélectionné » ou « Surface fusionnée (carte) » ; « Exporter… » reste actif sans sélection** ; 2. un bouton à part |
| g | Licences | **1. rappel qui liste les levés employés avant l'export, sans bloquer** ; 2. même phrase que pour un seul levé |

**Réponse de l'auteur (2027-01-01) à Q85** : b 1, c 1, d 1, f 1, g 1 ; a : zone affichée par défaut, base entière au choix, avec un avertissement si le fichier peut devenir énorme ; e : oui par défaut, case à décocher pour ne pas écrire l'origine.
Codé. Essai à l'œil de l'auteur réussi (2027-01-01), avec deux demandes : dire « pixel » et non « case » ; exporter plusieurs levés sélectionnés, un fichier par levé.
Deuxième essai à l'œil réussi (2027-01-01) ; essais Windows et WSL réussis.

## Q86 — 2027-01-01 — T25 : fiche d'identité de chaque levé (§ 6.2, points 1, 3, 4 et 5)

But : savoir qui a fait chaque levé, avec quoi, comment, sous quelle licence, et si son auteur accepte qu'il soit partagé. Rien n'est
codé. Maquette (données inventées, hors dépôt) : `dist/t25/maquette-fiche.png`.

**Accepté d'avance par l'auteur (consigne de T25)**
- Bouton « Fiche… » de *Gestion des données*, pour un ou plusieurs levés ; aucune question de plus à l'import.
- Champs facultatifs : auteur ou organisme, licence, instrument, méthode, accord de partage, remarque. Date, résolution et référence
  verticale montrées, pas ressaisies.
- Licences : inconnue (par défaut), domaine public ou CC0, CC BY 4.0, CC BY-SA 4.0, CC BY-NC 4.0, Licence Ouverte 2.0, ODbL 1.0, tous
  droits réservés, autre (texte libre).
- Accord : non précisé (par défaut, vaut refus), non, oui ; jamais déduit ; date gardée ; peut être retiré ; rien n'est envoyé.
- Levés déjà importés : fiche vide, aucun message. Plusieurs levés : seuls les champs modifiés changent ; « oui » pour plusieurs :
  confirmation avec leur liste.
- Exports : licence, instrument, méthode et accord toujours écrits ; auteur et remarque seulement si la case est cochée (décochée au
  départ). Le rappel dit la licence, ou qu'elle est inconnue ; il ne bloque jamais. Surface fusionnée : licence et accord de chaque levé,
  jamais une licence unique.

```
┌ BathyView — fiche du levé ──────────────────────────────────┐
│ Levé                 baie_exemple.xyz                       │
│                      2025-06-14, résolution 1.00 m,         │
│                      zéro des cartes                        │
│ Auteur ou organisme  [Association Exemple                 ] │
│ Licence              [CC BY 4.0                          v] │
│ Instrument           [Marque Modèle 200                   ] │
│ Méthode              [Multifaisceau                      v] │
│ Remarque             [Levé fait à marée haute.            ] │
│─────────────────────────────────────────────────────────────│
│ Partage              L'auteur accepte que ce levé soit      │
│                      partagé :                              │
│                      ( ) Non précisé (vaut refus)           │
│                      ( ) Non                                │
│                      (•) Oui                                │
│                      Noté le 2027-01-01. L'accord peut être │
│                      retiré à tout moment.                  │
│ Rien n'est envoyé : BathyView note seulement ce choix. Tous │
│ les champs sont facultatifs.                                │
│                                   [Enregistrer]  [Annuler]  │
└─────────────────────────────────────────────────────────────┘
```

**Textes nouveaux** (anglais et russe après accord)
- Bouton : « Fiche… » ; infobulle : « Auteur, licence, instrument, méthode et accord de partage des levés sélectionnés ».
- Licence « Autre… » : un champ « Texte de la licence » apparaît ; infobulle : « Écrit dans les fichiers exportés ».
- Plusieurs levés : « (valeurs différentes) » ; « Seuls les champs modifiés sont changés. »
- Confirmation : « Noter que l'auteur accepte le partage de ces %d levés ? », la liste, « Rien n'est envoyé. L'accord peut être retiré à
  tout moment. » ; « Non » est le bouton par défaut.
- Export, case : « Écrire l'auteur et la remarque (peuvent contenir des données personnelles) ».
- Rappel, un levé : « Licence de ce levé : CC BY 4.0. Accord de partage : oui (2027-01-01). » puis « Avant de partager ce fichier, vérifier
  que la licence le permet. » ; licence inconnue : « Licence de ce levé : inconnue. Accord de partage : non précisé. » puis « Avant de
  partager ce fichier, demander à l'auteur du levé. »
- Rappel, plusieurs levés ou surface fusionnée : licence et accord de chacun dans la liste, puis « Licence inconnue : %d levé(s) sur %d.
  Partage non accepté ou non précisé : %d sur %d. »
- Fichiers exportés, en anglais comme aujourd'hui : `Licence: CC BY 4.0`, `Instrument: unknown`, `Method: multibeam echosounder`,
  `Sharing agreement noted in BathyView: yes (2027-01-01)` ou `not stated (counts as no)` ; surface fusionnée : `Licences: no single
  licence, see each survey`.

**Ce que l'étude du code a montré**
- Aucun fichier lu par BathyView ne donne une marque et un modèle complets. Au mieux : `.sl2` / `.sl3` = Lowrance, Simrad ou B&G, sans
  pouvoir dire lequel ; journaux Humminbird et Garmin = la marque ; HydroBridge = le nom du sondeur dans sa configuration (« Ping 1D »
  par exemple).
- **Un `.pdb` copié contient déjà le chemin d'origine des fichiers importés**, donc parfois le nom de l'utilisateur du poste. Cela existe
  depuis le début et ne concerne pas les exports. Le corriger serait une autre tâche.
- Si la case « Écrire de quel levé vient chaque pixel » est décochée (Q85 e), le fichier fusionné ne contient aucune liste de levés : il
  n'y a alors pas d'endroit où écrire la licence de chacun (question d).

**Questions que la consigne ne règle pas**

| | Question | Options (recommandation en premier) |
|---|---|---|
| a | « Retirer » un levé, puis réimporter plus tard le même fichier | **1. la fiche est effacée avec le levé ; le nouvel import a une fiche vide** : un accord ou un nom ne reste pas sans qu'on le voie ; 2. la fiche est gardée et reprise |
| b | Un fichier `.pdb` copié seul chez quelqu'un d'autre | **1. il emporte licence, instrument, méthode et accord, mais ni auteur ni remarque** (même règle que les exports) ; 2. toute la fiche ; 3. rien de la fiche. Dans les trois cas, copier le dossier entier de la base emporte tout |
| c | Instrument lu dans le fichier ou reçu de HydroBridge | **1. montré sous le champ avec son origine et un bouton « Reprendre » ; rien n'est rempli sans ce clic** ; 2. champ rempli d'avance avec la mention « lu dans le fichier », gardé seulement si on enregistre |
| d | Surface fusionnée exportée sans l'origine des pixels | **1. une ligne de décompte, sans nom de levé : `Licences of the surveys used: CC BY 4.0 (2), unknown (1); sharing: yes (1), no or not stated (2)`** ; 2. seulement `several surveys, licences not listed` |
| e | Voir les fiches dans *Gestion des données* | **1. deux lignes sous la liste, pour le levé sélectionné** ; 2. aussi deux colonnes « Licence » et « Partage » dans la liste, qui en a déjà 12 |

**Comportements prévus, sauf avis contraire**
- Un réimport qui remplace plusieurs levés aux fiches différentes : chaque champ vient de la fiche modifiée le plus récemment où il est
  rempli ; l'accord n'est « oui » que si tous les levés remplacés étaient à « oui ».
- La méthode n'est pas proposée d'après le type de levé choisi à l'import : ce réglage sert à l'interpolation et confond multifaisceau et
  lidar.
- Une version plus ancienne de BathyView lit la base comme avant et ignore les fiches. Si c'est elle qui réimporte un levé, la fiche est
  rattachée au nouveau levé par le chemin du fichier à la réouverture, sauf si plusieurs levés ont ce chemin.
- L'imagerie (`.pdi`) n'a pas de fiche dans cette tâche : elle n'est ni dans *Gestion des données*, ni dans ces exports.

**Réponse de l'auteur (2027-01-01) à Q86** : maquette et textes acceptés, 1 partout (a à e).
Codé, avec trois écarts à la maquette : valeurs de partage différentes, un choix « Valeurs différentes : ne rien changer » est coché (sans
lui, un passage au clavier cocherait « Non précisé ») ; vider un champ aux valeurs différentes demande confirmation ; marque déduite de
l'extension annoncée « D'après le format du fichier ». Ajout : « Retirer » prévient que la fiche sera effacée aussi.
Essai à l'œil réussi (OpenCPN et QGIS, 2027-01-02).
