# Journal des modifications / Changelog

## Non publié

### 2026-12-28 — arrêt du service

- **Correction** : à l'arrêt, le dernier message envoyé à BathyView (la fin de session) pouvait être perdu si son envoi
  n'était pas terminé.
- Une demande d'accès Signal K reçue pendant l'arrêt de HydroBridge n'est plus lancée (elle pouvait finir en arrêt brutal ;
  vu à la relecture, jamais constaté).
- Essais : clients et serveurs WebSocket détruits avant les données dont leurs fils se servent ; `hydrobridge_app` affiche
  ses étapes sans tampon.

### 2026-12-28 — noms des sondeurs dans la langue de l'utilisateur

- « Sondeur SD (DPT, …) » est traduit dans l'état de la page web et dans `info` et `rejeu` ; les journaux et les sorties JSON
  ne changent pas.
- README : `hydrobridge.json` peut contenir un nom d'utilisateur (dossier de données), à relire avant de l'envoyer.

### 2026-12-28 — session coupée par un arrêt brutal

- **Correction** : après un arrêt brutal (coupure de courant, programme tué), `info`, `rejeu` et les exports
  lisaient 0 message dans le brut, sans erreur. Les données étaient bien enregistrées : les anciennes sessions coupées se
  relisent maintenant, sauf la dernière seconde environ.
- Outil d'essai `tools/nmea-replay/` : rejoue un journal NMEA 0183 en UDP vers HydroBridge (Windows, rien à installer).

### 2026-12-27 — paquets d'essai (A-VALIDER Q77 b)

- Archives pour Windows x64, Linux x86_64 et Raspberry Pi 64 bits (Debian 12 ou plus récent) gardées par la CI, en plus de
  macOS. Pas de release.

### 2026-12-25 — texture dans les classes de fond (A-VALIDER Q75)

- Sonar latéral : les fonds sont classés d'après la force de l'écho **et la texture** (rides, blocs). Deux classes peuvent
  avoir le même écho ; colonne « Texture » (lisse, moyenne, marquée) dans la page. Le sondeur n'est pas concerné.
- « Fond peut-être uniforme » n'est plus donné quand la texture change. Un classement refait repart avec des classes sans
  nom. Réglé sur des données **simulées seulement**.

### 2026-12-24 — classes de fond (T19i, A-VALIDER Q73)

- Échogramme, « Classer les fonds… » : journaux relus cochés classés en 2 à 6 classes (4 au départ) d'après la force de
  l'écho, mailles de 5 m ; sonar latéral, sinon sondeur le long de la route. Les classes n'ont pas de nom : on les nomme
  dans la page. Couche « Nature du fond » servie à BathyView ; un nouveau calcul remplace le précédent.
  **Classes d'écho, non vérifiées : ce n'est pas une nature de fond.**
- Avertissements : niveau changé d'un coup, appareils ou portées différents, échantillons du sondeur trop espacés, classes
  très proches (fond peut-être uniforme), profondeur très variable (Q74).
- Exports « Nature du fond » : GeoTIFF et légende CSV. Ligne de commande : `sonar --classes <2-6>`, `export --produit
  classes-tif` ou `classes-csv`.
- Essayé sur des journaux **simulés seulement**. Limites : fonds à des profondeurs très différentes (67 % de mailles
  justes) ; un fond uniforme est quand même découpé en classes.

### 2026-12-24 — contact depuis la carte, recherche d'objets (T19k, A-VALIDER Q72)

- « Contact ici dans HydroBridge… » (menu de la carte de BathyView) : la page appairée ouvre sa fenêtre « Contact ici »
  sur le passage le plus proche ; « Autre passage (2 sur 3) » pour en changer. Plusieurs pages : bandeau « Ouvrir /
  Ignorer », la première l'emporte. Aucune : BathyView ouvre le navigateur.
- Échogramme, « Chercher des objets » : sur demande, journaux relus cochés, réglage « Prudente » ou « Sensible ». Les
  suggestions (cercles en pointillé) restent dans la page : « Voir », « Garder… » (traits de l'ombre déjà placés, à
  vérifier), « Écarter » (plus proposée). Jamais envoyées à BathyView ni exportées avant d'être gardées.
  **Aide au repérage : des objets peuvent manquer.**

### 2026-12-24 — `e2` du Ping 1D plus stable (suite de HS-4)

- 2ᵉ écho mesuré sur au moins 4 échantillons ; réglage écrit dans les recettes (`e2_window_min_samples`). Avec les
  échantillons grossiers du Ping 1D à grande portée, `e2` ne renseigne pas sur la dureté du fond.

### 2026-12-23 — exports pour la recherche (T19h, A-VALIDER Q71)

- Page, nouvel onglet « Exports » : session, intervalle UTC facultatif, sondes (CSV), mosaïques (GeoTIFF), contacts (GPX et
  GeoJSON), recettes (JSON) ; un produit absent est grisé avec sa raison. Fichiers enregistrés par le navigateur : rien
  n'est ajouté à la session, **rien n'est envoyé**.
- CSB de l'OHI (schéma 3.1.0, GeoJSON ou CSV et métadonnées JSON) : appareils appairés seulement, licence CC0 1.0 à
  accepter à chaque export, sondes valides seulement ; réglages gardés dans `hydrobridge.json`, jamais dans le brut.
- Ligne de commande : `export --produit`, `--debut`, `--fin`, `--csv`, `--cc0`.
- Contacts : GPX nommé `<session>_contacts.gpx` (`_SIMULATION` si simulé).
- `tools/check_data_exports.py` : exports relus sans HydroBridge (colonnes, géométrie, marque SIMULATION, schéma CSB).

### 2026-12-22 — loupe et contour des contacts (suite de T19e, A-VALIDER Q70)

- Loupe de « Contact ici » / « Modifier le contact » : molette = zoom autour du pointeur (Maj : profondeur seule),
  glisser hors d'un trait = déplacer la vue, deux doigts, boutons « − », « + », « Vue de départ » ; de 4 pings sur
  2 m jusqu'à ± 60 s et toute la portée ; image redemandée au service 0,15 s après le dernier geste.
- Modes « Ombre » et « Contour » : clics = sommets d'un polygone (fermé par un clic sur le premier sommet ou un
  double-clic ; sommet déplaçable ; « Effacer le contour »), 3 à 64 sommets. Chaque sommet est placé au sol par le
  service (même calcul que le point) ; le contour donne la position du contact (centre de sa surface), la longueur
  et la largeur (plus petit rectangle qui le contient ; champs toujours modifiables) ; gardé dans `contacts.json`,
  envoyé à BathyView (`outline`, contrat C2 v0.25), écrit dans la description du GPX. Le pointage seul reste
  possible. Épave de T19e (20 × 5 m) : contour 21,9 × 6,8 m, cap 60°, centre à 3,9 m (point seul : 7,0 m).

### 2026-12-22 — contacts du sonar latéral (T19e, A-VALIDER Q69)

- Échogramme de la page : clic droit (au doigt, appui long) sur une bande latérale, sur journal et en direct :
  « Contact ici… », « Curseur ici » ; sur un contact : « Modifier le contact… », « Supprimer le contact… ». Fenêtre
  avec loupe : heure, position (« position du journal » si le journal n'est pas recalé), bord et distance, hauteur du
  sonar au-dessus du fond ; ombre mesurée par deux traits, hauteur calculée (h × ombre / (distance + ombre)) ; type,
  nom, longueur, largeur, note. En direct, la vue s'arrête tant que la fenêtre est ouverte.
- Liste « Contacts » sous les bandes (Voir, Modifier, Supprimer), case « Contacts » ; symboles sur les bandes.
  « Exporter GPX » (`/contacts.gpx`, « SIMULATION » devant le nom d'un contact simulé). Ajout, modification et
  suppression : appareils appairés ; lecture libre.
- Contacts gardés avec la session (`contacts/contacts.json`, vignettes PNG) et envoyés à BathyView (message
  `contacts`, contrat C2 v0.24) avec leur vignette tirée de la mosaïque ; `rejeu --servir` sert aussi ceux de la
  session. Commandes `contact_list`, `contact_measure`, `contact_save`, `contact_delete`, message `contacts_changed`.
- Textes en anglais et en russe.

*English* — Side-scan contacts: right-click (long press) in the echogram, window with a magnifier and shadow
measurement (height by the shadow), list, GPX export; kept with the session and sent to BathyView with a thumbnail.

### 2026-12-21 — Ping 1D : 2ᵉ écho (`e2`) juste à grande portée (A-VALIDER Q68)

- `e2` n'est plus nul à tort quand la portée du Ping 1D est grande (profil de 200 points). Les deux nouvelles bornes
  sont enregistrées avec les réglages du traitement (`e2_lead_min_samples`, `e2_base_min_samples`).
- `hydrobridge_open_sonar` et l'essai croisé jugent la valeur de `e2` contre le modèle de HydroSim et la dureté vraie.

*English* — Ping 1D `e2` is no longer wrongly zero at long range; tests now judge its value against true hardness.

### 2026-12-19 — sonars ouverts en direct : données d'essai refaites, essai croisé avec HydroSim (T19d, A-VALIDER Q60 g)

- Essais seulement, aucun changement du programme. Données SIMULÉES de T19d refaites avec HydroSim 0.9.15
  (`tools/make_t19d_data.py`) : fenêtre de 190 à 680 s, navire à 3 nœuds, Omniscan à 10 pings/s, pings sans fond
  du Ping 1D (aération du set). `hydrobridge_open_sonar` juge maintenant ce qui n'était qu'affiché : roche (26 échos)
  et bloc (13 échos, par ses ombres) retrouvés sur la mosaïque en direct comme l'épave ; pings sans fond sans sonde
  ni attribut mais dans l'échogramme ; `e2` inconnu quand le 2ᵉ écho sort du profil (sa valeur attend une portée
  manuelle du Ping 1D dans HydroSim, A-VALIDER Q68). Mosaïque de référence de l'essai ramenée aux niveaux des tuiles
  par l'étirement figé du service (et non celui de l'affichage).
- Essai croisé, en local : `test_open_sonar --croise` reçoit les vrais flux de HydroSim (`tools/croise_t19d.py` :
  Ping 1D en UDP 9090, Omniscan 450 en TCP 51200, NMEA en UDP) pendant un enregistrement et juge sondes, attributs,
  échogramme et mosaïque en direct contre la vérité de HydroSim, puis rejeu = direct
  (`docs/hydrobridge/taches/T19d-essai-croise.md`).

*English* — Tests only, no program change. T19d SIMULATED test data regenerated with HydroSim 0.9.15: longer window,
3 kn, Omniscan at 10 pings/s, Ping 1D no-bottom pings. `hydrobridge_open_sonar` now judges the rock and the block on
the live mosaic, no-bottom pings and unknown `e2` beyond the profile. Local cross test against HydroSim's real
network streams (`test_open_sonar --croise`, `tools/croise_t19d.py`).

### 2026-12-18 — « Échogramme : ping le plus proche » : sonars en direct et fauchée (A-VALIDER Q66)

- L'entrée du clic droit de BathyView cherche aussi les **pings des sonars en direct** (Omniscan, Ping 1D) de
  l'enregistrement en cours : le curseur se pose sur la bande du direct dans l'échogramme de la page.
- Un clic **dans la fauchée d'un sonar latéral** (image de la mosaïque, loin de la trace du bateau) trouve le ping
  qui a insonifié ce point, à bâbord comme à tribord ; le rayon de 24 pixels reste pour les autres voies. Un clic
  tout près d'une trace (moins de 8 pixels) la vise ; sinon la fauchée l'emporte sur les traces du rayon. Contrat C2 v0.23 (sans champ nouveau ; BathyView inchangé).

