# Contrat C2 — sondes et échanges HydroBridge → BathyView (v0.27)

Statut : **v0.27 du 2026-12-24** (classes de fond, T19i, A-VALIDER Q73).
Protocole **2.0** (types ajoutés, compatibles) ; les commandes
de la page web (types ajoutés, `proto` 2.1) sont décrites à part : [`hydrobridge/interface-commande.md`](hydrobridge/interface-commande.md).
Implémenté :
`hello`, `status` (avec `products`), `soundings`, `journal`, `session_end`, `tiles` et ses binaires joints,
`fetch` (sondes, tuiles, contacts), `fetch_end`, `error`, `cursor`, `cursor_at`, `contacts`, `contact_at`, `contact_at_ok` — messages dans `libs/c2` (une seule implémentation pour les deux
produits), découpage en tuiles dans `libs/geo`, transport WebSocket dans `libs/net` (CivetWeb 1.16), service dans
`apps/hydrobridge/src/service/`, client du direct dans BathyView.

Changements de la v0.27 depuis la v0.26 (T19i, A-VALIDER Q73 ; ajout compatible, protocole 2.0 inchangé) :
- Nature **`classes`** de `status.products` et de `tiles` (§ 4.3) : classes d'écho **non vérifiées**, nommées par
  l'utilisateur. Champs ajoutés au produit : `classes`, `undetermined`, `device`. Un client antérieur les ignore.
- Un produit peut **quitter** `status.products` puis revenir, même avec le même `rev` : ses `seq` repartent de 1.

Changements de la v0.26 depuis la v0.25 (T19k, A-VALIDER Q72 a 1, b 1, c 1 ; ajout compatible, protocole 2.0 inchangé) :
- **`contact_at`** (BathyView → HydroBridge) et **`contact_at_ok`** (§ 4.3) : « Contact ici dans HydroBridge… » du menu
  de la carte. BathyView reste **en lecture seule** : rien n'est créé ni changé ; HydroBridge prévient les pages
  appairées, où l'on mesure et enregistre comme d'habitude. Un HydroBridge antérieur répond `refused` ou `invalid`.

Changements de la v0.25 depuis la v0.24 (T19e suite, A-VALIDER Q70 b ; ajout compatible, protocole 2.0 inchangé) :
- **`outline`** facultatif dans un contact de `contacts` : contour de l'objet au sol, `[[lat, lon], …]` de 3 à 64
  sommets (polygone fermé implicitement, WGS84). Avec un contour, `lat` / `lon` sont son centre (centre de gravité de
  la surface) et `size_m` garde la longueur et la largeur saisies (par défaut celles du plus petit rectangle qui
  contient le contour). Absent : pas de contour. Contour mal formé (moins de 3 ou plus de 64 sommets, sommet hors
  limites) : message refusé comme les autres champs. Un client v0.24 l'ignore.

Changements de la v0.24 depuis la v0.23 (T19e, A-VALIDER Q69 ; ajouts compatibles, protocole 2.0 inchangé) :
- **`contacts`** servi (§ 4.3) : contacts repérés dans l'échogramme de la page (`origin` `operator`), un produit
  `contacts` par session (UUID stable tiré de « hydrobridge/contacts/<session> »). Champ `session` du message : la
  session du contact quand ce n'est pas celle du `status`. Partent vers les abonnés à « contacts » : ceux de la session
  servie, et ceux de toute session où un contact est ajouté, modifié ou supprimé depuis la page (A-VALIDER Q69 h).
  Un message par contact ; vignette PNG jointe (§ 4.4), à couleurs indexées, au plus 512 × 512 pixels et 256 Kio ;
  `size_m` : `[longueur, largeur, hauteur]`, `null` pour une valeur inconnue ; `recipe` facultative (`sonar`,
  `direct`). Au plus 64 contacts par message ; nom ≤ 400 octets, note ≤ 8 000.
- **`seq` des contacts** : croît à chaque changement du produit, **pas forcément de 1** (pas de `fetch` sur un trou :
  un `resume` ou un `fetch` rend l'état présent, sans l'historique). `resume.contacts` (produit → dernier `seq`) :
  contacts changés depuis ; `seq` du client plus grand que celui du produit (session recréée) : tout renvoyé.
  `fetch.contacts` accepté pour toute session servie. Le client applique les messages dans l'ordre d'arrivée ; le
  rangement est idempotent.
- **`status.products`** : produit `contacts` avec `seq` (dernier) et `session`, présent même au repos.
- Lecture (`libs/c2`) : message sans binaire mal formé ignoré ; message annonçant des vignettes mal formé, ou
  vignette illisible : connexion fermée puis reprise par `resume`.

Changements de la v0.23 depuis la v0.22 (A-VALIDER Q66 a 1, b 1 ; aucun type ni champ nouveau, protocole 2.0
inchangé, BathyView inchangé) :
- **`cursor_at`** (§ 4.3) cherche aussi les **pings des sonars en direct** de l'enregistrement en cours (route de
  chaque connexion tenue à jour au fil des pings, même position que le curseur ; réponse `log` « live:<connexion> »,
  `alignment` `live`) et accepte un point **dans la fauchée d'un sonar latéral** (voies 3, 4, 5 des journaux, voie 5
  de l'Omniscan) : ping dont la portée du bord couvre le point, en travers du cap, à toute distance de la route ;
  `distance_m` peut alors dépasser `radius_m`. Priorité (A-VALIDER Q67 2) : ping à moins d'un tiers de `radius_m`
  (trace visée), puis fauchée, puis rayon ; dans chaque classe, le plus proche. `no_logs` : aucun journal relu ni
  sonar en direct.

