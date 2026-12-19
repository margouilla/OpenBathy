# T16 — curseur partagé entre l'échogramme de HydroBridge et la carte de BathyView (suite de la V2)

Date : 2026-12-10. Applique : architecture OpenBathy (§ 6.2), conception HydroBridge v0.3 (§ 7, § 12 V2, § 13 A7),
contrat C2 v0.19 (§ 4), interface de commande (§ 2, `sonar_cursor`), A-VALIDER Q52 e, f, k (curseur proposé, lecture
libre), Q46 b (échogramme dans la page, curseur sur la carte « plus tard »), Q24 (lecture libre, commandes appairées).
Aucun prérequis HydroSim : les essais reprennent le set et le journal de T14f / T14g (`set_t14f.json`,
`simule_hds_t14f.sl2`, capture `hydrosim_n2k_t14f.tsv`). Questions à l'auteur : `A-VALIDER.md` **Q53**.

## But

Le curseur de l'onglet « Échogramme » (Q52 e) et la carte d'OpenCPN se répondent :

- **échogramme → carte** : un clic sur une bande de l'échogramme pose le curseur ; BathyView montre sur la carte
  l'endroit du ping (heure GNSS recalée, position par la navigation de HydroBridge, profondeur) ;
- **carte → échogramme** : depuis la carte, BathyView demande « le ping le plus proche d'ici » ; HydroBridge le
  cherche dans les journaux relus de la session, pose le curseur dessus et le pousse à tous ; la page de
  l'échogramme suit (journal, vue centrée sur le ping, curseur).

Rien ne se calcule dans BathyView : HydroBridge seul connaît journaux, recalage et navigation.

## Messages (contrat C2 v0.20, protocole 2.0 : ajouts compatibles)

**`cursor`** (HydroBridge → clients abonnés à « cursor » dans `hello.subscribe`) : les champs de la réponse
`sonar_cursor` (interface de commande § 2 ; une seule écriture, `libs/c2` `WriteCursorFields`), plus
`origin` (`echogram` : clic dans une page ; `map` : demande de la carte), `file` (nom du journal), `simulated`,
`distance_m` (demande de la carte : distance du point demandé au ping). Effacement : `{"type":"cursor",
"proto":"2.0","clear":true}`. HydroBridge garde le dernier curseur et l'envoie à un client qui s'abonne, après
`status` (BathyView relancé, page rechargée).

```json
{"type":"cursor","proto":"2.0","origin":"echogram","session":"2026-11-26_1000","log":"hds_SIMULATION",
 "file":"hds.sl2","channel":0,"chan":0,"ping":312,"t_log_us":1795687305120000,"t_gnss_us":1795687305318000,
 "alignment":"depth","position":{"source":"hydrobridge","lat":48.38012,"lon":-4.49231,"transducer":true},
 "depth_m":12.43,"pick_m":12.38,"f_khz":200,"upper_m":0,"lower_m":30.5,"samples":1500,"simulated":true}
```

**`cursor_at`** (BathyView → HydroBridge ; lecture, comme `fetch`) :
`{"type":"cursor_at","proto":"2.0","req":7,"lat":48.38,"lon":-4.49,"radius_m":60,"session":"…"}` —
`session` facultatif (dossier de session d'un curseur déjà reçu ; sinon la session de l'échogramme par défaut :
celle du service si elle a des journaux relus, sinon la plus récente). Réponse au demandeur : le `cursor`
(`origin:"map"`) avec `req` ; aux autres abonnés : le même sans `req`. Erreurs (`error` avec `req`) :
`invalid` (position ou rayon hors limites), `not_found` (aucun ping à moins de `radius_m`, ou aucun journal relu :
champ `reason` `no_ping` | `no_logs`), `failed` (journal illisible ou changé).

**`cursor_clear`** (page → HydroBridge, interface de commande, `proto` 2.1) : efface le curseur pour tous
(`cursor` `clear`).

`sonar_cursor` (page) inchangé pour la page ; il pousse en plus le `cursor` (`origin:"echogram"`) aux autres
abonnés.

## Recherche du ping le plus proche (HydroBridge)