*English* — BathyView's "Echogram: nearest ping" also searches the **live sonars** (Omniscan, Ping 1D) of the
current recording (the cursor lands on the live strip of the page's echogram), and a click **inside a side-scan
swath** (on the mosaic image, away from the boat's track) finds the ping that insonified that point, port or
starboard; the 24-pixel radius is kept for the other channels. A click right next to a track (under 8 pixels)
targets that track; otherwise the swath wins over tracks within the radius.
C2 contract v0.23 (no new field; BathyView unchanged).

### 2026-12-18 — affichage de l'échogramme dans la page (T19j, A-VALIDER Q62, Q65)

- Onglet « Échogramme » : **plusieurs journaux et sonars en direct à la fois**, cochés dans la liste « Journaux »
  (une case par voie sous chaque journal coché) ; leurs bandes sont empilées sur **un même axe du temps** (heure
  GNSS ; journal daté non recalé : heure du journal, dit sur sa bande ; journal sans date : montré seul) : un zoom du
  temps, un curseur montré dans toutes les bandes, toujours partagé avec la carte de BathyView (un curseur de la carte
  sur un journal non coché le coche). Une session à la fois.
- **Profondeur** : échelle automatique par défaut, la bande s'arrête à la plus grande portée **de la vue** (recalculée
  par HydroBridge à chaque déplacement ou zoom) ; Maj + molette (ou deux doigts écartés à la verticale) : zoom autour
  du pointeur ; Maj + glisser (ou deux doigts déplacés à la verticale) : déplacer ; double-clic ou double appui :
  retour à l'échelle automatique ; zoom propre à chaque bande.
- **Bandes** : cachées (✕ ou case de la voie), déplacées (▲ ▼ ou prise ⠿ à glisser), hauteur réglée par la poignée
  sous la bande (60 à 1 000 px ; double-clic : hauteur de départ) ; disposition gardée par le navigateur, bouton
  « Disposition par défaut ». Données simulées : « SIMULATION » sur chaque bande et dans le curseur. Textes nouveaux
  en anglais et en russe.
- Service : `GET /echogram.png?…&auto=1` (échelle de la vue, en-tête `X-Echo-Range`) ; jusqu'à 8 journaux ouverts
  à la fois (4 avant).

*English* — Echogram tab: **several logs and live sonars at once**, ticked in the "Logs" list (one box per channel);
their strips are stacked on **one time axis** (GNSS time; dated but unaligned log: log time, stated on its strip;
undated log: shown on its own), one time zoom, one cursor shown in every strip and still shared with the BathyView
chart (a chart cursor on an unticked log ticks it); one session at a time. **Depth**: automatic scale by default
(the strip ends at the longest range **in view**, recomputed by HydroBridge on every pan or zoom); Shift + wheel (or
two fingers spread vertically) zooms around the pointer, Shift + drag (or two fingers moved vertically) pans,
double-click or double-tap returns to the automatic scale; per-strip zoom. **Strips**: hidden (✕ or channel box),
moved (▲ ▼ or drag handle ⠿), height set by the handle under the strip (60 to 1000 px; double-click: initial
height); layout kept by the browser, "Default layout" button. Simulated data: "SIMULATION" on every strip and in the
cursor. New texts in English and Russian. Service: `GET /echogram.png?…&auto=1` (scale of the view, `X-Echo-Range`
header); up to 8 logs open at once (4 before).

### 2026-12-16 — bâbord XTF dans le sens de HydroSim (A-VALIDER Q63 a)

- Journal XTF d'essai refait (HydroSim écrit le bâbord du large vers le nadir) ; l'écart connu est retiré des essais :
  le bâbord est lu dans le même ordre que HydroSim, sans retournement.

### 2026-12-14 — recalage des journaux XTF et JSF à positions du capteur (A-VALIDER Q63 b)

- `hydrobridge sonar` : le recalage par la route prend la **position du navire** quand le journal la donne (XTF ; JSF
  sans le drapeau « position interpolée ») ; sinon la position du capteur est comparée à la piste portée au
  transducteur par le bras de levier (`--levier`, sinon l'écran du registre). Sans bras de levier : avertissement
  « positions du capteur : recalage décalé du bras de levier ; donner --levier ». `--levier` s'emploie aussi sans
  `--mosaique` ni `--sondes`. Recette : `options.sensor_positions`, `options.sensor_lever_arm_m`. Anglais, russe.
- Mesuré sur les journaux de HydroSim : XTF à 0,4 ms de l'heure vraie, JSF avec `--levier` à 1 ms (−1,12 s avant).

### 2026-12-14 — XTF et JSF de HydroSim (T19g, suite locale)

- Essais seulement, aucun changement du programme. Journaux XTF et JSF SIMULÉS écrits par HydroSim 0.9.6 (HS-2) avec
  les mêmes pings que le `.sl2` du set de T14d (`tools/make_t19g_data.py`) : essai `hydrobridge_sonar_mosaic` (mêmes
  pings que le `.sl2`, transducteur à 0,45 m, portée oblique de l'épave à −0,045 m, mosaïque à 0,60 m de celle de la
  navigation vraie) et lecture croisée champ par champ (`sonar_sllib`). Écarts trouvés, en attente de l'auteur
  (A-VALIDER **Q63**) : ordre du bord bâbord XTF ; recalage par la route décalé du bras de levier quand le journal
  donne la position du capteur ; même nom de recette pour deux journaux de même nom.

### 2026-12-12 — journaux XTF et EdgeTech JSF (T19g)

- `hydrobridge sonar` (recette, recalage par la route, `--mosaique`) accepte les journaux **XTF** (`.xtf`) et
  **EdgeTech JSF** (`.jsf`) de sonar latéral, lus par `libs/sonar` ; sondes et attributs de fond : non (pas de voie
  de profondeur dans ces fichiers). Messages nouveaux pour les journaux abîmés (anglais, russe). Aides de `sonar` et
  de `rejeu --sonar`, message « Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech
  JSF) » et documentation de la ligne de commande étendus à ces formats (A-VALIDER **Q61** a) ; page des écrans
  inchangée.
- Essai `hydrobridge_sonar_mosaic` : le journal simulé de T14d récrit en XTF et en JSF donne le même recalage et une
  mosaïque de mêmes dimensions, avec les mêmes pings placés, que le `.sl2`.

### 2026-12-12 — sonars au protocole Ping ouverts en direct (T19d)

- **Sondes du Ping 1D** : chaque ping donne une sonde (distance de l'appareil + immersion réglée dans « sounders »
  sous le nom de la connexion ; décalage et latence de même), flux « Sondeur <connexion> (Ping 1D, <transport>) »,
  voie 0, 115 kHz, avec les **attributs du fond** `bi`, `e1`, `e2` du ping (calcul de T14f sur le profil, valeurs
  brutes : pas de normalisation en direct ; `e2` inconnu quand le 2ᵉ écho est hors de la portée de l'appareil).
  Distance 0 (fond non trouvé) : ni sonde ni attribut. Recette « direct » **0.12** (bloc `ping` décrit).
- **Mosaïque en direct de l'Omniscan 450** : pings placés avec la navigation de HydroBridge (décalage réglé pour la
  connexion) et envoyés à BathyView comme la mosaïque en direct de T19b (produit `mosaic`, au plus un envoi par
  seconde, `final` à l'arrêt de l'enregistrement).
- **Échogramme en direct** dans l'onglet « Échogramme » : les sonars de l'enregistrement en cours en tête de la liste
  (« · en direct »), vue des 60 dernières secondes qui suit le dernier ping, curseur (heure GNSS, position du
  transducteur, profondeur), partagé avec la carte de BathyView ; 32 Mio de pings gardés par connexion. Anglais,
  russe. Page, textes et réglages provisoires : A-VALIDER **Q60**.
- Même chose en **rejeu servi** d'un brut qui a des connexions sonar : la recette redécoupe les trames du brut
  comme en direct (mêmes sondes, mêmes pings).
- Essais sur les données simulées du dépôt (`hydrobridge_open_sonar`) : sondes du Ping 1D à −0,03 m de la mesure de
  l'appareil (95 % à 0,32 m), position à 0,6 m du transducteur vrai (médiane, bruit du GNSS du set) ; épave retrouvée
  sur la mosaïque en direct à 0,44 m de la mosaïque à navigation vraie ; vrai direct de 20 s et rejeu de son brut
  identiques.

### 2026-12-12 — connexion sonar au protocole Ping : Ping 1D et Omniscan 450 SS (T19c)

- Nouveau `format` de connexion **`ping1d`** (Blue Robotics Ping 1D) et **`omniscan450`** (Cerulean Omniscan 450 SS),
  en série, UDP ou TCP : les trames du protocole Ping sont découpées (resynchronisation sur « BR », somme de contrôle
  vérifiée) et enregistrées **telles quelles** dans le brut MCAP (encodages `ping-1d`, `ping-omniscan450`), avec les
  octets hors trame : le brut garde tout le flux. Rien n'est envoyé à l'appareil ; un sonar n'est jamais renvoyé vers
  OpenCPN.
- État de la connexion (page, onglet « État ») : trames, sommes fausses, octets perdus, resynchronisations, messages
  inconnus, appareil (texte annoncé, données simulées), derniers pings (distance et confiance du Ping 1D ; portée et
  points par bord de l'Omniscan). Réglages : format proposé avec son transport habituel (UDP 9090, TCP 51200, ports du
  set de HydroSim). Textes et réglages : A-VALIDER **Q59** (appliqués comme prolongement direct de l'existant).
- `info` et `rejeu` relisent les canaux sonar du brut : mêmes trames, sommes fausses, octets perdus et pings qu'en
  direct (ligne « sonar … : … trames, … »). Sondes, échogramme et mosaïque en direct de ces sonars : T19d.
- Correction en passant : le `format` d'une connexion est maintenant réécrit dans `hydrobridge.json` pour un sonar
  (il ne l'était que pour les passerelles NMEA 2000).

### 2026-12-11 — journaux Humminbird et Garmin (T19f)

- **`hydrobridge sonar`** (avec `--mosaique`, `--sondes`, `--immersion`), l'onglet « Échogramme » et
  `rejeu --servir --sonar` acceptent les journaux **Humminbird** (on donne le `.DAT`, le dossier des `.SON` du même
  nom doit être à côté ; 9xx, Helix, Solix, Onix) et **Garmin `.RSD`** (sommes de contrôle vérifiées) ; une recette
  « sonar » par journal, comme avant. La taille et l'empreinte de la recette d'un journal Humminbird couvrent tous
  ses fichiers (un `.SON` changé ou déplacé est vu). Message « Journal sonar non reconnu (formats SL2, SL3,
  Humminbird, Garmin RSD) » ; aides, page des écrans, `ligne-de-commande.md`, `command-line.md` ; anglais, russe.
  Textes : A-VALIDER **Q58** (recommandations acceptées).
- `sonar` signale un journal incomplet : « remarque : … » (bord latéral absent, index différent, nombre de pings du
  `.DAT`) et « remarque : lecture arrêtée, … » quand la lecture s'est arrêtée avant la fin (anglais, russe).
- Essais sur des journaux **simulés** de HydroSim (set aux cibles de T14d) : recalage à 3 ms près de l'heure vraie,
  transducteur à 0,4–0,6 m (moyenne quadratique), mosaïque d'un passage à 0,6 m de celle de la navigation vraie.

### 2026-12-11 — mosaïque du sonar latéral en direct sur relecture d'un journal (T19b)

- **`rejeu --servir --sonar <journal>`** : le journal d'écran (`.sl2`, `.sl3`) est relu ping par ping au rythme du
  rejeu servi (`--vitesse` pour aller plus vite), chaque ping à son heure GNSS recalée et placé avec la navigation de
  HydroBridge ; BathyView voit la mosaïque se construire (tuiles changées au plus une fois par seconde, lots de 64,
  contraste figé sur les 300 premiers pings), puis la mosaïque de `sonar --mosaique`, si elle existe, la remplace.
  Choix d'interface : A-VALIDER **Q57** (option appliquée en attendant, rien d'autre de visible).
- Délai ping → BathyView 3,2 s en moyenne à 5 pings/s ; 5,9 tuiles/s (141 Kio/s) ; contrat C2 v0.21. Messages en
  anglais et en russe. Essai `hydrobridge_sonar_live`.

### 2026-12-11 — V3 : plan (T19) et mosaïque au fil des pings (T19a)

- Plan et découpage de la V3 (`docs/hydrobridge/taches/T19-v3.md`) ; questions à l'auteur A-VALIDER Q56.
- `libs/sonar` calcule la mosaïque du sonar latéral au fil des pings (T19a) ; rien de visible dans HydroBridge
  avant T19b (mosaïque en direct dans le service).

### 2026-12-10 — curseur partagé entre l'échogramme et la carte de BathyView (T16)

- **Curseur de l'échogramme sur la carte** : un clic dans l'onglet « Échogramme » pousse le curseur (heure GNSS
  recalée, position, profondeur, journal, ping) à BathyView et aux autres pages (message `cursor` du contrat C2
  v0.20, abonnement « cursor ») ; dernier curseur envoyé à un client qui se connecte.
- **Ping le plus proche d'un point de la carte** (`cursor_at`, demandé par BathyView) : cherché dans tous les
  journaux relus de la session, sur la route de chaque journal (position de chaque ping par la même fonction que le
  curseur : navigation de HydroBridge, bras de levier de la recette) ; la page suit (journal choisi, vue centrée
  sur le ping) si l'onglet est ouvert, sinon à sa prochaine ouverture. Ligne « Carte » (distance au point choisi)
  et bouton **« Retirer le curseur »** (`cursor_clear`) dans l'encadré du curseur. Lecture libre, comme
  l'échogramme.
- Mesure (PC, boucle locale, journal HydroSim de 615 pings) : clic dans la page → curseur reçu par la carte 1,0 ms ;
  demande de la carte → réponse 0,8 à 1,3 ms, route d'un journal calculée en 0,1 ms.
- Messages et page en anglais et en russe ; `interface-commande.md`, contrat C2 v0.20. Choix visibles : A-VALIDER
  **Q53** (recommandations appliquées en attendant). Essai `hydrobridge_echogram` complété.

### 2026-12-10 — échogramme en relecture, écrans du registre, `--immersion` (T14g)

- **Onglet « Échogramme »** de la page web : journaux `.sl2` / `.sl3` relus par `sonar` (session, journal), une
  bande par voie présente (primaire, secondaire, DownScan, latéral bâbord en haut / tribord en bas), temps de
  gauche à droite, fond de l'écran et fond lu sur l'image en traits fins ; palettes ambre et grise, rouge en mode
  nuit ; barre de temps du journal entier, glisser, molette ou pincement, flèches ; clic = curseur (heure GNSS
  recalée, position par la navigation de HydroBridge, profondeur, fréquence, portée). Images PNG indexées rendues
  par le service (`GET /echogram.png`, cache de 32 Mio), commandes `sonar_logs`, `sonar_log`, `sonar_cursor`
  (lecture libre).
- **Écrans du registre** (`displays` de `hydrobridge.json`, section « Écrans » des réglages) : nom, sondeur lié,
  bras de levier et immersion du transducteur ; `sonar` les prend avant le sondeur du registre (`--levier` et
  `--immersion` d'abord) ; options **`--immersion <m>`** (`--draft`, avec `--sondes`), **`--ecran <nom>`**
  (`--display`) et `--config` ; recette « sonar » 0.4 (`log.path`, `display`, source de l'immersion).
- `App::stop` ferme les journaux ouverts par l'échogramme.
- Messages et page en anglais et en russe ; aide ; `ligne-de-commande.md`, `command-line.md`,
  `interface-commande.md`. Choix visibles : A-VALIDER **Q52** (recommandations appliquées en attendant).
- Mesure (PC) : écran de 1600 × 300 pixels rendu en 9 ms (journal de 3 min 25) ou 2 ms (10 s), PNG en 4 à 7 ms,
  15 à 145 Ko. Nouvel essai `hydrobridge_echogram`.

### 2026-12-09 — sondes des journaux d'écran avec les attributs de fond (T14f)

- **`sonar --sondes`** (`--soundings`) : sondes des voies primaire et DownScan du journal (profondeur de l'écran),
  placées avec la navigation de HydroBridge à l'heure recalée (bras de levier et immersion du sondeur du registre
  qui a servi au recalage, ou `--levier` ; pilonnement et assiette comme la recette « direct » ; repli : position
  du journal, avec avertissement ; immersion inconnue : sondes douteuses), avec les **attributs de fond** `bi`,
  `e1`, `e2` de `libs/sonar` (normalisés selon la profondeur quand la pente est significative), écrites dans
  `<journal>[_SIMULATION].sondes.hbj` (colonnes `bi`, `e1`, `e2`, `chan`, `f_khz`) ; recette « sonar » 0.3 (objet
  `soundings` : fichier, empreinte, navigation, bras de levier, immersion, méthode, fenêtres, pente par voie) ; une
  recette reprise garde la mosaïque ou les sondes déjà calculées. Refus sans `--remplacer` si le journal de sondes
  existe ; un journal remplacé prend de nouveaux identifiants de flux.
- **Servies à BathyView** (contrat C2 v0.19) : flux en plus de ceux de la session (`status.streams` avec voie et
  fréquence, `fetch`, `resume`, poussés aux abonnés de « soundings ») par le service (dossier `sonar` relu toutes
  les 5 s) et par `rejeu --servir` (une fois la session rejouée).
- Messages en anglais et en russe ; aide ; `ligne-de-commande.md` et `command-line.md`. Forme de la commande, noms
  et textes : A-VALIDER **Q51** (recommandations appliquées en attendant).
- Mesure sur le set de nature du fond de HydroSim (essai `hydrobridge_sonar_soundings`) : corrélation avec la
  dureté vraie 0,94 (`bi`) et 0,95 (`e1`) sur la voie primaire, 0,78 (`bi`) sur la DownScan ; sondes à 0,95 m de
  l'empreinte vraie en médiane. Nouvel outil `tools/make_t14f_data.py`.

### 2026-12-09 — mosaïque du sonar latéral envoyée à BathyView en tuiles (T14e)

- **Messages `tiles`** (contrat C2 v0.18) : les mosaïques calculées par `sonar --mosaique` pour la session sont
  annoncées dans `status.products` (identifiant stable par journal, nature « mosaic », simulé, emprise, grille,
  étirement, niveau, version `rev`) et envoyées en tuiles Web Mercator du niveau natif (découpage de `libs/geo`,
  256 × 256 niveaux compressés zlib, au plus 64 par message, binaires joints) aux clients abonnés à `tiles` ; le
  dernier lot porte `final`. `fetch` d'une emprise (puis `fetch_end`) et `resume.tiles` servis. Un message et ses
  binaires partent d'un seul envoi.
- **`rejeu --servir`** : mosaïques de la session servies une fois les sondes rejouées, avant la fin de session,
  marquées `replay` ; nombre de tuiles et octets envoyés affichés. **Service** : mosaïques de la dernière session
  servies dès qu'elles sont écrites (dossier `sonar` relu toutes les 5 s ; GeoTIFF contrôlé par l'empreinte de sa
  recette, relu seulement s'il change). Aucune option nouvelle. Moment de l'envoi, forme et nom de la source dans
  BathyView : A-VALIDER **Q50** (recommandations appliquées en attendant).
- Messages en anglais et en russe ; aide de `rejeu` ; `ligne-de-commande.md` et `command-line.md`.
- Mesure (mosaïque du set T14d, 126 tuiles) : 3,56 Mio compressés pour 7,88 Mio bruts, découpage et compression
  0,4 s sur PC, envoi en boucle locale 0,06 s. Nouvel essai `hydrobridge_sonar_tiles`.

### 2026-12-09 — macOS : exécutable contrôlé, archive d'essai (T15)

- **Archive d'essai** : `cmake --build build --target hb-package` écrit
  `dist/HydroBridge-<version>_<système>-<architecture>.tar.gz` (`.zip` sous Windows) : exécutable tel que compilé
  (page web et traductions incluses, signature ad hoc de macOS gardée), `LICENSE.txt`, `SOURCE.txt` (adresse des
  sources et commit), licences du code tiers (MCAP C++, CivetWeb, miniz). Pour un essai à la main ; rien n'est
  publié.
- **Essai `hydrobridge_macos`** (macOS) : architectures demandées présentes (arm64 et x86_64 pour la CI), macOS
  minimum, dépendances du système seulement (ni Homebrew, ni `/usr/local`, ni chemin de la machine de
  compilation), signature ad hoc valide (sans elle, un exécutable arm64 est tué au lancement sur Apple Silicon),
  lancement de `hydrobridge --version`. L'exécutable universel est désormais signé ad hoc en entier après
  l'édition de liens (seule la partie arm64 l'était : `codesign --verify` le refusait). Comportement inchangé.

### 2026-12-07 — `sonar --mosaique` : mosaïque du sonar latéral avec la navigation de HydroBridge (T14d)

- **`hydrobridge sonar <session> <journal>… --mosaique`** : place chaque ping de la voie latérale du journal avec
  la navigation de la session à l'heure recalée (position, **cap compas**, **roulis et tangage**, **bras de
  levier** du transducteur de l'écran) et écrit un **GeoTIFF** 8 bits en degrés WGS84
  `<session>/sonar/<journal>[_SIMULATION].mosaique.tif`, que BathyView importe comme toute imagerie (contrat C2
  § 4 bis point 4). Le recalage est repris de la recette « sonar » du journal, sinon fait au passage. Bras de
  levier : `--levier "avant;tribord;bas"` (`--lever-arm`), sinon celui du sondeur du registre qui a servi au
  recalage, sinon nul avec un avertissement ; pas : automatique ou `--pixel <m>`. Recalage impossible :
  navigation du journal, avec un avertissement (A-VALIDER Q46 g). Une mosaïque existante n'est remplacée qu'avec
  `--remplacer`. Le journal et le brut ne sont jamais modifiés. Forme de la commande, bras de levier, pas et noms :
  A-VALIDER **Q48** (recommandations appliquées en attendant).
- Recette « sonar » **0.2** : objet `mosaic` (fichier, empreinte SHA-256, navigation, bras de levier et sa source,
  pas, pings placés, emprise) ; le reste inchangé.
- Sur le set aux cibles de HydroSim (données simulées) : cibles à 0,7 m en moyenne de leur place sur une mosaïque
  faite avec la navigation vraie, contre 3,9 m avec la navigation du journal (positions de l'écran arrondies au
  mètre et en retard) ; l'écart d'environ 7 m entre deux passages de sens opposés disparaît (moins de 0,5 m).
- Textes nouveaux traduits en anglais et en russe.

### 2026-12-07 — Commande `sonar` : heure des journaux d'écran recalée sur la navigation (T14c)

- **`hydrobridge sonar <session> <journal .sl2 | .sl3>…`** : mesure de combien la montre de l'écran s'écarte de
  l'heure GNSS de la session (décalage et dérive), par les profondeurs (l'écran qui envoie sa profondeur sur le
  NMEA), sinon par la route (positions du journal), sinon l'heure du journal ; à défaut, navigation du journal
  avec un avertissement (A-VALIDER Q46 a et g). Affiche la méthode, le décalage, la dérive, la qualité (± s à
  95 %), chaque essai et les avertissements ; écrit une recette « sonar » `<session>/sonar/<journal>.sonar.json`
  (`_SIMULATION` pour une session simulée). Le journal et le brut ne sont jamais modifiés.
- `--decalage <s>` (`--offset`) : décalage connu imposé ; `--sortie`, `--remplacer` comme `rejeu`.
- Recette « direct » : piste de navigation tirée du brut (position, cap, assiette, pilonnement, heure GNSS,
  qualité), pour la commande `sonar` ; sondes et rejeu inchangés.
- Messages de `libs/sonar` traduits (anglais, russe).
- Sur HydroSim : heure vraie des pings retrouvée à 0,03 s au pire par les profondeurs, 0,003 s par la route.

### 2026-12-07 — Mode nuit, langue par appareil et russe, jeton Signal K (A-VALIDER Q45)

- **Mode nuit** de la page : bouton « Nuit » dans la barre du haut, rouge sur noir pour garder la vision de nuit,
  retenu par chaque appareil.
- **Langue par appareil** : chaque navigateur affiche la page, l'état, le journal et les messages d'erreur dans sa
  langue (choix dans la barre du haut, retenu ; sinon langue du navigateur) ; la console garde la langue du service.
- **Russe** : troisième langue de la page et du service (traduction à faire relire par un russophone).
- **Serveur Signal K protégé** : bouton « Demander l'accès » dans l'éditeur de la connexion ; l'administrateur du
  serveur approuve la demande « HydroBridge », HydroBridge garde le jeton dans `hydrobridge.json` et reprend la
  lecture sans changer de session. Le jeton n'est jamais montré par la page ni écrit dans le brut.
- Serveur Signal K qui accepte la connexion sans rien envoyer (signalk-server sans lecture anonyme) : « accès
  refusé » au bout de 3 s, et non plus « silence ».
- Source déjà perdue : le motif affiché suit la dernière cause (jeton refusé après une coupure : « accès refusé »).
- Détail d'un refus Signal K réécrit sans parenthèses imbriquées : ce qu'il faut faire, puis la cause technique.
- Détails techniques traduits eux aussi dans la langue de chaque appareil (anglais, russe) : cause d'une connexion
  perdue, erreurs d'enregistrement, demande d'accès Signal K, erreurs courantes du système.

### 2026-12-07 — Recette « direct » 0.11 : arrêts d'un serveur Signal K redatés

- Un serveur Signal K qui retient ses messages puis les livre d'un coup (signalk-server : 0,3 à 0,65 s toutes les
  minutes) ne déplace plus les sondes : les valeurs de la rafale sont replacées à la cadence de leur source
  (A-VALIDER Q44 a). Essai T12 : les sondes voisines des arrêts passent les seuils ordinaires (au plus 0,60 m en
  RTK fixe, contre 1,02 m avant). Sources irrégulières : profondeurs de la rafale marquées douteuses.
- `rejeu` : ligne « serveur Signal K : arrêts, valeurs redatées, profondeurs douteuses ».
- Page, carte *Direct* : avertissement « Pilonnement : aucun — le serveur Signal K ne le transmet pas… » quand une
  connexion Signal K est active sans source de pilonnement depuis 30 s (A-VALIDER Q44 b).
- Contrat C2 v0.17 (aucun changement de format).

### 2026-12-06 — Direct : messages livrés à la recette dans l'ordre du brut

- Correction : avec plusieurs connexions, la recette du direct pouvait recevoir un message avant un plus ancien
  d'une autre connexion, et écarter alors une mesure que le rejeu gardait (rejeu différent du direct, rarement,
  sur une machine chargée). L'écriture au brut et la livraison à la recette se font désormais d'un seul tenant.