Changements de la v0.22 depuis la v0.21 (T19d, A-VALIDER Q60 ; aucun type nouveau, valeurs et sources ajoutées,
protocole 2.0 inchangé, BathyView inchangé) :
- **Sondes du direct avec attributs** (§ 2, § 4.3, § 6) : le flux d'un sondeur **Ping 1D** (connexion `ping1d`,
  capteur « Sondeur <connexion> (Ping 1D, <transport>) ») remplit les colonnes `bi`, `e1`, `e2` (valeurs brutes, non
  normalisées ; `e2` absent (null) quand le 2ᵉ écho est hors de la portée de l'appareil) ; `chan` 0 et `f_khz` 115
  dans `status.streams` ; `.hbj` avec le masque d'extension pour ce flux seulement.
- **Mosaïque en direct d'un sonar ouvert** (`tiles`, `status.products`) : l'Omniscan 450 d'une connexion
  `omniscan450` donne un produit `mosaic` en direct (règles de la v0.21), `log` = nom de la connexion, `chan` 5,
  `f_khz` 450 ; identifiant stable (session + connexion) ; jamais remplacé par une mosaïque de post-traitement.
- **`cursor`** d'un ping en direct (échogramme en direct de la page) : `log` « live:<connexion> », `alignment`
  **`live`** (heure GNSS de HydroBridge : `t_gnss_us` = `t_log_us`), `ping` **−1** (pas de numéro de trame),
  `position.source` `hydrobridge` (point de navigation au ping ; `transducer` : décalage de la connexion appliqué)
  ou `none`. `cursor_at` ne cherche pas dans les pings en direct (le fait depuis la v0.23).

Changements de la v0.21 depuis la v0.20 (T19b, A-VALIDER Q56 a 1, b 1, c 1 ; règles d'envoi d'un produit qui change,
aucun champ ni type nouveau, protocole 2.0 inchangé, BathyView inchangé) :
- **Mosaïque en direct** (§ 4.3, `tiles` et `status.products`) : produit `mosaic` qui se construit pendant le levé
  (première source : `hydrobridge rejeu --servir --sonar <journal>`, un journal d'écran relu au rythme du rejeu).
  Même identifiant que la mosaïque de post-traitement du même journal (`sonar --mosaique`) ; `rev` fixe pendant le
  levé ; étirement des niveaux figé quand les 300 premiers pings sont placés (rien n'est envoyé avant) ; au plus un
  envoi par seconde et par produit (tuiles changées depuis l'envoi précédent, en lots d'au plus 64 : plusieurs
  messages de suite si besoin) ; une tuile peut être renvoyée : **la dernière reçue remplace la précédente** ; elle
  est alors retirée de son lot précédent (un lot peut devenir vide ; un `fetch` ou un `resume` ne ramène jamais une
  version périmée) ; `final` au dernier envoi. La mosaïque de post-traitement du journal la remplace (`rev` changé).
- `status.products` d'une mosaïque en direct : `grid` et `bbox` grandissent avec la mosaïque, `level` et `stretch` ne
  changent pas, `final` faux jusqu'au dernier envoi ; status envoyé au premier envoi, au dernier et, quand l'emprise
  grandit, au plus toutes les 5 s. `tiles` : tuiles distinctes envoyées jusque-là.
- Rejeu servi : les tuiles d'une mosaïque en direct partent pendant le rejeu (marquées `replay`) ; celles des
  mosaïques de post-traitement restent envoyées une fois les sondes rejouées.

Changements de la v0.20 depuis la v0.19 (T16, A-VALIDER Q53 ; ajouts compatibles, formats des sondes et du `.hbj`
inchangés) :
- **`cursor`** (§ 4.3, HydroBridge → clients abonnés à « cursor ») : ping désigné dans l'échogramme d'un journal
  d'écran relu (heure GNSS recalée, position par la navigation de HydroBridge, profondeur…), poussé quand une page
  pose le curseur (`origin` `echogram`) ou quand la carte le demande (`origin` `map`) ; dernier curseur envoyé à un
  client qui s'abonne, après `status` ; `{"clear":true}` quand il est retiré.
- **`cursor_at`** (§ 4.3, BathyView → HydroBridge) : ping le plus proche d'un point de la carte ; lecture libre comme
  `fetch` (§ 4.2 : BathyView envoie maintenant `hello`, `fetch` et `cursor_at`, toujours aucune commande de
  configuration ni d'acquisition) ; réponse : le `cursor` avec `req`, ou `error` (`not_found` avec `reason`,
  `invalid`, `failed`).
- `error` : champ facultatif `reason` ; codes `not_found` et `failed` ajoutés.
- `status` d'un service **au repos qui n'a encore rien enregistré** : `session` null accepté par le lecteur de
  `libs/c2` (`state` `idle` seulement ; avant : le client restait « en connexion ») ; les sondes déjà reçues restent.

Changements de la v0.19 depuis la v0.18 (T14f ; ajouts compatibles, formats inchangés) :
- **Colonnes `bi`, `e1`, `e2`, `chan`, `f_khz` remplies** (§ 2, § 4.3, § 6) pour les **sondes d'un journal d'écran**
  (`hydrobridge sonar --sondes`) : méthode et normalisation décrites au § 2 (« Attributs de fond : méthode ») ;
  journal `.hbj` de post-traitement `<journal>[_SIMULATION].sondes.hbj` (masque bits 2 à 6, enregistrements de 52
  octets), recette `sonar/0.3`.
- **Flux des journaux d'écran** (§ 4.3) : identifiants 3000 à 4095 choisis par la commande (8 par journal, voie
  ajoutée), capteur `<journal>/<voie>` ; ajoutés à `status.streams` de la session (avec `chan`, `f_khz`), servis par
  `fetch` et `resume` comme les autres flux, poussés aux abonnés de « soundings » (`replay`) ; en rejeu servi, une
  fois la session rejouée. Un journal recalculé prend de nouveaux identifiants.
- § 4 bis point 5 précisé : couches d'attributs mises en grille par BathyView (jamais dans la base de bathymétrie).

Changements de la v0.18 depuis la v0.17 (T14e ; ajouts compatibles, aucun changement de format des sondes ni du
`.hbj`) :
- **`status.products`** rempli (§ 4.3) : un produit par mosaïque du sonar latéral de la session (`hydrobridge sonar
  --mosaique`) ; champs ajoutés `rev`, `log`, `t0`, `t1`, `bbox`, `grid`, `stretch`, `tiles`, `seq`, `final`.
- **`tiles`** et ses **binaires joints** servis (§ 4.3, § 4.4) : tuiles du niveau natif, au plus 64 par message ;
  `fetch` de tuiles (emprise facultative) et `resume.tiles` servis.
- Points 14 et 18 du § 8 tranchés (lots, fréquence ; transport zlib confirmé en boucle locale, Raspberry Pi à
  mesurer).

Changements de la v0.17 depuis la v0.16 (A-VALIDER Q44 a ; aucun changement de format des messages ni du `.hbj`) :
- Recette « direct » **0.11** (§ 3 bis) : **arrêts d'un serveur Signal K** reconnus (connexion active muette plus de
  0,25 s, puis rafale) ; les valeurs reçues dans la rafale sont **redatées à la cadence de leur source** (positions,
  caps, assiettes, pilonnements, profondeurs, repères d'horloge) ; erreur de temps restante ajoutée à `thu` ;
  profondeurs d'une source irrégulière reçues dans la rafale : état douteux. Identifiant `direct-0.11-<empreinte>`.
  Sans arrêt reconnu : mêmes sondes qu'en 0.10.

Changements de la v0.16 depuis la v0.15 (T12, A-VALIDER Q42 ; aucun changement de format des messages ni du `.hbj`) :
- Recette « direct » **0.10** (§ 3 bis) : sources lues sur un **serveur Signal K** (connexion « signalk », une source
  par `$source` ; flux de sondes « Sondeur `<$source>` ») et **sources ignorées** par connexion (réglage `ignore`) ;
  identifiant `direct-0.10-<empreinte>`. Sans connexion Signal K ni source ignorée : mêmes sondes qu'en 0.9.

Changements de la v0.15 depuis la v0.14 (A-VALIDER Q41 ; aucun changement de format des messages ni du `.hbj`) :
- Recette « direct » **0.9** (§ 2 bis, § 3 bis) : **`tvu`** (incertitude verticale à 95 %) calculée pour chaque
  sonde dont l'immersion est connue : 1,96 × √(a² + (b × profondeur)² + immersion² + pilonnement²), plus le bras de
  levier horizontal × sin 5° quand l'assiette n'est pas appliquée ; identifiant `direct-0.9-<empreinte>`. Mêmes
  positions, profondeurs, états et `thu` qu'en 0.8.
- Réglages `tvu` (section et `sounders[].tvu`) dans `hydrobridge.json` seulement, enregistrés dans le brut, relus par
  `rejeu`.
- Message `soundings` : colonne `tvu` (§ 4.3, déjà permise) remplie ; `.hbj` : bit 0 du masque posé (champ à
  l'octet 28, déjà prévu) ; export CSV : colonne `tvu_m` remplie.

Changements de la v0.14 depuis la v0.13 (A-VALIDER Q40 ; aucun changement de format des messages) :
- Recette « direct » **0.8** (§ 2 bis, § 3 bis) : précision du RTK fixe 0,10 m (au lieu de 0,05) et `thu` +
  vitesse × 0,02 s (erreur de l'instant de la sonde) ; identifiant `direct-0.8-<empreinte>`. Mêmes positions et
  états qu'en 0.7 ; sur l'essai T11, au plus 1 % des sondes au-delà de `thu` dans chaque période.
- Export CSV de HydroBridge : colonne `thu_m` en dernière position.

Changements de la v0.13 depuis la v0.12 (T11b, A-VALIDER Q39 e et f ; protocole 2.0 compatible) :
- Recette « direct » **0.7** (§ 2 bis, § 3 bis) : **`thu`** (incertitude horizontale à 95 %, S-44) calculée pour
  chaque sonde : précision du fix (× HDOP au-delà de 1), + `k` × distance parcourue depuis le début de l'estime, +
  bras de levier × 1° d'erreur de cap ; identifiant `direct-0.7-<empreinte>`. Sans défaut GNSS : mêmes positions et
  états qu'en 0.6, `thu` en plus. `tvu` : recette 0.9 (v0.15).
- Message `soundings` : colonne facultative `thu` (§ 4.3), déjà permise ; un client 2.0 qui ne la lit pas l'ignore.
- `.hbj` (§ 6) : bit 7 du masque `thu`, enregistrement de **56** octets (`thu` en float32 à l'octet 52). Les fichiers
  de 36 ou 52 octets (et ceux de 60 octets, `tests/libs/data/ref_60.hbj`) restent lus ; un lecteur antérieur ignore
  l'octet 52 et le bit 7.
- BathyView lit `thu` (direct et `fetch`) et la garde, sans changer son affichage.

Changements de la v0.12 depuis la v0.11 (T11a, A-VALIDER Q39 a à d ; aucun changement de format des messages) :
- Recette « direct » **0.6** (§ 2 bis, § 3 bis) : **estime de HydroBridge** quand le GNSS se tait ou perd son fix
  (sondes marquées estime, code `fix` 6, « douteux » puis « rejeté » après `dr_max_s`) ; **choix du récepteur** par
  le meilleur fix quand il y en a plusieurs ; **contrôles** (saut de position, position figée, géométrie faible) ;
  identifiant `direct-0.6-<empreinte>`. Réglages `gnss.dr_max_s` et `gnss.k` dans `hydrobridge.json` seulement,
  enregistrés dans le brut et relus par `rejeu` ; point 9 du § 8 fermé.
- Une coupure du GNSS de 6 s ne perd plus de sondes : elles sont placées à l'estime. Les dernières sondes d'une
  capture (après la dernière position) passent aussi à l'estime ; les autres sondes des essais T04 à T10b sont
  inchangées.

Changements de la v0.11 depuis la v0.10 (T10b, A-VALIDER Q38 a ; aucun changement de format des messages) :
- Recette « direct » **0.5** (§ 3 bis) : cap, assiette et pilonnement interpolés entre deux mesures espacées d'au
  plus **1,5 × l'intervalle habituel de leur source** (médiane des 10 dernières secondes), au moins 1 s, au plus
  3 s ; une source à 10 Hz garde 1 s (sondes de la 0.4 inchangées), une assiette à 1 Hz est interpolée jusqu'à
  1,5 s ; identifiant `direct-0.5-<empreinte>`.

Changements de la v0.10 depuis la v0.9 (T10, A-VALIDER Q37 ; aucun changement de format des messages) :
- Recette « direct » **0.4** (§ 3 bis) : chaque mesure placée à l'**instant où elle a été faite** (heure du fix,
  heure de `$PASHR`, réception − latence réglée) ; `t` des sondes = **heure GNSS** de la mesure, par un modèle
  d'horloge ajusté sur les repères GNSS (sans heure GNSS : heure de l'ordinateur) ; réglages `latency_s` des
  sondeurs et des connexions ; identifiant `direct-0.4-<empreinte>`. Latences nulles et heure de l'ordinateur :
  mêmes sondes qu'en 0.3.

Changements de la v0.9 depuis la v0.8 (T09, A-VALIDER Q36 ; aucun changement de format des messages) :
- Recette « direct » **0.3** (§ 3 bis) : NMEA 2000 lu par passerelle (Yacht Devices RAW, Actisense N2K ASCII,
  Actisense NGT-1) ; sondeur N2K = connexion × adresse source ; identifiant `direct-0.3-<empreinte>`. Brut 0183
  seul : mêmes sondes qu'en 0.2.
- `status.nav` (§ 4.3) : `sentence` peut valoir `PGN 127250`, `PGN 127257`, `PGN 127252`.

Changements de la v0.8 depuis la v0.7 (T08, A-VALIDER Q34 ; ajout compatible, champ ignoré par BathyView) :
- Recette « direct » **0.2** (§ 3 bis) : corrections navire — décalage du transducteur par rapport au point de
  position GNSS tourné par le cap et l'assiette, empreinte à la verticale du transducteur, variation d'immersion
  due à l'assiette, pilonnement ; identifiant `direct-0.2-<empreinte>`. Décalages nuls : mêmes sondes qu'en 0.1.
- `status.nav` (§ 4.3) : sources de cap, d'assiette et de pilonnement retenues par la recette.
- § 8 points 6 et 8 : précisés (signes appliqués ; hypothèse d'empreinte retenue).

Changements de la v0.7 depuis la v0.6 (T05a, aucun changement de format des messages de ce contrat) :
- Le service vit plus longtemps qu'un enregistrement : sans enregistrement, `status.state` = **`idle`** et
  `status.session` = **la dernière session** (vide avant le premier enregistrement) ; ses sondes restent servies
  par `fetch` et `resume` jusqu'au suivant. Un nouvel enregistrement (commande de la page, ou réglages changés
  pendant un enregistrement, A-VALIDER Q23) est une **nouvelle session** : `session_end` de l'ancienne, puis
  `status` de la nouvelle.
- Tout autre message que `hello` et `fetch` relève de l'interface de commande (`interface-commande.md`) ; un
  message de commande sans appairage reçoit `error` `refused` ; nouveaux codes d'erreur pour les commandes :
  `busy`, `failed`. BathyView n'envoie toujours que `hello` et `fetch`.
- La même adresse sert aussi la page web en HTTP (`http://<hôte>:10120/`) ; `/v2` reste la WebSocket.

Changements de la v0.6 depuis la v0.5 (précisions de l'implémentation, aucun changement de format des messages) :
- `status.host` : **identifiant anonyme de l'installation**, jamais le nom de la machine (A-VALIDER Q16 a, comme
  `host_id` du brut, Q8) ; `status.sources[].sensor` : numéro de la connexion (à partir de 1) ; `status.state` :
  `simulation` pour une session simulée, sinon `live`.
- `resume` : les flux absents de `resume.soundings` sont renvoyés depuis le `seq` 1 ; les lots renvoyés portent
  `"replay":true` sans `req` et ne sont pas suivis de `fetch_end`.
- Un client qui arrive en cours de session (sans `resume`) reçoit le direct ; au premier lot dont le `seq` dépasse
  1, il redemande le début par `fetch` (trou de `seq`).
- `status` : envoyé à chaque changement visible (flux, fix, estime, simulé, fichier du journal), et pour une hausse
  de `order_refused` au plus une fois toutes les 5 s.
- `error.code` : `proto` (majeure inconnue : connexion fermée après le message), `session` (`fetch` d'une autre
  session), `refused` (tout autre message que `hello` et `fetch` : aucune commande dans cette version, A-VALIDER
  Q17), `invalid` (message illisible ou incomplet, `fetch` avant `hello`, message binaire : connexion fermée).
- Un client trop lent (file d'envoi de plus de 32 Mio) est fermé ; il se reconnecte et rattrape par `resume`. Le
  rejeu (`resume`, `fetch`) est servi tant que la file du client reste sous 1 Mio.
- Journal `.hbj` (§ 6.5) : chaque lot y est écrit d'un coup (enregistrements contigus : un lot ancien se relit
  exactement, même `seq`) ; l'entête décrit les flux connus à sa création ; un flux apparu ensuite ouvre le fichier
  suivant de la session (`<nom>_2.hbj`, `_3`…), `status.journal.name` donne le fichier en cours et `records` le
  total de la session. Champ `recipe` de l'entête : identifiant de la recette (`direct-0.1-<empreinte>`).
- Recette « direct » (première production de sondes) : décrite au § 3 bis.

Changements de la v0.5 depuis la v0.4 :
- **Transport réseau** (§ 4) : HydroBridge est une application autonome (PC ou Raspberry Pi), plus un plugin. Les
  messages de plugin `HYDROBRIDGE_*_V1` d'OpenCPN sont remplacés par des **messages JSON sur WebSocket**, sur la
  seule interface réseau du service ; BathyView en est un client. Mêmes contenus ; version de protocole **2.0**
  (changement de transport et de noms, incompatible avec 1.x).
- **BathyView seul écrivain de la base** (§ 4 bis) : HydroBridge n'écrit plus de base `.pdi` de session ; il
  envoie les tuiles d'imagerie et les contacts (vignettes comprises) **dans les messages**, et BathyView les
  range dans sa base. HydroBridge n'écrit que ses propres fichiers : brut `.hbr.mcap`, journal `.hbj`, projet,
  exports (GeoTIFF, GPX, CSV).
- **Rattrapage par le réseau** (§ 4) : BathyView ne lit plus le `.hbj` de HydroBridge en direct (il peut être sur
  une autre machine) ; il redemande ce qui manque (`fetch`).
- « PersonalDepth » devient « BathyView » partout (rôle d'afficheur et d'écrivain de la base).
- Les décisions D1 à D8 et G3 à G5 restent appliquées ; D2 (« le traitement écrit des tuiles dans ses propres
  fichiers ») et la règle 3 de l'ancien § 4 bis (transport interne Raspberry Pi → plugin) sont remplacées.

Ce document est le **contrat C2**. Il se change dans la session de développement qui en a besoin, noté au journal
(`docs/DECISIONS.md`), en même temps que le code des deux côtés (architecture § 3).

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

Le registre peut être **importé d'un fichier de set HydroSim** (`hydrosim-set/1`) : mêmes conventions de repère, mêmes champs (`mount.lever_arm_m`, `mount.angles_deg`, `transducer`, talker déduit du code de message, `address` / `instance` N2K, `lag_s`). Une seule saisie pour le simulateur et pour HydroBridge.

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
| t | temps corrigé de l'émission (recette « direct » 0.4 et suivantes : heure GNSS de la mesure, § 3 bis) |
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

**Attributs de fond : méthode** (v0.19, `libs/sonar` `BottomAttributes`, une seule implémentation) — image du ping,
amplitude `a` = octet / 255 ; fond lu sur l'image (saut de PersonalDepth puis front à mi-hauteur), écarté s'il
s'éloigne de la profondeur de l'appareil de plus de max(0,3 m ; 10 %) (la sonde garde alors sa profondeur, sans
attributs) :
- `bi` = 20·log10 de la moyenne de `a` sur les 0,10 m sous le fond (dB) ;
- `e1` = moyenne de `a²` sur les 0,20 m sous le fond, moins le plancher de la colonne d'eau ;
- `e2` = (moyenne de `a` sur [2 fois le fond − 0,05 m ; + 0,30 m] moins celle des 0,25 m juste avant)² ; absent si
  cette fenêtre sort de l'image ;
- voie DownScan : `bi` seul ;
- normalisation (étape `depth_slope`, A-VALIDER Q46 d 1) : par voie, pente en dB par décade de profondeur mesurée
  sur des blocs de pings consécutifs, appliquée si significative (3 σ), ping ramené à la profondeur médiane de la
  voie ; pente, écart-type et décision écrits dans la recette ; valeurs brutes recalculables depuis le journal ;
  gain de l'écran inconnu (absent des journaux) : non corrigé.

Remarque : un sondeur à faisceau large mesure la **portée minimale** dans son cône, pas la portée sur l'axe. Sur fond en pente, l'empreinte réelle n'est donc pas sous l'axe ; la recette doit dire quelle hypothèse est appliquée (HydroSim écrit les deux dans sa vérité terrain pour mesurer l'écart).

### Recette
Liste ordonnée des traitements appliqués (nom, version, paramètres) + configuration du navire (bras de levier, tirant d'eau) ; identifiant = empreinte (hachage) du contenu. Enregistrée avec toute donnée traitée.

### Produit d'imagerie (calculé par HydroBridge, rangé par BathyView dans sa base C3)
Mosaïque de sonar latéral ou couche d'attribut de fond, envoyée en tuiles par les messages `tiles` (§ 4.3) et
rangée par BathyView, seul écrivain de la base (§ 4 bis) : nature (`mosaic`, `bottom_intensity`, `hardness`, `classes`), voie(s) et fréquence, unité (`dB` ou `niveau`),
valeur absente, étirement 2–98 %, pas du pixel, emprise, couverture (polygone GeoJSON WGS84), session, recette,
date, **simulé**. Le format des fichiers de la base est celui de BathyView (futur `libs/c3`).
Identifiant (v0.18) : UUID stable pour un même journal d'une même session (forme 8-4-4-4-12, version 5, tiré de
l'empreinte SHA-256 de « hydrobridge/mosaic/<session>/<empreinte du journal> ») ; `rev` : version du contenu
(16 premiers caractères de l'empreinte du GeoTIFF), change quand la mosaïque est recalculée.

### Contact (envoyé par HydroBridge, rangé par BathyView dans sa base C3)
| Champ | Contenu |
|---|---|
| id | UUID |
| t | µs UTC (ping où le contact est repéré) |
| lat, lon | position (WGS84) |
| kind | `wreck` (épave), `rock` (roche), `structure`, `other` |
| label, note | texte libre |
| size_m | longueur, largeur, hauteur estimées (m ; hauteur par l'ombre), chacune facultative |
| outline | contour au sol `[[lat, lon], …]`, 3 à 64 sommets, facultatif (v0.25) |
| origin | `operator` (repéré à la main) ou `detection` |
| state | `proposed`, `validated`, `rejected` |
| confidence | 0 à 1 (détection), facultative |
| thumb | vignette PNG + emprise (message binaire joint, § 4.4) |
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
distance parcourue depuis le début de l'estime : `thu = thu_fix + k × distance` (`k` réglable, 0,05 par défaut,
soit 5 % de la distance ; écrit depuis la recette 0.7, ci-dessous). Le bit `estime` reste posé sur ces sondes même si
l'utilisateur force leur état.

**Estime de HydroBridge** (recette 0.6, A-VALIDER Q39 a) : quand le récepteur suivi se tait, perd son fix (code 0,
7, PGN 129029 sans position) ou est figé, et qu'aucun autre récepteur n'a de fix, HydroBridge prolonge lui-même la
dernière position valide : route et vitesse fond de cette position (sinon de la dernière qui en a, au plus 3 s
avant), sinon cap et vitesse surface (`VHW`, PGN 128259) ; **seulement si cette position a moins de 3 s au début
de la coupure**, et au plus 60 s après elle. Causale : une sonde est placée avec les positions reçues quand elle est
résolue (position suivante reçue, ou attente de 3 s dépassée), même résultat en direct et en rejeu. Sondes marquées
**estime**, code `fix` 6, « douteux » puis « rejeté » au-delà de `dr_max_s` après la position de départ ;
`status.gnss.dr_since` posé. Une estime annoncée par un récepteur (code 6) est préférée à celle de HydroBridge.

**Choix du récepteur** (recette 0.6, Q39 c) : récepteur = connexion × émetteur (NMEA 0183) ou adresse (NMEA 2000).
Rang : RTK fixe (4) > RTK flottant (5) > précis (3) > DGNSS (2) > autonome (1, 8). Récepteur valable : dernière
position de code 1 à 5 ou 8, statut non `V`, pas figé, reçue depuis au plus 1,5 × son intervalle habituel (médiane
basse des 10 dernières secondes, entre 1 et 3 s). Changement quand un autre récepteur valable est **meilleur depuis
5 s**, ou **tout de suite** quand le suivi n'est plus valable (estime, fix perdu, figé, muet). Évalué à chaque
position reçue (déterministe). Changements notés (heure, de, vers). Tous les récepteurs sont supposés au même point
du bateau (pas de bras de levier par antenne).

**Contrôles** (recette 0.6, Q39 d), dans l'ordre, sur chaque position reçue :
- **position figée** : à moins de 2 cm de la précédente du même récepteur alors que la vitesse fond dépasse
  0,5 m/s (dernière reçue du récepteur, vitesse entre ses deux dernières positions différentes, ou d'un autre
  récepteur) ; à la **3e** de suite, positions écartées et récepteur traité comme muet, compté une fois ;
- **saut** : position valide à plus de **max(10 m, 3 × précision du fix)** de la position attendue (dernière
  position valide acceptée de moins de 3 s, prolongée par la dernière route et vitesse fond de moins de 3 s) ⇒
  écartée et comptée ; **3 positions écartées concordantes** entre elles ⇒ acceptées (nouvelle trace). Précision :
  autonome 5 m, DGNSS 2 m, précis 1 m (× HDOP s'il dépasse 1), RTK fixe 0,10 m (0,05 avant la recette 0.8),
  flottant 0,5 m ;
- **géométrie faible** : HDOP > 5 ou moins de 4 satellites utilisés ⇒ sonde au moins « douteux ».

**RTK.** Le passage fixe → flottant (4 → 5) ne change pas l'état mais l'incertitude (`thu`, et `tvu` si la
réduction utilise la hauteur ellipsoïdale, § 3).

**Incertitude horizontale `thu`** (recettes 0.7 et 0.8, A-VALIDER Q39 e, Q40 a ; m, 95 %, au sens de la S-44) :
- **position** : précision du fix — autonome (et simulateur) 5 m, DGNSS 2 m, précis 1 m, multipliés par le HDOP
  s'il dépasse 1 ; RTK fixe 0,10 m (0,05 en 0.7) ; RTK flottant 0,5 m ;
- **estime du récepteur** (code 6) : précision de la dernière position valide du récepteur avant l'estime + `k` ×
  distance parcourue depuis elle (somme des distances entre positions successives) ; inconnue sans position valide
  avant ;
- **sonde interpolée** entre deux positions : la plus grande de leurs deux valeurs ; **estime de HydroBridge** :
  précision de la position de départ + `k` × distance parcourue à l'estime ; **position la plus proche** (sonde
  « douteux » faute de positions encadrantes) : inconnue ;
- **instant de la sonde** (recette 0.8) : + vitesse × 0,02 s ; vitesse = distance entre les deux positions qui
  encadrent la sonde ÷ leur écart de temps, vitesse fond de la position quand la sonde tombe à son instant (0 si
  inconnue), vitesse de l'estime de HydroBridge ;
- **bras de levier** : + longueur horizontale du bras (sondeur par rapport au GNSS, corrigé de l'assiette) × 1° (en
  radians) quand le cap est appliqué ; + toute sa longueur quand il ne l'est pas (décalage non appliqué) ;
- inconnue : `null` dans les messages, NaN dans le `.hbj` (bit `thu` posé quand même).

**Incertitude verticale `tvu`** (recette 0.9, A-VALIDER Q41 ; m, 95 %, profondeur sous la surface, marée exclue —
elle est réduite en aval, § 3) : `tvu` = 1,96 × √(a² + (b × d)² + i² + h²), d profondeur sous la surface ; écarts-types :
- **sondeur** : `a` (0,10 m) + `b` × d (0,005, soit 0,5 %) ; **immersion** `i` (0,05 m) ; réglages du sondeur
  (`sounders[].tvu` : `a_m`, `b`, `draft_m`), sinon ceux de la section `tvu` de `hydrobridge.json` ;
- **pilonnement** `h` : `tvu.heave_m` (0,05 m) quand il est appliqué à la sonde ; `tvu.heave_missing_m` (0,25 m,
  forfait) quand il ne l'est pas (pas de capteur, capteur muet, `$PASHR` sans variante, réglage « ne pas
  corriger ») ;
- **assiette non appliquée** (pas de capteur, muet, réglage « ne pas corriger ») : + longueur horizontale du bras de
  levier du sondeur (avant, tribord) × sin 5° ; rien quand elle l'est ;
- inconnue quand l'immersion l'est (profondeur sous le transducteur, sonde « douteux », Q16 b) ; pas de terme
  d'instant (la profondeur varie peu en 0,02 s).
Valeurs par défaut : `tvu` ≈ 0,26 m à 10 m, 0,28 m à 15 m ; 0,56 m à 15 m sans pilonnement.

## 3. Qui réduit au zéro hydrographique ?
- Par défaut, **HydroBridge envoie des profondeurs sous la surface** (`zref = surface`) avec leur temps exact ; **BathyView réduit au ZH** avec son module de marée (stations OpenCPN, FES2022, hauteurs observées). Même logique que crowd-depth : corrections navire à l'acquisition, marée en aval.
- Option : HydroBridge réduit lui-même (`zref = datum`, `datum` = « ZH », « IGN69 »…) quand il dispose d'une meilleure information (marégraphe en direct, GNSS RTK en hauteur ellipsoïdale). BathyView n'applique alors aucune marée. Cette option exige un fix 4 (RTK fixe) ; en 5 la réduction est faite mais la sonde passe « douteux » ; en dessous, retour à `zref = surface`.
- BathyView ne doit jamais deviner : sans `zref`, le message est refusé.

## 3 bis. Recette « direct » (v0.6 à v0.16)

Première production de sondes en direct, à partir des phrases NMEA 0183 des connexions directes (identifiant
`direct-0.1-<empreinte>`, description JSON dans l'entête du `.hbj`) :
- **un chemin par sondeur** (conception § 13 B.9) : sondeur = connexion × émetteur NMEA ; `DPT` dès qu'il en arrive
  un, sinon `DBT` après 3 s ; passage définitif à `DPT` s'il apparaît plus tard (nouveau flux) ; l'autre chemin
  reste dans le brut seulement ;
- `z` sous la surface (`zref = surface`) : immersion du transducteur réglée pour ce sondeur, sinon décalage `DPT`
  positif ; sinon profondeur sous le transducteur, état « douteux » (A-VALIDER Q16 b) ;
- temps = heure de réception de la phrase (horloge de la session du brut) ; latence de l'appareil : plus tard ;
- position interpolée entre les deux positions GNSS qui encadrent la sonde (RMC et GGA d'une même heure
  fusionnées), jamais extrapolée ; sans position suivante après 3 s : dernière position, « douteux » ; positions
  espacées de plus de 3 s : la plus proche, « douteux » ; aucune position : sonde écartée (A-VALIDER Q16 c) ;
- état et code `fix` selon le § 2 bis (GGA, sinon mode RMC ; statut `V` ⇒ au moins douteux ; estime douteuse
  pendant `dr_max_s` = 10 s puis rejetée) ; la sonde prend l'état le plus mauvais des deux positions ;
- phrases à somme fausse ou absente : jamais utilisées ; ordre G5 garanti par flux.

**Recette « direct » 0.2** (v0.8, consigne T08, A-VALIDER Q34 ; identifiant `direct-0.2-<empreinte>`) : la 0.1
plus les corrections navire, réglées dans `hydrobridge.json` et enregistrées dans le brut (`registry.json` : le
rejeu les relit) :
- **décalage** (avant, tribord, dessous ; m) de chaque transducteur par rapport au point dont le GNSS donne la
  position (antenne, ou point de montage d'une centrale) ; nul par défaut ⇒ sondes de la 0.1 ;
- **rotation** R = Rz(cap)·Ry(tangage)·Rx(roulis) (signes du § 1) ; **empreinte à la verticale du transducteur**
  (hypothèse « portée minimale », § 8 point 8) : position GNSS + composantes nord / est du décalage tourné
  (rayons de courbure WGS84) ;
- **z** = profondeur sous le transducteur + immersion statique + (composante verticale du décalage tourné −
  décalage vertical) − pilonnement du point GNSS (positif vers le haut) ;
- **sources** : cap `HDT` / `THS` (mode A ou E), puis `$PASHR`, puis `HDG` avec déclinaison, puis route fond (RMC,
  VTG) au-delà de 0,5 m/s, puis dernier cap connu pendant 30 s ; assiette `$PASHR`, puis `XDR` (`PTCH` / `PITCH`,
  `ROLL`) ; pilonnement `$PASHR` seulement, selon la **variante réglée sur la connexion** (`novatel`, `sbg_wassp` :
  positif vers le haut ; `sbg` : positif vers le bas, signe changé). Sans variante, le pilonnement est écarté des
  sondes mais chaque phrase reste dans le brut, pour un traitement ultérieur (Q34 e) ; chaque grandeur peut être
  « ne pas corriger » (`attitude` de `hydrobridge.json`) ;
- grandeurs **interpolées** au temps de la sonde entre deux mesures espacées d'au plus 1 s, jamais extrapolées (la
  sonde attend la mesure suivante au plus 1 s) ; source choisie comme le GNSS : la première vue, remplacée par
  une de meilleur rang ou si elle se tait 3 s ;
- sans cap : décalage horizontal non appliqué ; sans assiette ou sans pilonnement : terme non appliqué ; l'état de
  la sonde ne change pas (Q34 c, d) ; les sondes concernées sont comptées (`rejeu`) ;
- non corrigés en 0.2 : latences des appareils (modèles d'horloge), enfoncement dynamique, angles de montage des
  capteurs (supposés alignés sur le navire).

**Recette « direct » 0.3** (v0.9, consigne T09, A-VALIDER Q36 ; identifiant `direct-0.3-<empreinte>`) : la 0.2 plus
NMEA 2000 reçu par une passerelle (réglage `format` de la connexion : `yd_raw`, `actisense_n2k_ascii`,
`actisense_ngt1` ; HydroBridge écoute seulement, rien n'est émis sur la dorsale) :
- messages : fast-packets réassemblés par source × PGN (trame perdue ⇒ message écarté, compté) ; champs selon
  canboat ; valeur absente (tous les bits à 1, ou plus grand positif si signé) **et valeur « erreur »** (la
  suivante) : jamais prises pour une mesure ;
- **sondeur = connexion × adresse source** (clé de réglage `<connexion>/<adresse>`, par exemple `n2k/35`) ; chemin
  **PGN 128267** (profondeur sous le transducteur, décalage comme `DPT`), sinon `DPT`, sinon `DBT` ; un sondeur 0183
  et un sondeur N2K restent deux flux ;
- position : **129029** (méthode → code `fix` du § 2 bis, satellites, HDOP) et **129025** entre deux 129029 (qualité
  du dernier 129029 ; 129025 reçus avant le premier 129029 : écartés), même interpolation que GGA / RMC ; route
  et vitesse fond : **129026** (référence vraie) au rang de RMC / VTG ;
- cap **127250** (vrai, ou magnétique + déviation + déclinaison ; magnétique sans déclinaison : écarté) au rang de
  `HDT` ; assiette **127257** au rang de `$PASHR` ; pilonnement **127252** (positif vers le haut, comme le § 1) ;
- source marquée simulée si son PGN 126996 vient de HydroSim ; repères d'horloge : 126992 (source GPS / GLONASS)
  et 129029.

**Recette « direct » 0.4** (v0.10, consigne T10, A-VALIDER Q37 ; identifiant `direct-0.4-<empreinte>`) : la 0.3 plus
le temps des mesures. Les interpolations se font toujours sur l'heure de la recette (monotone en direct, heure de
réception enregistrée en rejeu) ; chaque mesure y est placée à l'instant où elle a été faite :
- **modèle d'horloge** (une seule implémentation, `process/Clock`) : repères = heure GNSS lue dans `ZDA`, `RMC`
  (statut A), PGN 126992 et 129029 (mêmes fonctions que les repères `/hb/clock` du brut), plus la latence de leur
  connexion ; écart d = réception − heure GNSS ; **une source** (connexion × émetteur NMEA 0183 ou adresse NMEA
  2000) : la première vue, remplacée si elle se tait 3 s ; **enveloppe basse** (une latence ne fait que retarder) :
  plus petit écart des repères reçus dans les 30 s qui finissent au dernier repère ; **causal** : repères passés
  seulement, donc rejeu = direct (Q37 d) ; repère à plus de 0,5 s du modèle écarté ; 3 repères concordants de suite
  ouvrent un nouveau segment (**saut de l'horloge GNSS**, noté) ; GNSS muet : dernier modèle gardé ;
- **messages qui portent l'heure de leur mesure** (`GGA`, `RMC`, 129029, `$PASHR`) : heure GNSS ramenée par le
  modèle, si elle s'accorde avec lui à 0,5 s près, sinon réception − latence de la connexion (comptée : pendant
  la confirmation d'un saut) ; **129025** : réception − retard du dernier 129029 du même appareil ;
- **messages sans heure** : sondeurs (`DPT`, `DBT`, 128267) à réception − `sounders[].latency_s` (Q37 b) ; cap,
  assiette, pilonnement (`HDT`, `THS`, `HDG`, `XDR`, 127250, 127257, 127252) à réception −
  `connections[].latency_s` (Q37 c ; sur une connexion NMEA 2000, pour tous ses appareils sauf les sondeurs). La
  latence d'une connexion vaut aussi pour ses repères d'horloge : l'heure GNSS écrite dans un message est celle du
  fix, émis ensuite. Réglages de 0 à 5 s, 0 par défaut, enregistrés dans le brut ;
- **heure d'une sonde** (`t`) = heure GNSS de son instant, par le modèle connu juste avant sa réception ; dans les
  10 premières secondes de la session, une sonde reçue avant le premier repère l'attend au plus 3 s ; **sans heure
  GNSS datée : heure de l'ordinateur** (Q37 a ; sondes comptées) ; après un saut de l'horloge GNSS vers le passé,
  les sondes dont l'heure reculerait dans leur flux sont refusées (ordre G5) ;
- une mesure dont l'instant précède celui de la précédente de la même source est écartée (comptée) ; une route
  fond rattachée à une position ne sert qu'aux sondes résolues après sa réception (même résultat en direct et en
  rejeu) ;
- description JSON de la recette : `time` = `measurement`, `clock` (référence `gnss` ou `system`, repères, fenêtre,
  tolérance, repères de confirmation), `latency_s` (sondeurs, connexions). La source de l'horloge, l'écart PC − GNSS
  et les sauts mesurés sont donnés par `info` et `rejeu` (et la page, T10b), pas dans la description : elle est
  fixée à l'ouverture du journal et son empreinte identifie la recette ;
- non corrigés en 0.4 : latence du repère d'horloge au-delà de la latence réglée (l'enveloppe basse prend le
  repère le moins retardé), gigue des latences, PPS ; latence relative de deux chemins d'un même transducteur :
  mesurée et affichée seulement (T10b, ci-dessous).

**Recette « direct » 0.5** (v0.11, consigne T10b, A-VALIDER Q38 a ; identifiant `direct-0.5-<empreinte>`) : la 0.4,
avec un écart maximal d'interpolation du cap, de l'assiette et du pilonnement qui suit la cadence de leur source :
- écart permis entre deux mesures interpolées = **1,5 × la médiane des intervalles** entre les mesures de la source
  dans les 10 s qui finissent à la mesure d'avant la sonde (médiane basse, instants des mesures), **au moins 1 s,
  au plus 3 s** ; aucun intervalle connu : 1 s. La sonde attend la mesure suivante au plus autant ; au-delà, terme
  non appliqué (comme en 0.2) ;
- une source à 10 Hz garde 1 s : les sondes des essais T08, T09 et T10 sont identiques à celles de la 0.4 ; une
  assiette à 1 Hz avec la gigue d'un vrai appareil (HS75, PGN 127257) est interpolée jusqu'à 1,5 s, au lieu d'être
  perdue une fois sur deux (essai HydroSim T10b : écart en travers 0,150 → 0,038 m en moyenne quadratique) ;
- description JSON : `attitude_gap` (`factor` 1,5, `median_window_s`, `min_s`, `max_s`) remplace
  `attitude_max_gap_s`.

**Recette « direct » 0.6** (v0.12, consigne T11a, A-VALIDER Q39 a à d ; identifiant `direct-0.6-<empreinte>`) : la
0.5, avec l'estime de HydroBridge, le choix du récepteur et les contrôles du § 2 bis :
- une piste de positions unique, celle du récepteur suivi ; au changement, les positions du nouveau récepteur
  postérieures à la fin de la piste y sont ajoutées ;
- sonde entre deux positions espacées de plus de 3 s, ou sans position suivante après l'attente : estime de
  HydroBridge si elle est possible, sinon comme en 0.5 (position la plus proche « douteux », ou écartée) ;
- réglages `gnss.dr_max_s` (10 s, 0 à 60) et `gnss.k` (0,05, 0 à 1) dans `hydrobridge.json` seulement (pas sur la
  page), enregistrés dans le brut avec le registre et relus par `rejeu` ;
- description JSON : `gnss` (`selection` : rangs ; `switch_better_s` 5 ; `silence` : facteur 1,5, bornes 1 et 3 s ;
  `checks` : saut, position figée, géométrie ; `accuracy_m` : table des précisions ; `dead_reckoning` : vitesse
  (route et vitesse fond, puis cap et vitesse surface), `start_max_age_s` 3, `hold_s` 60, `k`) ;
- sans défaut GNSS ni second récepteur : mêmes positions et états qu'en 0.5 ; essai HydroSim T11 (deux récepteurs,
  RTK flottant, coupures, estimes, perte du fix, position figée, saut de 50 m) : sondes à l'estime exactement sur
  les périodes sans fix, saut et position figée écartés, erreur horizontale de l'estime de HydroBridge 0,14 m en
  moyenne quadratique (0,26 m au plus) sur des coupures de 6 et 8 s.

**Recette « direct » 0.7** (v0.13, consigne T11b, A-VALIDER Q39 e et f ; identifiant `direct-0.7-<empreinte>`) : la
0.6, plus `thu` pour chaque sonde (§ 2 bis) ; mêmes positions et états. Description JSON : `thu` (`confidence` 0,95 ;
`position` : table `gnss.accuracy_m` ; `receiver_dead_reckoning`, `hb_dead_reckoning` : départ + `k` × distance ;
`interpolation` : la plus grande ; `nearest_fix` : inconnue ; `heading_error_deg` 1 ; `lever_arm`,
`lever_arm_without_heading` ; `tvu` : `unknown`).
Le `.hbj` du direct et du rejeu a des enregistrements de 56 octets (masque `fix`, `thu`). Essai HydroSim T11 :
`thu` égale au µm près au calcul indépendant (`tools/gnss_rules.py`) ; erreur horizontale au-delà de `thu` pour 0 %
des sondes en RTK flottant, au Garmin et à l'estime du récepteur, 34 % en RTK fixe et 7 % à l'estime de HydroBridge
(au plus 5 % demandé).

**Recette « direct » 0.8** (v0.14, A-VALIDER Q40 a ; identifiant `direct-0.8-<empreinte>`) : la 0.7 avec RTK fixe à
0,10 m et le terme d'instant (vitesse × 0,02 s) de `thu` ; mêmes positions et états. Description JSON : `thu` gagne
`time_error_s` (0,02) et `speed` ; `gnss.accuracy_m` donne `RTK fixed` 0,1. Essai HydroSim T11 : erreur horizontale
au-delà de `thu` pour 1,0 % des sondes en RTK fixe, 0 % dans les autres périodes (contrôlé : au plus 5 % chacune).

**Recette « direct » 0.9** (v0.15, A-VALIDER Q41 ; identifiant `direct-0.9-<empreinte>`) : la 0.8 plus `tvu`
(§ 2 bis) ; mêmes positions, profondeurs, états et `thu`. Le `.hbj` du direct et du rejeu pose le bit `tvu` (56
octets, masque `tvu`, `fix`, `thu`). Description JSON : `tvu` (`confidence` 0,95, `rule`, `default` {`a_m`, `b`,
`draft_m`}, `sounders` : réglages par sondeur, `heave_m`, `heave_missing_m`, `attitude_missing_deg` 5,
`draft_unknown` : inconnue) ; chacun de ces réglages change l'identifiant. Essai HydroSim T11 : `tvu` égale au
1/10 mm près au calcul indépendant (`tools/tvu_rules.py`) ; erreur verticale (profondeur − fond sous la surface de la
vérité) au-delà de `tvu` pour 3,3 % des sondes du DST810 en NMEA 2000 et 2,1 % en NMEA 0183, pilonnement appliqué
(médiane 0,09 m, p95 0,27 m) ; 1,1 % et 0,8 % avec le pilonnement « ne pas corriger » (au plus 5 % demandé dans les
deux cas).

**Recette « direct » 0.10** (v0.16, T12, A-VALIDER Q42 ; identifiant `direct-0.10-<empreinte>`) : la 0.9 plus les
sources Signal K et les sources ignorées.
- **Signal K** : HydroBridge est client WebSocket d'un serveur (`ws://hôte:port/signalk/v1/stream?subscribe=none`,
  puis abonnement « instant » aux chemins lus) ; lecture anonyme. Chemins : `navigation.position`,
  `navigation.gnss.methodQuality` (→ `fix`, § 2 bis), `.satellites`, `.horizontalDilution`,
  `navigation.courseOverGroundTrue`, `navigation.speedOverGround`, `navigation.headingTrue` (sinon
  `headingMagnetic` + `magneticVariation` de la même source), `navigation.attitude`, `navigation.heave` (positif
  vers le haut), `navigation.speedThroughWater`, `navigation.datetime` (repère d'horloge),
  `environment.depth.belowTransducer` (seulement : immersion et bras de levier de HydroBridge). Chaque `$source`
  est un appareil : sondeur et récepteur GNSS `<connexion>/<$source>`. Instant d'une mesure : réception − latence
  de la connexion (sondes : − latence du sondeur) ; le `timestamp` des deltas n'est jamais lu. Les valeurs reçues
  moins de 1 s après le « hello » d'une connexion (cache du serveur) sont écartées. Le serveur envoie la qualité d'un
  message après sa position (129029, GGA) : chaque position ouvre une « seconde » de 0,3 s où une qualité du même
  PGN (ou, venue de NMEA 0183, de n'importe quelle phrase) la corrige ; une position d'une autre phrase NMEA 0183
  dans la seconde (GGA après RMC) est écartée. DPT et DBT d'une même source : DPT retenue (chemins de § 3 bis).
  Jamais renvoyées vers OpenCPN.
- **Sources ignorées** (`connections[].ignore`, toutes connexions) : émetteur NMEA 0183 (`GP` ; adresse entière
  d'une phrase propriétaire, `PASHR`), adresse NMEA 2000 (`35`), `$source` Signal K ; ce qui en vient reste dans le
  brut mais n'entre pas dans la recette (ni sonde, ni position, ni cap…) ; compté. Description JSON : `signal_k`
  (`time`, `cache_s`, `quality_wait_s`, `merge_s`, `paths`) et `ignored` (connexion → sources) ; changer les
  sources ignorées change l'identifiant.
- Essai T12 (vrai signalk-server 2.38.0 alimenté par HydroSim, défauts de T11) : sondes du C++ égales au calcul
  indépendant ; erreur horizontale RTK fixe 0,074 / 0,60 m (moyenne quadratique / maximum), comme en T11, sauf près
  des arrêts du flux mesurés pendant l'essai (0,3 à 0,65 s toutes les 60 s) : jusqu'à 1,9 m à 3 m/s, les
  messages retardés étant datés à leur réception (corrigé par la recette 0.11).

**Recette « direct » 0.11** (v0.17, A-VALIDER Q44 a ; identifiant `direct-0.11-<empreinte>`) : la 0.10 plus le
redatage des valeurs retenues par un serveur Signal K. Un serveur retient parfois tous ses messages puis les livre
d'un coup (signalk-server 2.38.0 : 0,3 à 0,65 s toutes les 60 s ; son `timestamp` est posé après l'arrêt et ne sert
pas).
- **Arrêt** : connexion Signal K active (médiane des 20 derniers intervalles entre messages ≤ 50 ms) muette plus de
  0,25 s. **Rafale** : messages reçus moins de la durée de l'arrêt après sa fin.
- **Cadence** d'une valeur (`$source` + chemin) : médiane de ses 15 derniers intervalles de réception hors arrêt ;
  régulière si au moins 8 intervalles et 4 × (q3 − q1) ≤ médiane.
- **Redatage** : dans la rafale, une valeur régulière dont la précédente est arrivée avant l'arrêt prend l'instant
  « précédent + cadence », de même pour les suivantes, tant qu'il reste avant la réception de plus de
  max(10 ms, 1,5 × (q3 − q1)) ; au-delà (ou si l'écart dépasse durée de l'arrêt + cadence : cycles manqués),
  instant = réception. Sonde redatée : `thu` += vitesse × √(pas) × (q3 − q1) / 1,349 ; ses attentes (position,
  cap… suivants) comptent depuis sa réception.
- **Source irrégulière** : ses profondeurs reçues dans la rafale sont douteuses (état 1).
- Description JSON : `signal_k.stall` (`silence_s`, `busy_messages`, `cadence_gaps`).
- Essai T12 : 4 arrêts, 146 valeurs redatées ; les sondes voisines des arrêts passent les seuils ordinaires
  (RTK fixe 0,076 / 0,60 m, RTK flottant 0,36 / 0,77 m), contre 0,085 / 1,02 m et 0,39 / 1,53 m sans redatage.

**Écart entre deux chemins** (consigne T10 point 4, A-VALIDER Q37 b ; information, jamais appliqué, hors des
sondes) : quand un même transducteur arrive par deux chemins (DST810 en NMEA 0183 et en NMEA 2000), le décalage
dans le temps de leurs deux séries de profondeurs est l'écart entre leurs latences. HydroBridge le mesure pour chaque
paire de sondeurs toutes les 10 s, sur les 120 dernières secondes (heures de réception, profondeurs reçues ;
aberrantes retirées ; deux séries lissées par le même noyau gaussien de 0,4 s ; décalage du plus petit écart
quadratique dans ±2 s), et le garde s'il est sûr (au moins 30 s communes, fond qui varie d'au moins 0,1 m, écart
résiduel d'au plus la moitié de cette variation). Précision mesurée sur HydroSim : environ 0,04 s. Donné par l'état
de la page (`live.path_offsets`) et par `rejeu`.

## 4. Échanges HydroBridge → BathyView (protocole 2.0)

### Canaux
1. **WebSocket** du service HydroBridge (architecture § 2 : une seule interface réseau, JSON). Adresse
   `ws://<hôte>:<port>/v2`, port réglable, **10120** par défaut. Messages texte = un objet JSON UTF-8 ; messages
   binaires = données jointes à un message texte (§ 4.4). La page web, la ligne de commande et BathyView sont des
   clients de la même interface ; ce contrat ne décrit que ce dont BathyView a besoin.
2. **Fichiers** pour le post-traitement : journal `.hbj` (§ 6), mosaïques GeoTIFF, contacts GPX, importés par
   BathyView par son import habituel. HydroBridge ne dépose rien dans la base de BathyView.
3. Navigation vers OpenCPN : NMEA 0183 par UDP (hors de ce contrat).

### 4.1 Enveloppe et versions
- Chaque message texte : `{"type":"<nom>","proto":"2.0", …}`. Noms en minuscules (`hello`, `status`,
  `soundings`, `journal`, `session_end`, `tiles`, `contacts`, `fetch`, `fetch_end`, `error`, `cursor`,
  `cursor_at`, `contact_at`, `contact_at_ok`).
- `proto` `majeure.mineure` : un lecteur ignore les champs et les types inconnus de même majeure ; une majeure
  inconnue ferme la connexion avec `error` (`"code":"proto"`). La v0.4 (`proto` 1.x, messages de plugin) n'a
  jamais été implémentée : aucune compatibilité à garder.
- Temps en µs UTC (entiers), lat / lon en degrés décimaux WGS84, profondeurs en m positives vers le bas (§ 1).

### 4.2 Connexion
- BathyView ouvre la connexion (hôte et port réglés par l'utilisateur ; `localhost:10120` par défaut) et envoie :
  ```json
  {"type":"hello","proto":"2.0","from":"BathyView","version":"0.1.0",
   "client":"7c41…uuid",                                  // identifiant stable de l'installation de BathyView
   "subscribe":["status","soundings","journal","tiles","contacts","cursor"],
   "resume":{"session":"3f2a…","soundings":{"1":4182},"tiles":{"b81e…":57},"contacts":{"c02d…":4}}}
  ```
  `resume` (facultatif) donne les derniers `seq` reçus.
- HydroBridge répond par `status`, puis envoie les messages des types demandés. Avec `resume` et la même session,
  il renvoie d'abord ce qui manque (comme `fetch`, flux absents de `resume` depuis le `seq` 1, sans `fetch_end`) ;
  session différente ⇒ `resume` ignoré.
- Connexion perdue : BathyView affiche « HydroBridge : déconnecté » et réessaie toutes les 5 s ; rien n'est perdu
  (rattrapage par `resume`). HydroBridge garde en mémoire au moins les 10 dernières minutes de sondes, de tuiles
  et de contacts de la session ; au-delà, les sondes sont relues dans son `.hbj`, les tuiles recalculées depuis la
  mosaïque de la session.
- **Sens unique pour la donnée** : BathyView n'envoie à HydroBridge que `hello`, `fetch` et (v0.20) `cursor_at` ;
  aucune commande de configuration ni d'acquisition (règle de la v0.4 conservée ; D8). `cursor_at` ne fait que lire
  (journaux relus, navigation) ; il déplace le curseur partagé, comme un clic dans l'échogramme d'une page.
  `contact_at` (v0.26) : demande faite aux pages appairées, sans effet sur les données.
- **Accès** (A-VALIDER Q5, validé par l'auteur) : le service écoute sur le **réseau du bord** ; la **lecture**
  (`hello`, `fetch` et les messages de ce contrat) est **libre**, sans saisie, pour tout appareil du réseau local ;
  les **commandes** de la page web (réglages, début / fin d'enregistrement, édition) demandent un **code
  d'appairage**, saisi une fois par appareil (code affiché par HydroBridge, ou écrit dans un fichier de la carte SD
  d'un Raspberry Pi sans écran). Rien n'est envoyé hors du réseau local. BathyView n'a donc jamais besoin du code.

### 4.3 Messages
Les commentaires `//` sont illustratifs : ils ne figurent pas dans le JSON réel.

**`status`** (HydroBridge → BathyView) : à la connexion, à chaque changement (dont la qualité du fix, et une
hausse de `order_refused`, au plus une fois toutes les 5 s).
```json
{"type":"status","proto":"2.0","hb_version":"0.1.0","host":"0d1e…uuid",   // identifiant anonyme (v0.6)
 "session":"3f2a…uuid","state":"live",            // idle | live | replay | simulation
 "simulated":false,                                // vrai si AU MOINS une source active est simulée
 "sources":[{"sensor":3,"name":"Sondeur proue (DPT, UDP:10110)","simulated":false}],
 "gnss":[{"sensor":1,"fix":4,"valid":true,"sats_used":15,"hdop":0.7,"dr_since":null}],
 "streams":[{"id":1,"kind":"soundings","sensor":"Sondeur proue (DPT, COM3)",
             "zref":"surface","rate_hz":5.0,"simulated":false,
             "chan":0,"f_khz":200,                  // facultatifs : si constants pour le flux
             "order_refused":0}],                   // G5 : sondes refusées pour ordre, depuis le début de session
 "products":[{"id":"b81e…uuid","kind":"mosaic","chan":5,"f_khz":455,"unit":"niveau",
              "pixel_m":0.10,"level":19,"simulated":false,
              "rev":"9c41d2…","log":"hds.sl2",              // v0.18 : version du contenu, journal d'origine
              "t0":1795687320000000,"t1":1795687920000000,   // µs UTC du premier et du dernier ping
              "bbox":[-4.4950,48.3790,-4.4870,48.3830],     // emprise des pixels remplis (centres)
              "grid":{"lon_west":-4.49503,"lat_north":48.38302,"d_lon":1.3e-6,"d_lat":9e-7,
                      "width":4729,"height":1678},           // grille de la mosaïque (degrés WGS84, 17 chiffres)
              "stretch":[12,201],                            // étirement d'affichage 2–98 % des niveaux
              "tiles":126,"seq":2,"final":true},             // tuiles, dernier seq des messages tiles
             {"id":"c02d…uuid","kind":"contacts","simulated":false}],
 "nav":{"heading":{"sensor":1,"sentence":"HDT","variant":"","rate_hz":10.0},   // facultatif (v0.8) ; null : aucune
        "attitude":{"sensor":1,"sentence":"PASHR","variant":"","rate_hz":10.0},
        "heave":{"sensor":1,"sentence":"PASHR","variant":"sbg","rate_hz":10.0},
        "pashr_variant_missing":false},             // $PASHR reçue sans variante réglée : pilonnement écarté
 "journal":{"name":"2026-11-28_0930_3f2a.hbj","records":12345}}   // nom seul : le fichier reste chez HydroBridge
```
- `products` (v0.18) : produits d'imagerie de la session ; `idle` compris (dernière session). `grid` et `stretch`
  donnent à BathyView la géométrie et l'étirement de l'import du GeoTIFF de la même mosaïque (même niveau natif,
  même pas au sol, mêmes bornes d'affichage) ; `level` : niveau natif des tuiles (règle de l'import d'imagerie de
  BathyView : pas au sol à la latitude du milieu, `libs/geo` `GroundOf`).
- Produit `classes` (v0.27) : `"unit":"classe"`, pas de `stretch`, et
  `"classes":[{"n":1,"name":"vase","level_db":-5.6,"area_m2":4900}, …]` (2 à 6, écho le plus faible d'abord ; `name` vide :
  non nommée ; `level_db` relatif à la moyenne ; deux classes peuvent avoir le même, séparées par la texture), `"undetermined":0.05` (part des mailles, 0 à 1),
  `"device":"SL2, 455 kHz, 40 m"`. `log` : journaux classés, séparés par « , ». Pixels : 0 absent, 1 à 6 numéro de classe,
  255 « Indéterminé » ; **jamais de moyenne** entre pixels (BathyView : classe la plus fréquente). `rev` ne change pas
  quand seuls les noms changent : BathyView met à jour sa source sans tuiles. Un nouveau classement remplace le précédent :
  BathyView retire les couches en direct de la session qui ne sont plus annoncées, si au moins un produit `classes` l'est.
- `nav` (v0.8, recette 0.2 ; PGN en v0.9) : source de chaque correction (connexion, phrase `HDT` / `THS` / `HDG` /
  `PASHR` / `XDR` / `COG` pour la route fond, ou PGN `PGN 127250` / `PGN 127257` / `PGN 127252`, variante de `$PASHR`, cadence sur 10 s) ; `null` si la grandeur n'est pas
  disponible. Ajout compatible : BathyView l'ignore.

**`soundings`** : lot de sondes en colonnes ; mêmes champs et mêmes règles que la v0.4.
```json
{"type":"soundings","proto":"2.0","session":"3f2a…","stream":1,"seq":4182,
 "zref":"surface","datum":null,"simulated":false,
 "t0":1794393000123456,                       // µs UTC
 "dt":[0,200000,400000],                       // µs depuis t0
 "lat":[48.38012,48.38015,48.38018],
 "lon":[-4.49231,-4.49229,-4.49227],
 "z":[12.43,12.40,12.38],
 "q":[0,0,1],                                   // 0 valide, 1 douteux, 2 rejeté
 "fix":[4,4,6],                                 // facultatif : code § 2 bis
 "tvu":[0.15,0.15,0.20],                        // facultatif
 "thu":[0.068,0.068,null],                      // facultatif (v0.13) : m, 95 % ; null = inconnue
 "bi":[-21.4,-21.9,null],                       // facultatif : intensité du fond, dB
 "e1":[0.62,0.60,null],"e2":[0.18,0.17,null],   // facultatifs : 1er et 2e écho
 "chan":[0,0,0],"f_khz":[200,200,200]}          // facultatifs si donnés par flux dans status
```
- Lots toutes les 1 s par défaut (0,2 à 5 s réglable), au plus 2 000 sondes par message.
- Sondes d'un journal d'écran (v0.19, `hydrobridge sonar --sondes`) : flux en plus de ceux de la session
  (identifiants 3000 à 4095, capteur `<journal>/<voie>`, `chan` et `f_khz` dans `status.streams`), lots de 2 000
  sondes préparés une fois pour toutes, `replay:true` ; colonnes `bi`, `e1`, `e2` (arrondies à 0,01 dB et 1e-4),
  `chan`, `f_khz` ; envoyés aux abonnés de « soundings » quand le journal apparaît dans le dossier `sonar` de la
  session (service : relu toutes les 5 s ; `rejeu --servir` : une fois la session rejouée), puis par `fetch` et
  `resume` comme tout flux.
- `seq` croît de 1 par message, par flux et par session : un trou signale une perte (BathyView envoie `fetch`).
- **Ordre** (G5, même règle que le `.hbj`, § 6.5) : dans un lot, `dt` croissant ou égal ; d'un lot au suivant du
  même flux, le premier `t` n'est jamais antérieur au dernier `t` du lot précédent. Les flux sont indépendants.
  HydroBridge n'envoie pas une sonde qui violerait cet ordre : il la compte dans `status.streams[].order_refused`.
- `simulated` d'un lot est vrai dès que l'une des sources ayant servi à ces sondes est simulée ; BathyView affiche
  alors « SIMULATION » et ne mélange jamais ces sondes aux sources réelles.
- Les sondes « rejeté » sont envoyées (affichage, contrôle) ; BathyView ne les met pas en grille.
- Colonnes facultatives : absentes = inconnues pour tout le lot ; `null` = inconnue pour cette sonde. Toutes les
  colonnes présentes ont la même longueur que `z`. `chan` / `f_khz` d'une colonne priment sur ceux du flux.
- Un lot sans `zref` est ignoré par BathyView, qui ne devine jamais (§ 3).

**`journal`** (toutes les ~5 s) : `{"type":"journal","proto":"2.0","session":"…","name":"…","records":N}`.

**`session_end`** : `{"type":"session_end","proto":"2.0","session":"…","records":N,"recipe":"…"}`.

**`tiles`** : tuiles d'imagerie au niveau natif qui viennent de changer. Les pixels suivent en messages binaires
(§ 4.4), un par tuile, dans l'ordre de `tiles`.
```json
{"type":"tiles","proto":"2.0","session":"3f2a…","product":"b81e…uuid","seq":57,
 "kind":"mosaic",                                         // mosaic | bottom_intensity | hardness | classes
 "level":19,                                              // niveau WebMercator natif (pyramide : BathyView)
 "tiles":[{"x":258412,"y":180023,"bin":1}],               // bin : numéro du message binaire joint (§ 4.4)
 "bbox":[-4.4950,48.3790,-4.4870,48.3830],                // ouest, sud, est, nord (WGS84) de la partie changée
 "final":false,                                           // vrai : le produit ne changera plus
 "simulated":false}
```
- Tuile : 256 × 256 pixels sur 8 bits (0 = absent, 1 à 255 = niveau de la mosaïque). Unité, étirement et pas du
  pixel : `status.products`.
- Découpage (v0.18, `libs/geo` `TileRaster8`, le même pour les deux produits) : chaque pixel rempli de la mosaïque
  est un point à son centre, position arrondie au 1e-7°, rangé dans le pixel Web Mercator qui le contient ; deux
  points dans un même pixel : le plus faible. Les trous entre deux nœuds de la grille ne sont pas comblés dans les
  tuiles : BathyView les comble comme à l'import d'une image.
- Lots (v0.18, point 14) : au plus **64 tuiles** par message, rangées par rangée puis colonne ; `bbox` : emprise
  des tuiles du lot ; le dernier lot d'un produit qui ne changera plus porte `final`. Mosaïque calculée après coup
  (commande `sonar --mosaique`) : envoyée d'un trait, aussi vite que la file du client reste sous 1 Mio ;
  produit qui change en direct (v0.21, mosaïque en direct) : au plus un envoi par seconde et par produit, en lots d'au
  plus 64 tuiles (voir ci-dessous).
- **Mosaïque en direct** (v0.21, T19b, A-VALIDER Q56 a 1, b 1, c 1) : même identifiant que la mosaïque de
  post-traitement du même journal, `rev` fixe pendant le levé. Égalisation sur les 150 pings passés (`libs/sonar`
  `LiveSideScan`) ; étirement des niveaux figé quand 300 pings sont placés (aucune tuile avant) ; à chaque envoi, les
  tuiles touchées par les blocs de la mosaïque changés depuis l'envoi précédent, **recalculées en entier** (même
  découpage que la mosaïque entière : à la fin, chaque tuile est celle du GeoTIFF de la mosaïque en direct finale).
  Une tuile renvoyée remplace la précédente (BathyView : « reçue deux fois : la dernière ») et quitte son lot
  précédent : un lot redemandé (`fetch`, `resume`) ne porte que des versions à jour, éventuellement aucune tuile.
  Dernier envoi : `final`. La mosaïque de post-traitement (`sonar --mosaique`) la remplace ensuite (`rev` changé ;
  `rejeu --servir` l'envoie après le dernier lot en direct).
- Quand : service autonome, mosaïques de la dernière session dès qu'elles sont écrites (dossier `sonar` relu toutes
  les 5 s) ; `rejeu --servir`, mosaïques de la session une fois les sondes rejouées, avant `session_end`, marquées
  `"replay":true`. Envoyées aux clients abonnés à `tiles` (`hello.subscribe`).
- `seq` croît de 1 par produit et par session ; un trou ⇒ `fetch` de l'emprise du produit (`status.products.bbox`).
  Produit recalculé (`rev` changé) : ses `seq` repartent de 1, BathyView remplace sa source.
- BathyView range les tuiles dans **sa** base (source « Direct » de la session, marquée simulée si besoin),
  calcule la pyramide, et redessine l'emprise `bbox`.

**`contacts`** : contacts ajoutés, modifiés ou retirés par HydroBridge.
```json
{"type":"contacts","proto":"2.0","session":"3f2a…","product":"c02d…uuid","seq":4,
 "op":"upsert",                                           // upsert | delete
 "contacts":[{"id":"9b1c…uuid","t":1794393012400000,"lat":48.38101,"lon":-4.49077,
              "kind":"wreck","label":"Épave ?","size_m":[14.0,4.5,2.1],
              "origin":"operator","state":"proposed","confidence":null,
              "thumb":{"bin":1,"bbox":[-4.49085,48.38096,-4.49069,48.38106]},   // vignette PNG jointe (§ 4.4)
              "outline":[[48.38095,-4.49085],[48.38108,-4.49072],[48.38104,-4.49066],[48.38092,-4.49079]],  // v0.25
              "simulated":false}]}
```
- `delete` ne porte que `id` ; un contact « rejected » n'est pas retiré.
- BathyView range le contact et sa vignette dans sa base ; les validations / rejets faits dans BathyView restent
  dans **sa** surcouche (UUID, D8) et ne reviennent pas à HydroBridge. Une mise à jour ne change pas ce choix ; un
  contact supprimé par HydroBridge reste dans BathyView s'il y a été validé ou rejeté (A-VALIDER Q69 m).
- `seq` : compteur propre au produit, croissant, pas forcément de 1 (v0.24) ; `session` : session du contact quand
  elle diffère de celle du `status` ; `size_m` : `null` pour une valeur inconnue ; `state` toujours `proposed` (v0.24).
- Vignette (v0.24) : PNG à couleurs indexées, carré de la mosaïque autour du contact (128 × 128 pixels, nord en
  haut), au plus 512 × 512 pixels et 256 Kio ; absente tant que la mosaïque ne couvre pas le contact, envoyée ensuite
  dans un nouveau message.
- Contour (v0.25) : sommets tracés sur l'échogramme et placés au sol par HydroBridge (même calcul que le point du
  contact) ; image déformée par l'oblique et la vitesse, à prendre comme une emprise approchée. BathyView le dessine
  autour de la pastille à partir de 1:5 000.

**`fetch`** (BathyView → HydroBridge) : redemande de ce qui manque.
```json
{"type":"fetch","proto":"2.0","session":"3f2a…","req":12,
 "soundings":{"stream":1,"from_seq":4170},           // ou "from_t" : µs UTC ; facultatif
 "tiles":{"product":"b81e…","bbox":[…]},             // facultatif : toutes les tuiles de l'emprise
 "contacts":{"product":"c02d…"}}                     // facultatif : tous les contacts
```
Réponse : les messages demandés, avec `"replay":true` et `"req":12`, puis `{"type":"fetch_end","req":12}`.
Tuiles (v0.18) : les messages `tiles` du produit, chacun avec son `seq` d'origine, réduits aux tuiles qui touchent
`bbox` (messages sans tuile dans l'emprise : omis) ; produit inconnu : `fetch_end` seul. `resume.tiles` d'un
`hello` : messages des produits à partir du `seq` qui suit celui donné (produit absent : en entier, client abonné
à `tiles`).
Une session entière se redemande par `"from_t":0` ; HydroBridge relit alors son `.hbj`. Les messages `replay`
peuvent arriver mêlés aux messages en direct : BathyView les reconnaît par `seq`.

**`cursor`** (HydroBridge → clients abonnés à « cursor », v0.20, T16) : curseur de l'échogramme d'un journal
d'écran relu par `hydrobridge sonar`. Mêmes champs que la réponse `sonar_cursor` de la page
([interface de commande](hydrobridge/interface-commande.md) § 2 ; une seule écriture, `libs/c2` `WriteCursorFields`),
plus `origin`, `file`, `simulated` et, en réponse à `cursor_at`, `distance_m` et `req`.
```json
{"type":"cursor","proto":"2.0","origin":"echogram",           // echogram : clic dans une page ; map : cursor_at
 "session":"2026-11-26_1000","log":"hds_SIMULATION",           // dossier de session, journal (recette sans .sonar.json)
 "file":"hds.sl2","channel":0,"chan":0,"ping":312,             // voie du journal, code de voie (§ 2), n° de trame
 "t_log_us":1795687305120000,"t_gnss_us":1795687305318000,     // heure du journal ; heure GNSS recalée (null sans)
 "alignment":"depth",                                          // méthode du recalage (sonar_logs ; live : v0.22)
 "position":{"source":"hydrobridge","lat":48.380123456,"lon":-4.492314567,"transducer":true},
 "depth_m":12.432,"pick_m":12.38,"f_khz":200,"upper_m":0,"lower_m":30.5,"samples":1500,
 "simulated":true}
```
- `position.source` : `hydrobridge` (navigation de HydroBridge à l'heure recalée ; `transducer` : bras de levier de
  la recette appliqué), `log` (position du journal : recalage impossible), `log_pending` (position du journal, la
  navigation de la session est en lecture), `pending` ou `none` (pas de position : `lat`, `lon` null).
- Inconnus : `null` (`t_gnss_us`, `depth_m` d'une voie latérale…). `simulated` : journal simulé (recette « sonar »).
- Quand : une page pose le curseur (`sonar_cursor`) → poussé aux autres abonnés ; `cursor_at` → au demandeur (avec
  `req`) et aux autres abonnés (sans `req`) ; retrait par une page (`cursor_clear`) →
  `{"type":"cursor","proto":"2.0","clear":true}`. HydroBridge garde le dernier curseur et l'envoie à un client
  abonné juste après son `status` (BathyView relancé ou reconnecté).
- BathyView (§ 7) : marqueur sur la carte tant que la connexion dure ; aucun déplacement de la carte.

**`cursor_at`** (BathyView → HydroBridge, v0.20) : ping le plus proche d'un point de la carte.
```json
{"type":"cursor_at","proto":"2.0","req":7,"lat":48.3801,"lon":-4.4923,
 "radius_m":60,                                    // 0,5 à 5 000 m
 "session":"2026-11-26_1000"}                      // facultatif : session d'un curseur déjà reçu
```
- Session : celle donnée si HydroBridge la connaît, sinon celle de l'échogramme par défaut (session du service si
  elle a des journaux relus, sinon la plus récente) ; tous ses journaux relus et retrouvés sont cherchés.
- Route de chaque journal : voie de référence (primaire, sinon secondaire, DownScan, latéral), un point par ping,
  placé par la même fonction que la position du curseur ; distance dans le plan local (111 194,93 m par degré de
  latitude, × cos(latitude) en longitude). Ping retenu : le plus proche à moins de `radius_m`.
- v0.23 : **sonars en direct** de l'enregistrement en cours, quelle que soit la session (comme l'échogramme de la
  page) : route des pings gardés avec navigation de chaque connexion, même règle. **Fauchée** (voies latérales des
  journaux, Omniscan en direct) : ping dont la fauchée couvre le point (portée du bord, en travers du cap de la
  navigation, sinon direction de la route sur ± 5 m ; le long de la route, moitié de l'écart aux pings voisins,
  élargie en virage, voisin à plus de 5 m ignoré), quelle que soit sa distance ; plusieurs : le plus proche. Entre
  les candidats de tous les journaux et du direct (Q67 2) : ping d'une route à moins d'un tiers de `radius_m`, sinon
  fauchée, sinon rayon ; dans chaque classe, le plus proche du point.
- Réponse : `cursor` (`origin` `map`, `req`, `distance_m`), poussé aussi aux autres abonnés sans `req` ; ou `error`
  avec `req` : `invalid` (position ou rayon hors limites), `not_found` avec `reason` `no_logs` (aucun journal relu ou
  retrouvé, ni sonar en direct) ou `no_ping` (aucun ping à moins de `radius_m`), `failed` (journal illisible ou changé depuis la
  recette). Un HydroBridge antérieur à la v0.20 répond `refused`.
- Accès : lecture libre (§ 4.2, A-VALIDER Q53 e), comme `fetch` et l'échogramme de la page (Q52 f).

**`contact_at`** (BathyView → HydroBridge, v0.26) : ouvrir la fenêtre « Contact ici » d'une page sur un point de la carte.
```json
{"type":"contact_at","proto":"2.0","req":8,"lat":48.3796,"lon":-4.4906,"session":"2026-11-26_1000"}   // session facultative
{"type":"contact_at_ok","proto":"2.0","req":8,"id":"5e0c…uuid","pages":1,"passes":2}
```
- `passes` : passages dont la fauchée latérale couvre le point (règle de `cursor_at` ; pings couvrants séparés de plus
  de 20 pings : autre passage), journaux relus de la session et sonars en direct, 9 au plus, le plus proche d'abord.
- `pages` : pages appairées prévenues. 0 : BathyView ouvre `http://<hôte>:<port>/#contact=<id>` dans le navigateur ; la
  demande est gardée 5 minutes, le temps d'appairer. Une nouvelle demande remplace la précédente.
- `error` avec `req` : `not_found` (aucun sonar latéral à cet endroit), `pending` (navigation de la session en lecture :
  BathyView redemande chaque seconde, 15 fois au plus), `invalid`, `failed`. Demande refusée si elle vient de la page
  d'un autre site.

**`error`** : `{"type":"error","proto":"2.0","code":"proto|session|refused|invalid|busy|not_found|failed","message":"…","req":12}`
(message en français ; la traduction est faite par le client ; codes : voir les changements de la v0.6 ; `reason`
facultatif, v0.20 : motif de `not_found`).

### 4.4 Messages binaires joints
Un message texte qui annonce des données jointes (`bin` : 1, 2, …) est suivi **immédiatement**, sur la même
connexion, d'autant de messages binaires, dans l'ordre. Chaque message binaire : entête de 8 octets
petit-boutien `uint32 bin`, `uint32 taille`, puis les octets. Tuile : 65 536 octets compressés zlib (zlib de
`libs/util`, adler32 contrôlé) ; vignette : PNG. Un message binaire inattendu ou incomplet ferme la connexion
(BathyView se reconnecte et rattrape par `resume`).
- v0.18 : HydroBridge met un message texte et ses binaires dans la file du client d'un seul coup (`WsServer::sendAll`
  de `libs/net`) ; aucun autre message ne peut s'intercaler. Le client de `libs/c2` ferme la connexion sur : binaire
  sans message qui l'annonce, numéro `bin` hors d'ordre, taille annoncée différente de la taille reçue, tuile
  illisible (zlib, adler32, pas exactement 65 536 octets), message texte reçu avant tous les binaires annoncés.
- Mesures (T14e, mosaïque du set T14d de HydroSim, 4 729 × 1 678 pixels à 0,10 m, 126 tuiles au niveau 20) :
  tuiles compressées au niveau zlib 6 à 3,56 Mio pour 7,88 Mio bruts (rapport 2,2 : une mosaïque est bruitée) ;
  découpage et compression 0,40 s sur PC (≈ 20 Mio/s bruts) ; envoi et réception en boucle locale 0,06 s ;
  décompression 0,03 s (≈ 270 Mio/s).

## 4 bis. Base de BathyView : seul écrivain

1. **BathyView est le seul écrivain de sa base** (`.pdb`, `.pdi`, surcouches), y compris pour la mosaïque en
   direct reçue de HydroBridge (architecture § 3, C3). HydroBridge n'ouvre jamais un fichier de cette base, même
   sur la même machine.
2. HydroBridge écrit seulement ses propres fichiers : brut `.hbr.mcap` (C1), journal `.hbj` (§ 6), projet de
   session, exports à la demande (GeoTIFF des mosaïques, GPX des contacts, CSV des sondes).
3. Direct : BathyView range sondes, tuiles et contacts reçus dans une source temporaire « Direct » de la
   session ; à la fin (`session_end`), il propose d'en faire une source normale (§ 7).
4. Post-traitement (ligne de commande de HydroBridge) : le résultat est un `.hbj` réduit et qualifié (L3), des
   GeoTIFF et des GPX ; BathyView les importe comme toute donnée extérieure. Plus tard, le même résultat pourra
   être envoyé par la WebSocket (mêmes messages, `"replay":true`).
5. Couches d'attributs de fond : mises en grille par BathyView à partir des sondes (inchangé) ; jamais dans les
   tuiles de profondeur (`.pdb`) : couches d'imagerie (`.pdi`), une par flux et par attribut (v0.19, A-VALIDER
   Q46 c 1).
6. Tout est marqué **simulé** si une source simulée y a contribué.
7. Le schéma de la base (`.pdb`, `.pdi`, table `contacts`, surcouches, versions D7) est celui de BathyView ;
   ce contrat n'en dépend pas : les tuiles et contacts sont décrits par les messages.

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
| 6 | uint16 | **taille d'un enregistrement** (octets) : 36, 52 ou 56 en v1 (un fichier plus long reste lu) |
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
| **52** | float32 | `thu` (m, 95 %), NaN si absente ou inconnue (v0.13) |

Les octets 36 à 51 (extension de 16 octets) n'existent que si la taille d'enregistrement vaut 52 ou plus ; l'octet
52 (`thu`) que si elle vaut 56 ou plus. HydroBridge écrit 56 octets depuis la recette 0.7 (52 si `thu` n'est pas
dans le masque mais un attribut de fond l'est, 36 sinon) ; masque `tvu` (bit 0) posé depuis la recette 0.9.

### 6.3 Masque des champs (`uint32`)
bit 0 `tvu` · bit 1 `fix` · bit 2 `bi` · bit 3 `e1` · bit 4 `e2` · bit 5 `f_khz` · bit 6 `chan` · bit 7 `thu`
(v0.13) · bits 8 à 31 réservés. Les champs t, lat, lon, z, qualité et flux sont toujours présents. Un champ dont le bit est à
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
- En direct (v0.6) : un lot C2 = des enregistrements contigus ; un flux absent de l'entête ouvre le fichier
  suivant de la session (`<nom>_2.hbj`…).
- Un écrivain qui n'a pas d'attributs de fond écrit des enregistrements de 36 octets (masque bits 2 à 7 à 0) ; avec
  `thu`, 56 octets. Fichiers de référence de chaque taille : `tests/libs/data/` (`ref_56.hbj` : `thu`), relus par
  `bathycore/model` et par `tools/hbj.py`.
- Lecture et écriture : `bathycore/model` (une seule implémentation pour HydroBridge et BathyView).
- La ligne de commande exporte en CSV (lisible par l'import « format personnalisé » de BathyView).
- L'archive brute (C1) est un fichier séparé au format **MCAP** (`.hbr.mcap`, retenu, architecture D5), pour le
  post-traitement ; elle suit les **règles MCAP** de l'architecture (§ 3) : `MCAP_PUBLIC` vide, ouverture par notre
  propre couche de fichiers (note fichiers v0.2, § 2.0). HydroSim pourra en produire pour servir de référence de rejeu.
- Le `.hbj` lui-même est ouvert par la même couche (`bathycore/util` : chemins UTF-8 sous Windows, positions 64 bits,
  convention D9).

## 7. Côté BathyView (comportement attendu, v1)
- Client de la WebSocket de HydroBridge (hôte et port réglés, `localhost:10120` par défaut) ; sans service
  joignable, fonctionnement normal sans direct, état « HydroBridge : déconnecté ».
- Couche « direct » : sondes de la session affichées tout de suite (points colorés par la palette, trace),
  réduction au ZH par le module de marée si `zref = surface`. Sondes « douteux » et « rejeté » dessinées
  autrement (contour, gris) ; bandeau « GNSS À L'ESTIME » quand `status.gnss` l'annonce.
- Mise en grille périodique dans la source temporaire « Direct », sans interpolation ou avec la règle des levés
  en lignes ; seules les sondes « valide » (et « douteux » si l'utilisateur le choisit) y entrent.
- **Attributs de fond** : lus dans `soundings` et `.hbj` ; **pas** mis dans les tuiles de profondeur `.pdb` ; mis
  en grille en couches d'imagerie séparées par appareil, voie et fréquence.
- **Imagerie et contacts** : tuiles et contacts reçus rangés dans la base (pyramide calculée par BathyView),
  emprise redessinée ; symbole par nature, libellé, vignette au clic, filtre par état ; export GPX à la demande.
- Trou de `seq` ou reconnexion : `fetch` ou `resume`.
- **Curseur de l'échogramme** (v0.20, A-VALIDER Q53) : abonnement « cursor » ; marqueur (cercle et croix) au ping
  avec une étiquette (heure, profondeur, SIMULATION) tant que la connexion dure ; menu du clic droit
  « Échogramme : ping le plus proche » (rayon : 24 pixels de l'échelle de la carte, de 2 à 2 000 m) ; réponse sans
  ping montrée 5 s en bandeau.
- En fin de session : proposer de convertir la session en source normale (relecture complète par `fetch` ou
  import du `.hbj`, analyse du levé, interpolation, priorités). **Refuser** la conversion en source normale d'une
  session simulée, sauf demande explicite (elle reste marquée simulée).

## 8. Points à trancher
1. Réduction au ZH : par défaut côté BathyView (proposé), option côté HydroBridge.
2. ~~Journal binaire `.hbj`~~ → retenu (§ 6).
3. JSON en colonnes et lots de 1 s (proposé) ; plafond de 2 000 sondes par message.
4. Préfixe des messages `HYDROBRIDGE_` (à changer si le nom change).
5. ~~Format de l'archive brute~~ → **fermé : MCAP** (architecture D5 clos) ; essai réussi le 2026-11-27 sous Windows
   32 bits (MSVC x86, `msvcp140.dll` d'OpenCPN), Linux x86_64 / i686 / arm64 / armhf (`HydroBridge_pi-essai-mcap.md`) ;
   règles en vigueur : `MCAP_PUBLIC` vide, ouverture par notre propre couche (§ 6.5).
6. Signe du pilonnement (PGN 127252, XDR) : confirmer avec une capture d'un appareil réel. En v0.8 : `$PASHR`
   selon la variante réglée (SBG : positif vers le bas, documentation sbgECom 5.8 ; NovAtel, WASSP : vers le haut) ;
   signes de `XDR` et du `$PASHR` NovAtel / Trimble à confirmer avec une gîte connue.
7. Le fichier de set HydroSim comme format d'échange du registre des capteurs (proposé) ou un format propre à HydroBridge.
8. Hypothèse d'empreinte du sondeur (axe ou portée minimale du cône) dans la recette par défaut → **portée
   minimale** retenue pour la recette « direct » 0.2 (A-VALIDER Q34 g) : empreinte à la verticale du transducteur ;
   l'axe incliné reste possible pour le post-traitement.
9. ~~Estime : `dr_max_s` et `k`~~ → **fermé** (A-VALIDER Q39 b, v0.12) : `dr_max_s` = 10 s et `k` = 0,05 par
   défaut, réglés dans `hydrobridge.json` seulement, enregistrés dans le brut et relus par `rejeu` ; estime de
   HydroBridge en plus de celle du récepteur (§ 2 bis).
10. ~~Code `fix` dans `stream`~~ → gardé dans les 4 bits hauts (§ 6.2) ; l'enregistrement s'allonge par
    l'extension annoncée dans l'entête.
11. ~~Accès aux messages bruts~~ → connexions propres (liaison directe, architecture § 6) ; API en secours.
12. ~~Version du format `.pdi`~~ → **fermé par D7** : versions `majeure.mineure` dans `.pdb` et `.pdi`, document de
    format tenu par BathyView (`BathyView_pi-format-c3`) ; HydroBridge écrit une version annoncée.
13. ~~Modification des contacts depuis BathyView~~ → **fermé par D8** : surcouche dans la base de BathyView,
    repérée par l'UUID du contact, reprise par le post-traitement comme éditions ; ni écriture dans le fichier de
    HydroBridge, ni commande vers HydroBridge.
14. ~~Fréquence des messages `TILES` et taille des lots~~ → **v0.18** (T14e, A-VALIDER Q50 d) : au plus 64 tuiles
    par message ; mosaïque calculée après coup envoyée d'un trait (file du client sous 1 Mio) ; au plus un message
    par seconde et par produit pour un produit qui change en direct (à appliquer avec T14f et suivantes).
15. Codes de voie (`chan`) : table du § 2 à confirmer pour Humminbird et Garmin (décodeurs).
16. Format de la recette (liste des étapes, paramètres, empreinte) : à définir (conception v0.3, § 13).
17. ~~Ordre des sondes, champ absent~~ → **fermés par G4 et G5** (architecture v0.9, § 3.2) : § 4 et § 6.5 ; écrivain
    de `bathycore/model` `v0.1.1`.
18. Transport (v0.5) : port 10120 et mémoire de 10 min **retenus** (v0.6, session 4) ; entête binaire de 8 octets
    et tuiles 256 × 256 sur 8 bits compressées zlib : **gardés** (v0.18, mesures du § 4.4 en boucle locale sur PC) ;
    reste à mesurer sur un Raspberry Pi 4 et en Wi-Fi (A-VALIDER Q50 e) : la compression d'une mosaïque est faite une
    fois par version du produit, l'envoi de 3,6 Mio prend quelques secondes à 10 Mbit/s.
19. ~~Accès réseau au service~~ → **fermé** (A-VALIDER Q5) : réseau du bord, lecture libre, commandes avec code
    d'appairage (§ 4.2). Forme du code et de son stockage : **fermé** (A-VALIDER Q24, T05a) :
    `hydrobridge/interface-commande.md` § 1.
20. Préfixe `HYDROBRIDGE_` (point 4) : sans objet en 2.0 (noms de type `soundings`…).