- Une **route** par journal relu de la session : pour la voie de référence (primaire, sinon secondaire, sinon
  DownScan, sinon latéral), heure et position de chaque ping, par **la même fonction** que la position du
  curseur (navigation de HydroBridge à l'heure recalée, bras de levier de la recette ; sinon position du journal).
  Gardée en mémoire (journal, taille, navigation prête ou non) ; recalculée quand la navigation de la session
  devient prête.
- Ping le plus proche : distance plane locale (mètres par degré de `libs/sonar`), `libs/sonar`
  `EchoNearestPosition` ; refus au-delà de `radius_m` (0,5 à 5 000 m).
- **Depuis le 2026-12-18 (A-VALIDER Q66 a 1, b 1, contrat C2 v0.23)** :
  - **sonars en direct** de l'enregistrement en cours (`OpenSonar`) cherchés aussi, quelle que soit la session : une
    route par connexion, tenue à jour au fil des pings (pings gardés par l'échogramme en direct et pourvus de
    navigation ; position = celle du curseur, transducteur si le décalage de la connexion est réglé ; cap de la
    navigation) ; pings oubliés de l'échogramme retirés de la route. Un ping du direct trouvé : `cursor` sur le
    journal « live:<connexion> » ; la page pose le curseur sur la bande du direct (vue centrée sur le ping : elle
    cesse d'avancer seule) ;
  - **fauchée d'un sonar latéral** : routes en plus pour les voies 3, 4, 5 d'un journal (portée de chaque bord tirée
    des limites de l'image, `EchoSwathOf`) et la voie 5 de l'Omniscan ; `libs/sonar` `EchoSwathPosition` : ping dont
    la fauchée couvre le point (en travers du cap ; le long de la route, moitié de l'écart aux pings voisins, élargie
    en virage, voisin à plus de 5 m ignoré, 0,25 m au moins ; cap inconnu : direction de la route sur ± 5 m comme la
    mosaïque), quelle que soit sa distance ; plusieurs : le plus proche du point ;
  - rayon de 24 pixels gardé pour les voies de référence ; entre les candidats de tous les journaux et du direct
    (A-VALIDER Q67 2) : ping d'une route à moins d'un tiers du rayon (trace visée), sinon fauchée, sinon rayon ; dans
    chaque classe, le plus proche du point. `no_logs` : ni journal relu, ni sonar en direct.
- Puis même réponse que `sonar_cursor` sur ce ping (heure, position, profondeur, fond lu, fréquence, portée).

## BathyView

- Client du direct (`libs/c2` `Client`) : abonnement « cursor » ; dernier curseur gardé dans la vue
  (`ClientView::cursor`, numéro de changement) ; `requestCursorAt` envoie `cursor_at` et note la réponse
  (curseur ou erreur, temps aller-retour).
- **Carte** : marqueur du curseur (cercle et croix, halo blanc) au ping, étiquette « Échogramme hh:mm:ss UTC ·
  profondeur » (SIMULATION si simulé) ; tant que le direct est connecté ; effacé à la déconnexion (HydroBridge le
  renvoie à la reconnexion). La carte **ne se déplace pas** vers le curseur.
- **Menu du clic droit** de la carte : « Échogramme : ping le plus proche » (visible quand le direct est connecté) ;
  rayon = 24 pixels de l'échelle de la carte (de 2 à 2 000 m) ; réponse « aucun ping » montrée 5 s en bandeau.
- Textes en anglais et en russe (tables de BathyView). Couleurs de nuit : **non traitées** (session de l'auteur).
- Partie sans fenêtre (`core/LiveCursor`) : étiquette, rayon, décision d'affichage ; essayée par `test_core`.

## Page de HydroBridge

- Abonnement « cursor ». Un `cursor` venu de la carte (`origin:"map"`) : onglet « Échogramme » ouvert ⇒ session et
  journal choisis si besoin, vue centrée sur le ping (largeur gardée), curseur posé, encadré du curseur rempli ;
  onglet fermé ⇒ gardé et appliqué à la prochaine ouverture de l'onglet. Curseurs des autres pages : ignorés.
- Bouton « Retirer le curseur » sous l'encadré du curseur (`cursor_clear`).

## Étapes

1. `libs/c2` : `Cursor`, `CursorAt`, `WriteCursorFields`, `Encode` / `Decode` ; client (abonnement, demande,
   réponse, temps aller-retour) ; essais `test_c2`.
2. `libs/sonar` : `EchoNearestPosition` ; essai `test_sonar`.
3. HydroBridge : `EchogramService` (fonction unique de position, routes, `cursorAt`), `App` (`cursor_at`,
   `cursor_clear`, poussée du `cursor`, dernier curseur aux nouveaux abonnés par le crochet `ServiceOptions::onWelcome`),
   tables anglaise et russe ; essais `test_echogram` (poussée, demande de la carte, erreurs, délais).
4. Page : abonnement, suivi, bouton ; `hydrobridge_page_js`.
5. BathyView : client, marqueur, menu, bandeau, textes ; `test_core` (partie sans fenêtre).
6. Documentation : contrat C2 v0.20, interface de commande, conception § 12 et § 13 A7, journaux « Non publié »,
   DECISIONS, A-VALIDER Q53, cet état.
7. Compilation : MSVC x86 (BathyView) et x64 (HydroBridge), WSL Debian GCC puis Clang (`-Wall -Wextra`, 0
   avertissement), essais ; CI sur les 9 plateformes.

## Fini quand

0 avertissement (MSVC x86 et x64, GCC et Clang sous WSL) ; tous les essais verts (empreintes T14a et T14g
inchangées) ; CI verte sur les 9 plateformes ; documentation à jour ; bilan à l'auteur (délai entre le clic et
l'affichage sur PC, estimé sur Raspberry Pi).

## État

- **2026-12-10** : plan écrit.
- **2026-12-10** : **T16 fait** (étapes 1 à 6).
  - `libs/c2` : `Cursor`, `CursorAt`, `WriteCursorFields`, `Encode` / `Decode`, `Error::reason` ; client :
    abonnement « cursor », dernier curseur dans la vue, `requestCursorAt` et sa réponse (temps aller-retour).
    **Défaut d'avant T16 corrigé** : le client refusait le `status` d'un HydroBridge au repos qui n'avait encore rien
    enregistré (« status sans session ») et restait « en connexion » ; un tel `status` est maintenant accepté
    (`state` `idle` seulement).
  - `libs/sonar` : `EchoNearestPosition`.
  - HydroBridge : `EchogramService::cursor` (remplace `writeCursor`) et `cursorAt` (routes gardées par journal,
    position par `PingPlacer`, la même fonction pour le curseur et la route) ; `App` : `cursor_at`, `cursor_clear`,
    poussée du curseur aux autres abonnés, dernier curseur envoyé après le `status` d'un nouvel abonné
    (`ServiceOptions::onWelcome`) ; textes anglais et russes.
  - Page : abonnement « cursor », suivi d'un curseur venu de la carte, ligne « Carte », bouton « Retirer le curseur ».
  - BathyView : `core/LiveCursor` (rayon, étiquette, bandeaux), marqueur dans `BathyRenderer`, menu du clic droit
    « Échogramme : ping le plus proche », bandeau de 5 s, délai de réponse dans opencpn.log ; textes anglais et
    russes ; aide (guide français et anglais). Couleurs de nuit non touchées.
  - Essais : `c2` (messages, refus, client), `sonar` (`EchoNearestPosition`), `hydrobridge_echogram` (curseur poussé
    à un client de `libs/c2`, demande de la carte, page qui reçoit, erreurs, effacement, aucun journal),
    `bathyview_core` (rayon, étiquette, bandeaux, traductions), `hydrobridge_page_js`.
  - Mesures (PC, boucle locale, journal HydroSim de 615 pings) : clic dans la page → curseur reçu par le client de la
    carte **1,0 ms** ; demande de la carte → réponse **1,3 ms** la première fois (route de 615 points en 0,1 ms,
    recherche 1,1 ms), **0,9 ms** en moyenne ensuite (1,0 ms au pire sur 20) ; curseur reçu par la page 1,3 ms après
    la demande. Raspberry Pi 4 : estimé en A-VALIDER Q53 k.
  - Questions : A-VALIDER **Q53** (recommandations appliquées en attendant).
- **2026-12-10** : compilation sans avertissement (MSVC x86 et x64 ; GCC 14.2 et Clang 19.1 sous WSL Debian) ;
  essais verts (WSL : 74 sur 75, `bathyview_symbols` en échec local connu, GDAL de Debian) ; empreintes T14a et
  T14g inchangées ; commit `1c26d9f`, **CI verte sur les 9 plateformes** (run 48578264699). T16 clos, Q53 en attente.
- **2026-12-11** : **essai visuel de l'auteur réussi** (Windows, OpenCPN, session simulée gardée par
  `test_echogram --garder`) : marqueur et étiquette sur la carte, avec et sans OpenGL, carte immobile, dernier curseur
  revenu à la reconnexion ; clic droit vers la page (onglet ouvert ou fermé), bandeau « aucun ping », menu retiré à
  l'arrêt de HydroBridge, « Retirer le curseur » ; textes anglais et russes. Délais relevés dans `opencpn.log`
  (aller-retour vu par BathyView, ping trouvé) : **1,9 à 3,5 ms** ; « aucun ping » : 1,0 à 1,3 ms.
- **2026-12-11** : Q53 acceptée par l'auteur ; mesure sur Raspberry Pi reportée.
- **2026-12-18** : **A-VALIDER Q66 appliquée** (a 1, b 1) : sonars en direct et fauchée latérale (voir « Recherche du
  ping le plus proche »). `libs/sonar` : `EchoSwathOf`, `EchoSwathPosition`, `EchoRoutePoint` (portées, cap),
  `LiveEchoPing::headingRad` ; HydroBridge : `OpenSonar::nearestAt` (route par connexion), `EchogramService::cursorAt`
  (routes par voie, candidats du direct), compteurs `cursorAtSwath`, `cursorAtLive`. Essais : `sonar` (fauchée :
  bords, portée, fin de ligne, virage, deux lignes, trou, arrêt), `hydrobridge_open_sonar` (ping du direct sans
  journal relu, clic à bâbord de l'Omniscan à 25 m de la route, aucun ping loin de tout), `hydrobridge_echogram`
  (clic dans la fauchée de la voie 5 des journaux Humminbird et Garmin).
- **2026-12-18** : essai à l'œil : un clic sur la mosaïque tombait souvent sur une autre trace dans le rayon
  (`hds.sl2`, Ping 1D, autre branche), règle « le plus proche » ; **A-VALIDER Q67** tranchée (2) : trace à moins d'un
  tiers du rayon, puis fauchée, puis rayon. Le curseur de `hds.sl2` « qui recule » suit le vrai trajet du levé T14f
  (aller-retour à 19 m) : pas un défaut.
- **2026-12-19** : 2ᵉ essai à l'œil, toujours « seulement `hds.sl2` » : **défaut de `libs/c2`** depuis T19d (contrat
  v0.22), le décodage d'un `cursor` refusait `ping` −1 (ping du direct) ; BathyView jetait donc le curseur d'un clic
  dans une bande du direct et la réponse de `cursor_at` sur un ping du direct. Corrigé (BathyView à réinstaller) ;
  `hds.sl2` (T14f) et le direct (T19d) sont deux levés différents (pas la même route).
- **2026-12-19** : **essai à l'œil de l'auteur réussi** (Q66, Q67, correction de `libs/c2`) : clic dans une bande du
  direct montré sur la carte ; clic droit sur la mosaïque de l'Omniscan, à bâbord, à tribord et en fin de virage :
  ping de l'Omniscan sur la trace en face du point, bande du direct centrée dans la page.
- **2026-12-19** : WSL (Debian12 GCC 12, Debian GCC 14, Clang 19 : 84/84, 0 avertissement) ; commit `9ee560a`, **CI
  verte sur les 9 plateformes** (run 50492298939). Q66 et Q67 closes.