- Essai T12 : les arrêts du flux de 0,3 à 0,65 s toutes les 60 s viennent de signalk-server, pas de HydroSim
  (`tools/hydrosim_retard.py`).
- Essai : lecture d'un serveur Signal K et de la dorsale NMEA 2000 en même temps (capture T12) : sources du
  serveur ignorées, pas de doublon, pilonnement pris sur la dorsale, rejeu identique au direct (A-VALIDER Q44).

### 2026-12-06 — T13 : SocketCAN, NMEA 2000 lu sur un bus CAN de Linux (A-VALIDER Q43)

- **Connexion « SocketCAN (Linux) »** (`"kind": "socketcan"`, `interface` : `can0` par défaut) : lecture d'un bus
  NMEA 2000 branché sur l'ordinateur (carte CAN de Raspberry Pi, adaptateur USB), sans passerelle ; rien n'est
  jamais émis sur le bus ; jamais renvoyée vers OpenCPN. Trames enregistrées au brut (canal `n2k-socketcan`, format
  C1 inchangé), relues par `rejeu` sur toute machine. Sondeurs, appareils vus et sources ignorées comme pour une
  passerelle NMEA 2000 (`can/35`) ; même recette « direct » 0.10.
- Interface absente ou arrêtée : motif « port absent » et la commande qui la monte. Sous Windows et macOS : type non
  proposé par la page ; un fichier qui en contient une est accepté, la connexion reste « perdue » (« SocketCAN
  n'existe que sous Linux »).
- Essais sur bus virtuel `vcan` (CI Linux) ; essai sur une vraie carte à faire.
- Page : la ligne « Non renvoyées » de la carte du renvoi nomme aussi le serveur Signal K et le bus CAN (elle
  disait « NMEA 2000 » pour une connexion Signal K).

### 2026-12-06 — Connexion TCP ou Signal K refusée : message clair (A-VALIDER Q42)

- Serveur arrêté ou mauvais port : motif « connexion refusée », détail « aucun serveur n'écoute sur ce port :
  serveur arrêté ou mauvais port » (au lieu de « hôte injoignable (pas de réponse) » sous Windows). Délai de
  connexion porté de 1,5 à 3 s : Windows met environ 2 s à refuser une connexion locale.

### 2026-12-05 — T12 : lecture d'un serveur Signal K, sources ignorées, recette « direct » 0.10 (A-VALIDER Q42)

- **Connexion « Signal K »** (`"kind": "signalk"`, hôte, port 3000) : HydroBridge est client WebSocket du serveur
  (`/signalk/v1/stream?subscribe=none`, abonnement « instant » aux 14 chemins lus), reconnexion toutes les
  `retry_s` ; lecture anonyme, un refus est dit clairement (« Allow Readonly Access » du serveur). Messages
  enregistrés tels que reçus dans le brut (canal `signalk-delta`, format C1 inchangé), relus par `rejeu` ; jamais
  renvoyés vers OpenCPN.
- Chaque `$source` est un appareil : sondeur `<connexion>/<$source>` ; l'état de la connexion donne le serveur, les
  sources vues et leurs chemins ; celui d'une connexion NMEA 0183, ses émetteurs et leurs phrases.
- **Sources ignorées** (réglage `ignore` de chaque connexion ; case « Ignorer » par source vue sur la page) :
  émetteur NMEA 0183, adresse NMEA 2000, `$source` Signal K ; gardées dans le brut, hors de la recette.
- **Recette « direct » 0.10** (contrat C2 v0.16 ; identifiant `direct-0.10-<empreinte>`) : instant = réception −
  latence ; cache du serveur (1 s après le hello) écarté ; qualité GNSS reçue après sa position (0,3 s) appliquée à
  celle-ci ; profondeur sous le transducteur seulement (DPT préférée à DBT) ; pilonnement positif vers le haut.
  Sans Signal K ni source ignorée : mêmes sondes qu'en 0.9.
- Essai T12 avec un vrai signalk-server 2.38.0 alimenté par HydroSim : sondes égales au calcul indépendant
  (`tools/t12_expected.py`), rejeu = direct, vérité conforme hors des arrêts du flux (0,3 à 0,65 s toutes les 60 s,
  mesurés pendant l'essai).

### 2026-12-04 — Recette « direct » 0.9 : incertitude verticale `tvu` (A-VALIDER Q41)

- **Recette « direct » 0.9** (contrat C2 v0.15 ; identifiant `direct-0.9-<empreinte>`) : `tvu` (m, 95 %) de chaque
  sonde dont l'immersion est connue = 1,96 × √(a² + (b × profondeur)² + immersion² + pilonnement²) ; pilonnement
  0,05 m s'il est appliqué, forfait 0,25 m sinon ; + bras de levier horizontal × sin 5° quand l'assiette n'est pas
  appliquée. Mêmes positions, profondeurs, états et `thu` qu'en 0.8. `tvu` remplit la colonne du message
  `soundings`, le bit 0 du `.hbj` et la colonne `tvu_m` de l'export CSV.
- **Réglages** `tvu` (`a_m` 0,10, `b` 0,005, `draft_m` 0,05, `heave_m` 0,05, `heave_missing_m` 0,25) et
  `sounders[].tvu` (facultatif) dans `hydrobridge.json` seulement ; enregistrés dans le brut, relus par `rejeu`.
- Essai HydroSim T11 : `tvu` égale au calcul indépendant (`tools/tvu_rules.py`) ; au plus 3,3 % des sondes au-delà
  de `tvu` avec le pilonnement, 1,1 % sans (contrôlé : au plus 5 % pour chaque sondeur).

### 2026-12-04 — Recette « direct » 0.8 et colonne `thu_m` du CSV (A-VALIDER Q40)

- **Recette « direct » 0.8** (contrat C2 v0.14 ; identifiant `direct-0.8-<empreinte>`) : précision du RTK fixe
  0,10 m (au lieu de 0,05) et `thu` + vitesse × 0,02 s (erreur de l'instant de la sonde ; vitesse entre les deux
  positions qui encadrent la sonde, vitesse fond de la position, ou vitesse de l'estime). Mêmes positions et états.
  Essai HydroSim T11 : au plus 1 % des sondes au-delà de `thu` dans chaque période (34 % en RTK fixe en 0.7) ; le
  critère des 5 % est désormais contrôlé pour toutes les périodes.
- **Export CSV** : colonne `thu_m` en dernière position ; les numéros des autres colonnes (import dans BathyView)
  ne changent pas.

### 2026-12-04 — T11b : recette « direct » 0.7, incertitude horizontale `thu`, état GNSS

- **Recette « direct » 0.7** (contrat C2 v0.13, A-VALIDER Q39 e ; identifiant `direct-0.7-<empreinte>`) : `thu` de
  chaque sonde (m, 95 %, S-44) — précision du fix (autonome 5 m, DGNSS 2 m, précis 1 m × HDOP au-delà de 1, RTK fixe
  0,05 m, flottant 0,5 m), + `k` × distance parcourue depuis le début de l'estime (récepteur ou HydroBridge), + bras
  de levier × 1° d'erreur de cap (tout le bras sans cap). Mêmes positions et états qu'en 0.6. Description JSON :
  objet `thu`.
- `thu` dans le `.hbj` (enregistrements de 56 octets, bit 7 du masque) et dans la colonne `thu` des messages
  `soundings` (direct et `fetch`).
- **État** `live.gnss` (interface de commande) : récepteur suivi, modèle, message, fix, satellites, HDOP, récepteurs
  vus, estime en cours (récepteur ou HydroBridge, depuis, route et vitesse), positions écartées, changements.
- **Page** (carte *Direct*, A-VALIDER Q39 f) : ligne GNSS sous « Horloge », en couleur d'alerte pendant une
  estime ; « Positions écartées : … » s'il y en a.
- **`info` et `rejeu`** : qualité GNSS — temps par code `fix`, périodes d'estime (récepteur, HydroBridge),
  positions écartées, changements de récepteur (`info` rejoue le brut avec la recette de la session, sans journal ;
  `info --json` : objet `gnss`).
- **Essais** : `thu` calculée indépendamment (`tools/gnss_rules.py`, tous les calculs attendus T04 à T11) et
  comparée au C++ ; résumé GNSS comparé au calcul indépendant ; erreur au-delà de `thu` ≤ 5 % contrôlée pour le RTK
  flottant, le Garmin et l'estime du récepteur (RTK fixe 34 % et estime de HydroBridge 7 % : A-VALIDER Q40) ;
  rejeu = direct `thu` comprise ; T04 à T11 inchangés en position et état.
- **Correction** : `rejeu --servir` comptait parfois quelques phrases renvoyées de moins sur une machine chargée
  (bilan écrit avant l'envoi des dernières phrases en file) ; il attend désormais la fin de la file.

### 2026-12-04 — T11a : recette « direct » 0.6, qualité GNSS et estime

- **Recette « direct » 0.6** (contrat C2 v0.12 § 2 bis et § 3 bis, A-VALIDER Q39 a à d ; identifiant
  `direct-0.6-<empreinte>`) :
  - **estime de HydroBridge** quand le GNSS se tait, perd son fix ou est figé et qu'aucun autre récepteur n'a de
    position : dernière position valide (de moins de 3 s au début de la coupure) prolongée par la route et la
    vitesse fond, sinon par le cap et la vitesse surface (`VHW`, PGN 128259, nouvellement lus) ; causale (rejeu =
    direct) ; sondes marquées estime, code `fix` 6, « douteuses » puis « rejetées » après `dr_max_s` ;
    `status.gnss.dr_since` posé ;
  - **choix du récepteur** : meilleur fix (RTK fixe > flottant > précis > DGNSS > autonome) ; changement quand un
    autre est meilleur depuis 5 s, ou tout de suite quand le suivi passe à l'estime, perd son fix, se fige ou se tait ;
    changements notés ;
  - **contrôles** : saut (plus de max(10 m, 3 × précision du fix) de la position attendue) écarté et compté, nouvelle
    trace après 3 positions concordantes ; position figée (3 fois la même alors que la vitesse dépasse 0,5 m/s)
    traitée comme muette ; HDOP > 5 ou moins de 4 satellites ⇒ sonde au moins douteuse.
- **Réglages** : section `gnss` de `hydrobridge.json` (`dr_max_s` 10 s, `k` 0,05 ; fichier seulement), enregistrée
  dans le brut, relue par `rejeu`.
- Une coupure du GNSS de quelques secondes ne perd plus de sondes ; les sondes d'après la dernière position d'une
  session passent à l'estime. Autres sondes des essais T04 à T10b inchangées.
- **Essais** : set HydroSim `set_t11.json` (second récepteur Garmin GPS 19x en NMEA 0183, RTK flottant, coupures,
  estimes, perte du fix, position figée, saut de 50 m) ; calcul indépendant `tools/t11_expected.py` (C++ identique
  sur les trois passerelles, compteurs et changements de récepteur compris) ; comparaison à la vérité par période ;
  `test_gnss` (phrases fabriquées : estime, choix, saut et nouvelle trace, position figée, géométrie faible, cap et
  vitesse surface, réglages) ; rejeu = direct de la capture T11.

### 2026-12-03 — T10b-2 : horloge et latences sur la page web

- **Carte *Direct*** (A-VALIDER Q37 a, b, e), sous la ligne Cap / Assiette / Pilonnement : « Horloge : GNSS (n2k,
  PGN 126992) — ordinateur +2,1 s — saut de −2,0 s à 10:03:20 » (écart de l'ordinateur écrit au-delà de 2 s ;
  sauts de l'horloge GNSS à l'heure locale du navigateur) ou « Horloge : ordinateur (aucune heure GNSS reçue) » en
  couleur d'alerte ; « Latences : Sondeur 35 0,20 s · nmea/SD 0,20 s · n2k (navigation) 0,05 s » (absente si
  aucune, comme `info`) ; une ligne par écart mesuré entre deux chemins (« Sondeur 35 (N2K) en avance de 0,15 s sur
  nmea/SD »). Sondeur NMEA 2000 nommé « Sondeur <adresse> », sondeur NMEA 0183 par sa clé.
- **Réglages** : colonne « Latence (s) » du tableau des sondeurs (Q37 b), champ « Latence (s) » de l'éditeur de
  connexion (Q37 c) ; 0 par défaut.
- 10 textes ajoutés à `LangEn.inc` (essai `hydrobridge_lang`).
- **Essai `rejeu --servir`** (instable sur macOS) : contrôle exact des phrases renvoyées par HydroBridge (phrases
  à somme juste de la capture), tampon de réception de la socket d'essai agrandi, réception contrôlée à 90 % près.

### 2026-12-03 — T10b-1 : recette « direct » 0.5, écart entre deux chemins, `rejeu --latence`, état

- **Recette « direct » 0.5** (contrat C2 v0.11 § 3 bis, A-VALIDER Q38 a) : cap, assiette et pilonnement interpolés
  entre deux mesures espacées d'au plus 1,5 × l'intervalle habituel de leur source (médiane des intervalles des 10 s
  qui finissent à la mesure d'avant la sonde), au moins 1 s, au plus 3 s ; la sonde attend la mesure suivante au plus
  autant. Une source à 10 Hz garde 1 s (sondes de T08, T09 et T10 identiques à la 0.4) ; l'assiette du HS75 à 1 Hz
  (PGN 127257) n'est plus perdue une fois sur deux. Identifiant `direct-0.5-<empreinte>` ; description JSON :
  `attitude_gap` remplace `attitude_max_gap_s`.
- **Écart entre deux chemins** d'un même transducteur (consigne T10 point 4, A-VALIDER Q37 b ; `process/PathOffset`) :
  pour chaque paire de sondeurs, toutes les 10 s, décalage des deux séries de profondeurs reçues sur les 120
  dernières secondes (aberrantes retirées, lissage gaussien commun, plus petit écart quadratique dans ±2 s), gardé
  s'il est sûr ; information seulement, jamais appliqué.
- **`rejeu --latence <clé>=<s>`** (A-VALIDER Q38 b) : latence d'un sondeur (`n2k/35`, `nmea/SD`) ou d'une connexion
  (`n2k`) remplacée pour ce rejeu seulement (0 à 5 s, répétable) ; le journal rejoué la porte dans sa recette,
  `info` montre toujours celle du brut. `rejeu` affiche aussi l'écart mesuré entre deux chemins. 11 textes ajoutés à
  `LangEn.inc`.
- **État WebSocket** (`interface-commande.md`) : `live.clock` (référence `gnss` / `system`, source, dernier repère,
  écart PC − GNSS, âge du dernier repère, repères, sauts, sondes à l'heure de l'ordinateur), `live.latency_s`
  (latences appliquées), `live.path_offsets` (écarts entre chemins). Page web : T10b-2.
- **Essais** (HydroSim v0.9.2 rejoué, données simulées, HydroSim non modifié) : set `set_t10b.json` (assiette à 1 Hz,
  DST810 à 0,05 s en NMEA 2000 et 0,2 s en NMEA 0183), capture et vérité ; `tools/t10_expected.py --cas t10b`
  (règle 0.5 et écart entre chemins calculés indépendamment) ; `hydrobridge_recette_t10b_*`,
  `hydrobridge_t10b_compteurs_*` (écart entre chemins C++ = Python à 2 ms près ; mesuré à 12 µs près),
  `hydrobridge_t10b_attendu`, `hydrobridge_verite_t10b` (travers 0,150 → 0,038 m ; écart entre chemins 0,18 s pour
  0,15 s vrai) ; T10 : écart mesuré 0,011 s pour des latences égales ; `hydrobridge_clock` (écart d'interpolation à
  1 Hz, 10 Hz, 0,4 Hz, 0,25 Hz ; écart entre chemins sur signal synthétique et par la recette),
  `hydrobridge_cli` (`--latence` : sondes N2K 0,15 s plus tard, recette du journal, refus), `hydrobridge_app`
  (horloge, latences, écarts dans l'état).

### 2026-12-03 — T10a : modèle d'horloge et latences (recette « direct » 0.4)

- **Recette « direct » 0.4** (contrat C2 v0.10 § 3 bis, A-VALIDER Q37 a à d) : chaque mesure est placée à l'instant
  où elle a été faite. Positions `GGA`, `RMC`, 129029 et attitude `$PASHR` à l'heure écrite par l'appareil, ramenée
  par un **modèle d'horloge** (`process/Clock`) ajusté sur les repères GNSS (`ZDA`, `RMC`, PGN 126992, 129029 :
  enveloppe basse sur 30 s, causal, saut de l'horloge GNSS confirmé par 3 repères et noté, source remplacée si elle
  se tait) ; 129025 au retard de son 129029 ; sondes (`DPT`, `DBT`, 128267) à réception − latence du sondeur ; cap,
  assiette, pilonnement sans heure à réception − latence de la connexion. **Sondes datées à l'heure GNSS** ; sans
  heure GNSS datée : heure de l'ordinateur (comptée). Même modèle en direct et en rejeu (rejeu = direct).
  Identifiant `direct-0.4-<empreinte>` ; description JSON : `time` `measurement`, `clock`, `latency_s`.
- **Réglages** (`hydrobridge.json`, enregistrés dans le brut) : `sounders[].latency_s` et `connections[].latency_s`
  (0 par défaut, 0 à 5 s ; sur une connexion NMEA 2000, pour tous ses appareils sauf les sondeurs ; aussi pour les
  repères d'horloge de la connexion). Page web : T10b.
- **`info`** : ligne « horloge : GNSS (n2k, PGN126992) — ordinateur +2.10 s — saut de -2.00 s à … » (repères de
  `/hb/clock` passés dans le même modèle) ou « ordinateur (aucune heure GNSS reçue) », ligne « latences » ; `--json` :
  `clock`, `latency_s`. **`rejeu`** : mêmes lignes, sondes datées à l'heure de l'ordinateur, mesures datées par
  leur réception, mesures écartées. 10 textes ajoutés à `LangEn.inc`.
- **Brut** : repères `/hb/clock` des passerelles NMEA 2000 avec l'adresse source (`address`, ajout compatible).
- **Corrigé** : une route fond servait au cap d'une sonde selon qu'elle était reçue avant ou après la résolution
  de la sonde (le direct et le rejeu pouvaient différer) ; elle ne sert plus que si elle est reçue au plus tard
  avec la position qui suit la sonde.
- **Essais** (HydroSim v0.9.2 rejoué, données simulées) : set `set_t10.json` (gigue de latence, horloge du GNSS
  décalée, dérivante, saut de −2 s, GNSS coupé 6 s), capture et vérité ; calcul indépendant `tools/t10_expected.py`
  ; `hydrobridge_recette_t10_yd`, `_ascii`, `_ngt1` (horloge du PC +2,1 s et 30 ppm : sondes identiques au calcul
  indépendant), `hydrobridge_t10_compteurs_*`, `hydrobridge_t10_attendu`, `hydrobridge_verite_t10` (le long de la
  route 0,46 → 0,08 m, heure 2,9 → 0,02 s), `hydrobridge_clock` (modèle, recette sur phrases fabriquées, réglages),
  `hydrobridge_cli` (session T10 au rythme réel avec horloge du PC décalée : sondes à l'heure GNSS, rejeu = direct,
  `info`). T08 et T09 rejoués à l'heure de l'ordinateur sans latence : sondes de la 0.3.

### 2026-12-03 — T09b : NMEA 2000 sur la page web et dans l'état

- **Page web** (A-VALIDER Q36) : choix *Format* dans l'éditeur de connexion (NMEA 0183 par défaut, Yacht Devices
  RAW, Actisense ASCII, Actisense NGT-1 ; transport habituel proposé : UDP 1457, TCP 60002, série 115 200) ;
  variante de `$PASHR` masquée pour une connexion NMEA 2000 ; format rappelé dans la liste des connexions ;
  sondeurs NMEA 2000 par `<connexion>/<adresse>` (ex. `n2k/35`, texte d'aide). Carte *Sources* : pour une
  connexion NMEA 2000, messages, fast-packets incomplets, illisibles et appareils vus (adresse, modèle du PGN
  126996, « simulé », PGN reçus) ; alerte « appareil … passé de 35 à 36 : réglages à reporter » quand un sondeur
  est réglé à l'ancienne adresse. Ligne *Cap / Assiette / Pilonnement* avec le modèle : « PGN 127250 (n2k, HS75,
  10 Hz) ». *Renvoi vers OpenCPN* : connexions NMEA 2000 montrées « jamais renvoyée », sans choix de phrases.
  16 textes ajoutés à `LangEn.inc`.
- **État** (`interface-commande.md`) : `sources[].format`, `forwarded`, `n2k` (`messages`, `incomplete`,
  `unreadable`, `devices` : `address`, `model`, `simulated`, `moved_from`, `pgns`) ; `nav.*.address`. Ajouts
  compatibles ; contrat C2 inchangé.
- **Réglages refusés** : adresse de sondeur NMEA 2000 hors de 0 à 251 ; choix de phrases du renvoi pour une
  connexion NMEA 2000.
- **Appareil déplacé** : un même NAME (PGN 60928) reçu à une autre adresse est noté (`moved_from`, modèle repris).
- **Essais** : `hydrobridge_app` (capture T09 YD RAW rejouée vers le service : compteurs, appareils, sources
  « PGN 127250 / 127257 / 127252 », adresse changée, connexion non renvoyée ; réglages N2K acceptés et refusés).

### 2026-12-03 — T09a : NMEA 2000 par passerelle (recette « direct » 0.3)

- **Connexions** : réglage `connections[].format` dans `hydrobridge.json` (`nmea0183` par défaut, `yd_raw`,
  `actisense_n2k_ascii`, `actisense_ngt1` ; A-VALIDER Q36 a, b) ; découpage en lignes ou en trames BST
  (`io/N2kFramer`) ; brut : une unité du transport par message, encodages `n2k-ydraw`, `n2k-actisense-ascii`,
  `n2k-actisense-ngt1` ; compteurs (messages, fast-packets incomplets, illisibles) et appareils vus (adresse,
  modèle du PGN 126996, PGN reçus) ; repères d'horloge des PGN 126992 et 129029. HydroBridge n'émet rien sur la
  dorsale. Connexions NMEA 2000 jamais renvoyées vers OpenCPN (Q36 d). `pashr` refusé sur une connexion N2K.
- **Décodage** (`decode/Nmea2000`) : YD RAW, Actisense ASCII, NGT-1 (octets doublés, somme) ; fast-packet
  réassemblé par source × PGN (trame perdue ⇒ message écarté, compté) ; PGN 129029, 129025, 129026, 126992,
  128267, 127250, 127257, 127252, 126996, 60928 selon canboat (valeurs absente et « erreur » écartées).
- **Recette « direct » 0.3** (contrat C2 v0.9) : sondeur N2K = connexion × adresse (clé `n2k/35`, Q36 c), chemin
  PGN 128267 ; positions 129029 / 129025, route fond 129026 ; cap 127250, assiette 127257, pilonnement 127252 ;
  brut 0183 seul : sondes de la 0.2. Identifiant `direct-0.3-<empreinte>`.
- **Rejeu, info** : passerelles relues dans le brut selon l'encodage du canal ; `info` (texte et `--json`) montre
  l'encodage, les messages, les fast-packets incomplets, les illisibles et les appareils vus ; `rejeu` compte les
  messages NMEA 2000. 6 textes ajoutés à `LangEn.inc`.
- **Essais** (HydroSim v0.9.2 rejoué, données simulées) : set `set_t09.json` et capture à trois passerelles
  (`tools/make_nmea_capture.py`), calcul indépendant `tools/n2k_expected.py` ; `hydrobridge_n2k` (lecture, champs,
  valeurs décodées, trois passerelles identiques, défauts, découpage, connexions UDP / TCP et brut relu),
  `hydrobridge_recette_t09_yd`, `_ascii`, `_ngt1` (mêmes sondes que le calcul indépendant), `hydrobridge_n2k_attendu`,
  `hydrobridge_verite_t09`, `hydrobridge_cli` (session N2K par passerelle : rejeu = direct, `info`).

### 2026-12-02 — `rejeu --pashr` : variante de `$PASHR` essayée après coup

- `hydrobridge rejeu <session> --pashr <connexion>=<variante>` (A-VALIDER Q35 a) : variante de `$PASHR`
  (`novatel`, `sbg`, `sbg_wassp`) remplacée pour ce rejeu seulement, au lieu de celle enregistrée (ou de
  l'absence de réglage) ; répétable ; aussi avec `--servir`. Le journal rejoué porte la variante dans sa recette.
  Refusés : forme sans `=`, variante inconnue, connexion absente du brut. 7 textes ajoutés à `LangEn.inc`.
- Essai `hydrobridge_cli` (session T08) : variante enregistrée redonnée ⇒ sondes et recette du direct ; variante
  opposée ⇒ mêmes positions, profondeur changée par le pilonnement, autre recette ; refus.

### 2026-12-02 — T08 : corrections navire (recette « direct » 0.2)

- **Décodage NMEA 0183** (`decode/Nmea0183`) : cap `HDT`, `THS` (mode A / E), `HDG` (déclinaison donnée), assiette
  `XDR` (`PTCH` / `PITCH`, `ROLL`), **`$PASHR`** (cap, roulis, tangage, pilonnement tel qu'écrit) ; route fond de
  `RMC` et `VTG`. Exemples des documentations NovAtel et SBG relus par les essais.
- **Recette « direct » 0.2** (contrat C2 v0.8 § 3 bis ; A-VALIDER Q34) : décalage de chaque transducteur par
  rapport au point de position GNSS tourné par le cap et l'assiette (empreinte à la verticale du transducteur),
  variation d'immersion due à l'assiette, pilonnement ; sources de cap (`HDT` / `THS`, `$PASHR`, `HDG`, route fond
  au-delà de 0,5 m/s, dernier cap pendant 30 s), d'assiette (`$PASHR`, `XDR`) et de pilonnement (`$PASHR` selon la
  variante de la connexion : `novatel`, `sbg`, `sbg_wassp` ; sans variante, écarté des sondes, phrases gardées
  dans le brut) ; valeurs interpolées au temps de la sonde, jamais extrapolées ; décalages nuls : sondes de la
  0.1. Identifiant `direct-0.2-<empreinte>` ; description JSON de la recette avec le navire et les sources.
- **Réglages** (`hydrobridge.json`, enregistrés dans le brut) : `connections[].pashr`, `sounders[].offset_m`
  (avant, tribord, dessous ; −50 à 50 m), `attitude` (`heading`, `attitude`, `heave` : `auto` | `none`).
- **Rejeu** : réglages du navire relus dans `registry.json` (`RegistryConfig`, `RecipeFromConfig` : une seule
  implémentation pour le service et le rejeu) ; brut sans ces clés rejoué comme avant. `info` montre le navire
  enregistré ; `rejeu` compte les sondes sans cap, sans assiette, sans pilonnement et signale une `$PASHR` sans
  variante réglée.
- **Page web** : tableau des sondeurs (immersion, avant, tribord, dessous), section *Cap et assiette*
  (automatique / ne pas corriger), variante de `$PASHR` dans l'éditeur de connexion, ligne « Cap : … —
  Assiette : … — Pilonnement : … » dans la carte *Direct* ; état `live.nav` ; message `status` : champ `nav`
  (ajout compatible). Textes anglais dans `LangEn.inc`.
- **Essais** (HydroSim v0.9.2, données simulées) : sets `set_t08.json` (SBG Ellipse-D : `HDT`, `$PASHR` sbg) et
  `set_t08_xdr.json` (`THS`, `XDR`), captures et vérité réduite (`tools/make_nmea_capture.py --set --session
  --duree --verite`) ; calcul indépendant de la recette 0.2 (`tools/c2_expected.py --cas`) comparé à la recette
  C++ (`hydrobridge_recette_t08`, `hydrobridge_recette_t08_xdr` : sondes identiques) ; comparaison à la vérité
  (`hydrobridge_verite_t08` : horizontal 1,24 → 0,15 m, travers 0,34 → 0,02 m, vertical 0,18 → 0,07 m) ;
  session T08 enregistrée puis rejouée (`hydrobridge_cli` : rejeu = direct, `info`) ; décodage, recette sur
  phrases fabriquées, réglages refusés.
- **Correction** : le journal du direct prend son nom de l'heure du début de session du brut (événement
  `session_start`), relue par `rejeu` : avant, l'heure de création du fichier (premier lot) donnait un nom
  différent du journal rejoué quand une minute changeait entre les deux (échec intermittent de
  `hydrobridge_cli`, CI Debian 12 x86_64).

### 2026-12-01 — T07b : session entière servie à BathyView

- Aucun changement de comportement. Le service sert déjà une session terminée en entier (`resume` sans flux, puis
  `fetch`) jusqu'à la suivante : c'est ce que BathyView redemande pour convertir une source « Direct »
  (`FetchSessionToHbj` de `libs/c2`). La règle des journaux suivants (`_2`, `_3`…) de la ligne de commande passe
  dans `libs/model` (`HbjWithFollowers`, `IsHbjFollower`), partagée avec BathyView.
- Essai `hydrobridge_ws` : fin d'enregistrement par `stopRecording` (session terminée encore servie), session
  redemandée en entier comparée au journal du service, autre session refusée.

### 2026-12-01 — T06 : ligne de commande

- **Commandes** de l'exécutable `hydrobridge` (A-VALIDER Q28 ; `docs/hydrobridge/ligne-de-commande.md`, version
  anglaise `command-line.md`) ; noms français et anglais ; `--aide` / `--help` ; `--langue` ; codes de sortie 0 / 1 / 2 :
  - `info` : brut (`.hbr.mcap`), journal (`.hbj`) ou dossier de session — fichiers (complet / coupé), connexions,
    immersion des sondeurs, repères d'horloge, événements ; sondes par état et par flux, emprise ; `--json` ;
  - `rejeu` : sondes recalculées à partir du brut (recette « direct », immersion enregistrée), nouveau journal
    marqué « rejeu » dans `<session>/rejeu/` (`--sortie`, `--remplacer`) ; `--servir [--vitesse x]` : session
    rejouée servie à BathyView comme le direct (état `replay`) et navigation renvoyée vers OpenCPN ;
  - `export` : sondes en CSV (virgule, point décimal, entête anglaise, triées par heure ; rejetées écartées sauf
    `--rejetees` ; session simulée : nom en `…_SIMULATION.csv`), lisible par l'import « Format personnalisé » de
    BathyView.
- `hb_service` : rejeu dans le service (`ServiceOptions::replay`, `replayFinished`) et hors ligne
  (`ReplayToJournal`) ; `StoreOptions::nameUs`.
- `hb_cli` (`src/cli/`) : lecture d'une session du brut, journaux et CSV, commandes ; 99 textes ajoutés à
  `LangEn.inc`.
- Essais : `hydrobridge_cli`, `hydrobridge_cli_csv`, `hydrobridge_cli_csv_fixe` (`tools/check_csv.py`) ; lecture du
  CSV par BathyView dans `bathyview_core`.

### 2026-11-30 — T05b : page web locale

- **Page web** (`web/index.html`, `style.css`, `app.js` ; HTML, CSS et JavaScript sans bibliothèque ni ressource
  extérieure), servie sur `http://<hôte>:10120/` (A-VALIDER Q26) : bandeau (version, enregistrement et durée,
  Début / Fin, SIMULATION, lecture seule, connexion perdue), onglets **État** (enregistrement, sources, renvoi vers
  OpenCPN, direct, messages), **Réglages** (tous les réglages du fichier, confirmation pendant un enregistrement,
  erreurs du service affichées) et **Appareils** (appairage, appareils appairés, révocation, nouveau code) ; thème
  clair ou sombre du système ; utilisable sur téléphone ; reconnexion seule ; onglet choisi par l'adresse
  (`#status`, `#settings`, `#devices`).
- Fichiers de la page compilés dans l'exécutable (`cmake/EmbedWeb.cmake`, `src/app/WebFiles.h`) ; `/lang.json`
  (table de traduction, textes de la page compris, clés `contexte|texte`) ; en-têtes `Content-Security-Policy`
  (rien d'extérieur) et `Referrer-Policy`.
- Interface de commande : requête `whoami`, champ `now` de `state` ; `interface-commande.md` v0.2.
- Essais : `hydrobridge_app` (fichiers servis identiques à `web/`, types, en-têtes, `/lang.json`, `whoami`),
  `hydrobridge_lang` (textes de la page), `hydrobridge_page_js` (syntaxe du JavaScript, `node --check`, si Node.js
  est là).

### 2026-11-30 — T05a : service autonome (exécutable, configuration, appairage, commandes)

- **Exécutable `hydrobridge`** (`src/app/main.cpp`) : `--config <fichier>`, `--version`, `--nouveau-code` ;
  tourne jusqu'à Ctrl+C, Ctrl+Break, la fermeture de la console ou `SIGTERM`, puis ferme proprement
  l'enregistrement ; messages de la console horodatés (version, adresses de la page, code d'appairage, dossier
  des données, début / fin d'enregistrement, sources actives ou perdues, erreurs).
- `hb_app` (`src/app/`) : **configuration** `hydrobridge.json` (JSON `hydrobridge-config/1` : langue, dossier des
  données, enregistrement au lancement, session simulée, réseau, connexions, sondeurs, renvoi, brut, lots), créée
  au premier lancement (A-VALIDER Q22), lecture stricte avec un message par erreur, écriture remplacée d'un coup ;
  **identifiant anonyme de l'installation** (`installation.json`, Q8) ; **appairage** (`appairage-code.txt`,
  `appairage.json`, Q24) ; **enregistrement** démarré ou arrêté à la demande, un dossier par session (Q21),
  nouvelle session si les réglages changent pendant un enregistrement (Q23) ; **langue** FR / EN pour tout le
  service (Q25, table `LangEn.inc`).
- **Interface de commande** (protocole 2.1, `docs/hydrobridge/interface-commande.md`) : `get_state`, `get_config`,
  `pair`, `auth`, `set_config`, `record_start`, `record_stop`, `devices`, `unpair`, `new_code` ; messages `state`,
  `log`, `config` ; machine locale sans code, page d'un autre site toujours refusée.
- `hb_service` : le service vit plus longtemps qu'un enregistrement (`startRecording`, `stopRecording`,
  `status.state` = `idle` avec la dernière session, encore servie par `fetch` / `resume`), gestionnaire des
  autres messages et pages HTTP donnés par l'appelant, accesseurs sans `acquisition()` (`connections()`,
  `forwardStatus()`, `rawFiles()`…) ; contrat C2 v0.7.
- `hb_io` : messages des vérifications de connexion et de renvoi traduisibles (`Tr`, `Format`).
- Essais `hydrobridge_app` (`tests/hydrobridge/test_app.cpp` : briques, premier lancement, service avec la capture
  HydroSim rejouée, appairage et commandes, pages, exécutable lancé puis arrêté proprement) et `hydrobridge_lang`
  (`tools/check_lang.py`).

### 2026-11-30 — T04b : renvoi de la navigation vers OpenCPN

- `hb_io` : **renvoi vers OpenCPN** (`src/io/NavForwarder.*`) — phrases NMEA 0183 reçues renvoyées **telles
  quelles** (octets du brut, somme et fin de ligne comprises), une phrase par datagramme UDP, dans l'ordre
  d'arrivée ; réglages par défaut (A-VALIDER Q20) : actif, `127.0.0.1:10111`, toutes les phrases de toutes les
  connexions, sommes fausses ou absentes écartées, `$PHBSIM` renvoyée ; choix par connexion (« toutes »,
  « aucune », liste de types `RMC`, `GGA`, `DPT`… quel que soit l'émetteur).
- Le fil de la connexion ne fait que filtrer et copier la phrase dans une file bornée (256 Kio) ; un fil d'envoi
  la vide (socket non bloquante) ; file ou tampon pleins : phrase abandonnée pour OpenCPN et comptée. Le brut et
  les sondes ne sont jamais retardés ; une socket d'envoi impossible à ouvrir n'arrête pas l'acquisition.
- **Boucles** : `Acquisition::start` refuse un renvoi vers une adresse et un port qu'écoute une connexion UDP
  (écoute sur toutes les interfaces, adresse de cette machine, de bouclage, de diffusion, ou celle de l'écoute) :
  « renvoi refusé : HydroBridge écoute déjà 0.0.0.0:10110 (connexion gnss) — choisir un autre port ».
- État : `Acquisition::forwardStatus()` (destination, phrases renvoyées, écartées par le choix, à somme fausse,
  abandonnées, erreurs d'envoi, dernier message du système) ; `ServiceOptions::forward`.
- `Transport` : `UdpSender`, adresses numériques (`ParseNetAddress`), adresses et diffusions des interfaces de la
  machine (`ListLocalAddresses` : `GetAdaptersAddresses`, `getifaddrs`).
- Essai `hydrobridge_forward` (`tests/hydrobridge/test_forward.cpp`) : types et réglages, boucles (toutes les
  combinaisons écoute / destination), renvoi seul (filtres, réglages inverses, file pleine : abandons comptés,
  ordre gardé), **capture HydroSim rejouée** (données simulées) vers deux acquisitions : phrases reçues identiques
  octet pour octet au brut relu, dans l'ordre de chaque connexion, et sous-ensemble exact avec un filtre ; boucle
  volontaire refusée sans fichier écrit ; destination absente : brut complet, aucune perte de source.
- Banc d'essai `test_ws --serve` : navigation renvoyée vers `127.0.0.1:10111` par défaut (`--forward
  <adresse:port>`, `--no-forward`), compteurs du renvoi affichés toutes les 5 s.

### 2026-11-29 — Session 4 : service WebSocket et direct (contrat C2 v0.6)

- `hb_decode` : profondeurs `DPT` / `DBT` (`NmeaDepth`), positions `RMC` / `GGA` avec le code de qualité du fix
  du contrat § 2 bis (`NmeaPosition`).
- `hb_process` : **recette « direct »** (`src/process/DirectRecipe.*`, contrat § 3 bis) — un chemin par sondeur
  (`DPT`, sinon `DBT` après 3 s, passage définitif à `DPT`), `z` sous la surface (immersion réglée, sinon
  décalage `DPT` positif, sinon « douteux », A-VALIDER Q16 b), position interpolée entre deux positions GNSS
  (attente de la suivante ≤ 3 s, A-VALIDER Q16 c), états et estime du § 2 bis, simulé, ordre G5.
- `hb_service` : `SoundingStore` (lots de 1 s / 2 000 sondes, `seq` par flux, journal `.hbj` écrit lot par lot,
  10 min en mémoire puis relecture exacte dans le `.hbj`) et `Service` (connexions → brut et recette → lots →
  WebSocket `ws://<hôte>:10120/v2`, réseau du bord : `hello`, `status`, `soundings`, `journal`, `session_end`,
  `fetch`, `fetch_end`, `error` ; `resume` ; lecture seule, A-VALIDER Q17 ; `host` = identifiant anonyme,
  A-VALIDER Q16 a).
- `Connection` / `Acquisition` : chaque phrase, une fois dans le brut, est aussi passée à la recette (format C1
  inchangé) ; `RawRecorder::utcNs` (heure UTC d'une heure monotone de la session).
- Essai `hydrobridge_ws` (`tests/hydrobridge/test_ws.cpp`) : décodage, recette sur des phrases fabriquées, puis
  **capture HydroSim rejouée** (données simulées) vers le service : 379 sondes identiques au calcul indépendant de
  `tools/c2_expected.py` (`tests/hydrobridge/data/hydrosim_c2_attendu.tsv`, essai `hydrobridge_c2_attendu`) ;
  client arrivé en cours, coupé puis repris (`resume`) : mêmes sondes ; `fetch` par temps et par `seq` servis en
  partie par le `.hbj` ; estime annoncée par `status` ; version refusée, session inconnue, commande refusée.
- Essai croisé `hydrobridge_ws_croise` : les sondes de `hydrobridge_ws` sont recalculées par `tools/c2_expected.py`
  aux heures de réception réelles relues dans le brut et comparées exactement (indépendant du rythme de la machine).
- `RawRecorder` : l'écriture sur le support de chaque bloc (`fsync`) se fait hors du verrou : une phrase reçue
  pendant un `fsync` lent n'est plus horodatée en retard.
- Banc d'essai à la main : `test_ws --serve` (service du direct jusqu'à « Entrée » : NMEA 0183 UDP
  `127.0.0.1:10110` → WebSocket port 10120, session simulée ; `--replay <capture>` rejoue une capture en boucle).

Résultats sur le poste : `build.ps1 -Cible hydrobridge` (MSVC x64) et `-Cible bathyview` (x86, `msvcp140.dll`
d'OpenCPN) : 0 erreur, 0 avertissement, tous les essais réussis ; WSL Debian GCC 14.2 et Clang 19.1 (libs,
HydroBridge, BathyView) : 0 avertissement dans notre code, 14 / 14 essais réussis.

### 2026-11-29 — T04 : connexions NMEA 0183 directes

- `hb::io::Acquisition` (`src/io/Acquisition.*`) : ouvre la session `RawRecorder`, un canal `/raw/<connexion>`
  (`nmea0183`, `via = direct`) et **un fil par connexion** ; réglages vérifiés avant toute ouverture.
- `hb::io::Connection` (`src/io/Connection.*`) : série, UDP ou TCP ; états en attente → active → perdue → active ;
  `source_lost` (motifs `silence`, `port absent`, `port occupé`, `accès refusé`, `connexion refusée`,
  `connexion fermée`, `hôte injoignable`, `erreur de lecture`, `réglage refusé`) et `source_back` ; réouverture
  périodique ; compteurs (phrases, octets, sommes fausses, octets écartés, phrases coupées, pertes, repères GNSS).
  Valeurs par défaut (A-VALIDER Q11, Q12) : 4800 bauds 8N1, port 10110, silence 5 s, nouvel essai 2 s, écoute
  UDP sur toutes les interfaces.
- `hb::io::Transport` (`src/io/Transport.*`) : série Windows (`\.\COMn`, exclusif) et POSIX (termios brut,
  `TIOCEXCL` + `flock`) ; UDP (port exclusif, tampon de 1 Mio) ; client TCP (connexion non bloquante bornée).
- `hb::io::NmeaFramer` (`src/io/NmeaFramer.*`) : phrases de `$` / `!` au `
` compris, octets gardés tels quels ;
  phrase interrompue ou trop longue gardée et comptée ; octets hors phrase écartés et comptés.
- `hb_decode` (`src/decode/Nmea0183.*`) : découpe d'une phrase, somme de contrôle, heure UTC de `ZDA` et de `RMC`
  (statut `A`).
- `RawRecorder` : `write` rend l'heure monotone du message ; `gnssClock` écrit le repère GNSS
  `{mono_ns, gnss_utc_ns, source, sentence}` dans `/hb/clock` (format C1 inchangé, note fichiers § 2.8).
- Essai `hydrobridge_nmea` (`tests/hydrobridge/test_nmea.cpp`) : découpage, décodage, **HydroSim rejoué**
  (capture `tests/hydrobridge/data/hydrosim_nmea0183.tsv`, données simulées, faite par
  `tools/make_nmea_capture.py` sans modifier HydroSim) en UDP, TCP et série (pty, ou com0com par `HB_TEST_COM`),
  pannes (port occupé, refusé, absent), `mcap doctor` si l'outil est là.

Résultats sur le poste : `build.ps1 -Cible hydrobridge` (MSVC x64) et `-Cible bathyview` (x86) : 0 erreur,
0 avertissement, tous les essais réussis ; WSL Debian GCC 14.2 et Clang 19.1 : 0 avertissement, essais réussis
(liaison série par pty). Rejeu ×8 : 961 / 961 phrases en UDP et en série, 951 / 951 en TCP, 450 repères GNSS
exacts par connexion GNSS, événements du sondeur `silence`, retour, `connexion fermée`, retour. Série sous Windows
essayée avec la paire com0com COM21 / COM22 du poste (`HB_TEST_COM=COM21,COM22`) ; sautée dans la CI.

- `README.md` : matériel recommandé pour une liaison série (A-VALIDER Q13 a).

Écarts : renvoi vers OpenCPN reporté à T04b (A-VALIDER Q13 b) ; flux de sondes « un chemin par sondeur »
(conception § 13 B.9) reporté à la première production de sondes ; Windows : une connexion TCP locale refusée
peut être notée `hôte injoignable` (Windows réessaie environ 2 s, au-delà du délai de connexion de 1,5 s).

### 2026-11-29 — T03 : enregistreur et lecteur du brut MCAP (C1)

- `hb::io::RawRecorder` (`src/io/RawRecorder.*`) : session (UUID, version, **simulé**, session HydroSim,
  identifiant anonyme du poste), métadonnée `session`, pièce jointe `registry.json`, canaux `/raw/<connexion>`
  (encodages de la note § 2.2, `transport`, `via`, `simulated`), `/hb/events` (début / fin de session et de
  ligne, perte / retour d'une source, changement de configuration, note de l'opérateur, `next_file`,
  `previous_file`) et `/hb/clock` (repère à l'ouverture de chaque fichier puis toutes les 10 s) ; horodatage
  monotone pris par l'enregistreur, plusieurs fils ; bloc fermé et écrit sur le support chaque seconde ;
  découpage à 60 min / 500 Mo ; empreintes SHA-256 rendues à l'appelant et notées dans le fichier suivant.
  JSON écrit par `libs/util` (`JsonWriter`), aucune fonction JSON locale.
- `hb::io::RawReader` / `RawSessionReader` (`src/io/RawReader.*`) : ouverture par `HbFileReader`, résumé ou
  balayage (fichier sans pied, résumé abîmé), CRC des blocs, pièces jointes et résumé vérifiés par défaut,
  canaux, métadonnées, pièces jointes, parcours par temps ou ordre du fichier, filtre par canal, suite de fichiers
  d'une session (session unique, numéros sans trou).
- `HbFileWriter::sync()` (`fsync` / `_commit`).
- Essai `hydrobridge_raw` (`tests/hydrobridge/test_raw.cpp`) : session simulée de 2 min (20 s allégé), 3 fils,
  relecture octet pour octet, `log_time` croissant, `sequence` sans trou ; découpage forcé ; arrêt brutal (perte
  ≤ dernier bloc, puis 37 octets coupés) ; chemin accentué ; bloc abîmé refusé ; `mcap doctor` / `info` si
  l'outil est présent (CI : outil officiel v0.4.0, `tools/ci/get-mcap.sh`).
- Note fichiers v0.2 : § 2.7 (précisions sans changement de format), § 8 points 3 et 4 tranchés (A-VALIDER Q7) ;
  pas de nom de machine dans le brut (Q8).

Résultats sur le poste : `build.ps1 -Cible hydrobridge` (MSVC x64) et `-Cible bathyview` (x86, `msvcp140.dll`
d'OpenCPN) : 0 erreur, 0 avertissement, tous les essais réussis ; Linux x86_64 GCC 12 (WSL) : 0 avertissement,
essais réussis. Session allégée : 183 + 667 + 326 messages, 8 fichiers au découpage, 33 messages perdus à l'arrêt
brutal (moins d'un bloc). `mcap doctor` : par la CI (outil absent du poste).

Écart : essai des verrous avec la `msvcp140.dll` d'OpenCPN retiré de la consigne (HydroBridge est x64).

Correction après la première CI : `mcap doctor` refusait les fichiers de découpage où une connexion n'avait aucun
message (canal présent seulement dans le résumé). Les canaux sont désormais écrits dans la partie données dès leur
déclaration ; l'essai d'arrêt brutal vérifie que les 5 canaux sont relus par balayage. `get-mcap.sh` : empreinte
calculée sur l'entrée standard (Windows).

### 2026-11-28 — Passage dans OpenBathy (architecture OpenBathy v0.1, § 8)

- Dépôt `HydroBridge_pi` repris avec son historique dans `margouilla/OpenBathy` : `apps/hydrobridge/` (code),
  `tests/hydrobridge/`, `docs/hydrobridge/`, MCAP dans `deps/` (empreintes ajoutées à `deps/README.md`).
- HydroBridge devient une **application autonome 64 bits** (plus un plugin) : construite en x64 sous Windows,
  refusée en 32 bits ; plus de sous-module `extern/bathycore` (lié à `bathycore::util` de `libs/`).
- `hb_io` cache ses symboles ; en-têtes MCAP en `SYSTEM`. Essai renommé `hydrobridge_io`.
- CI et `build.ps1` : ceux de la racine (`build.ps1 -Cible hydrobridge`).
- Contrat C2 **v0.5** (`docs/contrat-C2.md`) : échanges avec BathyView par la WebSocket du service (protocole 2.0),
  BathyView seul écrivain de la base (tuiles et contacts envoyés dans les messages), rattrapage par `fetch` ;
  accès : réseau du bord, lecture libre, commandes avec code d'appairage. Rien d'implémenté encore.

### 2026-11-27 — T02b : `bathycore` `v0.1.1` (G4, G5)

- `bathycore` `v0.1.1` (étiquette sur `0c76b52`, CI verte sur 6 plateformes) : champ absent (G4 : `fix` et `chan`
  rendus 255 quels que soient les octets) ; ordre par flux dans `HbjWriter` (G5 : lot refusé sans écriture,
  message détaillé, `lastTime()`) ; `hbj.py check` ; données de référence régénérées (triées) ; format inchangé.
- Sous-module `extern/bathycore` passé de `v0.1.0` à `v0.1.1`, dans un commit à part (architecture § 8.1) ;
  documents (architecture v0.9, contrat v0.4 précisé pour G3–G5, consignes T02b et T03) dans le commit précédent.
- Constat pour HydroSim : sa vérité terrain n'est pas en ordre par sondeur (`dst810` : 3 mesures par cycle de
  200 ms, dont une 38,6 ms plus ancienne que la précédente). En direct, HydroBridge devra trier ou compter
  (`order_refused`) de telles sondes.

Question réglée : ordre des sondes dans un `.hbj` → G5 (croissant par flux).

### 2026-11-27 — T02 : `bathycore` en sous-module (V0, étape 3)

Applique l'architecture v0.8 (§ 8.1, D12, G1–G3), le contrat v0.4 (§ 2, § 6 ; correction G3 vérifiée au § 6.5).

Fait :
- Dépôt **public** `margouilla/bathycore` créé (`D:\Bathymetry\Projets\bathycore\`, accord de l'utilisateur) :
  `bathycore::util` (ouverture de fichiers, reprise à l'identique de `src/io/FileOpen`) et `bathycore::model`
  (`Sounding`, `HbjWriter`, `HbjReader`, `refresh()`), `tools/hbj.py` (implémentation Python indépendante),
  données de référence HydroSim (simulées) et cas limites, lecture croisée C++ / Python, CI sur 6 plateformes.
  Détail : `CHANGELOG.md` de `bathycore`.
- HydroBridge : sous-module `extern/bathycore` (étiquette `v0.1.0`), `add_subdirectory` ; `hb_io` lié à
  `bathycore::util` ; `src/io/FileOpen.*` supprimés ; `test_io` : seuls l'inclusion et l'espace de noms de
  `OpenUtf8` changent. `build.ps1` récupère le sous-module s'il manque. CI : `submodules: true`, **Linux i686**
  ajouté (règle § 8.1).
- Documents : conception v0.3 § 12 (étape 3 faite) ; `docs/LISEZMOI.md` (architecture v0.8, contrat corrigé
  pour G3), copies de l'utilisateur vérifiées.

Résultats : `build.ps1 -Clean -Gros` : 0 erreur, 10 avertissements (C4244 de MCAP seulement), `test_io` réussi
(6063 / 6062 / 609 messages, fichier > 4 Gio). `bathycore` : 0 avertissement, essais réussis sous Windows 32 bits
et Linux x86_64.

Écarts : un flux par sondeur dans la vérité terrain (deux sondeurs : `hds` = 0, `dst810` = 1) ; HydroSim lancé
dans un environnement Python jetable (`numpy`, `pyproj` demandés par le set de référence), sortie hors de
`HydroSim\`.

- Contrat v0.4, § 6.5 : précision « `fix` absent = 255 dans l'API, 0 dans le fichier » (accord de l'utilisateur,
  sans changement de format).


### 2026-11-27 — T01 : création du dépôt (V0, étape 2)

Fait :
- Dépôt git local (branche `main`) ; `LICENSE` (GPL v2, copie de PersonalDepth), `README.md` bilingue,
  `.gitignore`, `.gitattributes` (`deps/**` gardé octet pour octet), `docs/LISEZMOI.md` (une ligne par document).
- `deps/mcap-cpp-2.2.0/` : copie à l'identique de l'essai MCAP (MIT), décrite dans `deps/THIRD_PARTY.md`.
- Bibliothèque statique `hb_io` (sans wxWidgets) :
  - `src/io/FileOpen.h/.cpp` : `hb::fileio::OpenUtf8`, `Seek64`, `Tell64` (chemins UTF-8 sous Windows,
    positions 64 bits) — isolé pour passer ensuite dans `bathycore/util` ;
  - `src/io/McapFile.h/.cpp` : `hb::io::HbFileWriter` / `HbFileReader` ; seul fichier qui définit
    `MCAP_IMPLEMENTATION` ; `MCAP_PUBLIC=`, `MCAP_COMPRESSION_NO_LZ4`, `MCAP_COMPRESSION_NO_ZSTD` portés
    par la cible (PUBLIC), avec un `#error` si elles manquent.
  - Ajouts par rapport à l'essai : écriture par morceaux (≤ 1 Gio, `size_t` 32 bits), drapeau `failed()`
    (disque plein), refus d'ouvrir si la taille ne peut être lue.
- `tests/test_io.cpp` (`ctest` : `io`) : 10 min au profil `hydrobridge` → 6063 messages, 1 phrase à somme
  fausse conservée ; arrêt brutal + 37 octets coupés → 6062 ; dossier `Données été` → 609 ; contrôles
  supplémentaires : décompte par canal, ordre des `log_time`, marque `simulated`, métadonnée `session` et
  pièce jointe `registry.json`, `std::mutex` avec la `msvcp140.dll` d'OpenCPN. `--gros` : fichier de
  4,06 Gio (16 640 messages de 256 Kio) écrit et relu, lecture directe au-delà de 4 Gio.
  `HB_TEST_LIGHT=1` : 60 s au lieu de 600 s.
- `CMakeLists.txt` (C++17, réglages MSVC / Unix, `HB_BUILD_TESTS`), `build.ps1` (UTF-8 avec BOM ; `-Clean`,
  `-Gros` ; décompte des avertissements en séparant les C4244 de MCAP), CI `.github/workflows/build.yml` et
  `tools/ci/build-linux.sh` (Windows x86 MSVC, Debian 12 x86_64 / arm64 / armhf sous qemu, macOS universel)
  — préparée, **non vérifiée** (pas de push).

Résultats :
- Windows 32 bits, MSVC 19.51 x86 (VS 2026), `msvcp140.dll` d'OpenCPN : 0 erreur, 10 avertissements, tous
  C4244 de MCAP ; essais réussis, `-Gros` compris (≈ 30 s en tout).
- Linux x86_64 (WSL kali, GCC 12.2, CMake 3.31.6 installé dans `~/opt` de WSL) : 0 avertissement
  (`-Wall -Wextra`) ; essais réussis, `--gros` et `HB_TEST_LIGHT=1` compris.

Écarts par rapport à la consigne T01 :
- Fichiers temporaires gardés en cas d'échec (accord de l'utilisateur).
- Option `-Gros` ajoutée à `build.ps1` (accord de l'utilisateur).
- Arrêt brutal simulé sans `_Exit` : un adaptateur d'essai cesse d'écrire sur le disque (même fichier que
  l'essai : blocs fermés, ni résumé ni pied), puis coupure de 37 octets.
- CI Windows avec Visual Studio 2022 (pas de VS 2026 sur les runners GitHub).

Suite des décisions de « OpenCPN/Général » (architecture v0.6) :
- **D10** (CI VS 2022, essais avec la `msvcp140.dll` d'OpenCPN 5.14) : la CI Windows tire `msvcp140.dll` et
  `vcruntime140.dll` de l'installeur officiel d'OpenCPN 5.14.2 (`gh release download` + `7z`), contrôle le
  SHA-256 (`FA21058E…D403CF`, version 14.12.25810.0, identique à celle du poste), les pose à côté des essais
  et lance `ctest`. `build.ps1` copie aussi `vcruntime140.dll` et affiche la version de la DLL.
- **Contournement `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` vérifié** sur le poste (VS 2026, MSVC 19.51 x86) :
  `std::mutex` verrouillé avec la `msvcp140.dll` d'OpenCPN → **plantage** sans la macro (code 0xC0000005),
  OK avec ; OK sans la macro avec la DLL du système. `test_io` verrouille un `std::mutex` : la CI le détecterait.
- **D11** (le dépôt fait foi) : `docs/` du dépôt fait foi ; le rapport d'essai y est déjà
  (`docs/HydroBridge_pi-essai-mcap.md`). Versions anciennes (conception v0.2, fichiers v0.1, contrat v0, v0.2,
  v0.3) copiées à l'identique dans `docs/archives/`. Hors dépôt (accord de l'utilisateur) : les 8 documents de
  `..\docs\` et `..\` ainsi que `..\essais\mcap\LISEZMOI.md` remplacés par des renvois vers le dépôt (les états
  hors dépôt de conception v0.3, contrat v0.4 et fichiers v0.2 étaient antérieurs aux copies du dépôt).

- Architecture générale **v0.6** copiée dans `docs/` depuis le Projet « OPENcpn » (D10 au § 7 et au § 10,
  D11 au § 8 règle 2) : cohérente avec ce que le dépôt applique.

Publication (accord de l'utilisateur) : dépôt GitHub **privé** `margouilla/HydroBridge_pi`, branche `main`.
Première CI (run 46059764569) **réussie sur les 5 plateformes** : Windows 32 bits VS 2022 avec la
`msvcp140.dll` 14.12.25810.0 d'OpenCPN 5.14.2 (empreinte contrôlée), Debian 12 x86_64, arm64, armhf (qemu,
essais allégés), macOS universel (`test_io` : x86_64 + arm64). **macOS couvert** : dernier critère de l'essai
MCAP (architecture § 3) rempli — à signaler dans « OpenCPN/Général ».

Questions ouvertes :
- Conception v0.3 révisée (accord de l'utilisateur) : citation « architecture v0.6 », renvoi vers
  `HydroBridge_pi-essai-mcap.md`, § 12 : étape 2 = dépôt `HydroBridge_pi` (fait, T01), `bathycore` en
  sous-module à l'étape 3 (T02), `bathycore/c3` attend PersonalDepth.
- Essai de chargement de chaque paquet Windows avec la `msvcp140.dll` d'OpenCPN (D10) : à ajouter avec le
  premier paquet (T05).
- Essai i686 (32 bits Linux) non relancé ici (pas de multilib dans WSL) : couvert par armhf dans la CI.
