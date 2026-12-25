# HydroBridge — interface de commande (protocole 2.1)

Statut : **v0.2 du 2026-11-30** (T05a ; T05b : `whoami`, `state.now`, page web ; T10b du 2026-12-03 : horloge,
latences et écarts entre chemins dans `state.live` ; T11b du 2026-12-04 : `state.live.gnss` ; T14g du 2026-12-10 :
échogramme ; T16 du 2026-12-10 : curseur partagé avec la carte de BathyView, `cursor_clear`, abonnement « cursor » ; T19d du
2026-12-12 : échogramme en direct des sonars ouverts). Complète le [contrat C2](../contrat-C2.md), qui ne décrit que ce dont
BathyView a besoin. Même WebSocket (`ws://<hôte>:10120/v2`), même enveloppe (`{"type":…,"proto":…}`), même
`hello`. Les types ajoutés ici portent `"proto":"2.1"` ; un client 2.0 (BathyView) les ignore (contrat § 4.1).
Implémentation : `apps/hydrobridge/src/app/App.cpp` ; essai : `tests/hydrobridge/test_app.cpp`.

Clients : la page web (T05b), plus tard la ligne de commande et un panneau dans OpenCPN (architecture § 2).

## 1. Accès (A-VALIDER Q5, Q24)

- **Lecture libre** : `hello`, `fetch` (contrat C2), `get_state`, `get_config`, `whoami`, `set_language` (langue de
  cet appareil, A-VALIDER Q45 b), les abonnements `state`, `config` (dans `hello.subscribe`), l'échogramme
  (`sonar_logs`, `sonar_log`, `sonar_cursor`, `GET /echogram.png` ; T14g, A-VALIDER Q52 f), le curseur partagé
  (`cursor_at` du contrat C2, `cursor_clear`, abonnement « cursor » ; T16, A-VALIDER Q53 e).
- **Appairage** : `pair` (code de 6 chiffres affiché au lancement, rangé dans `appairage-code.txt` du dossier de
  configuration) rend un **jeton** (64 chiffres hexadécimaux) que l'appareil garde ; `auth` le présente une fois
  par connexion. HydroBridge ne garde que l'empreinte SHA-256 du jeton (`appairage.json`).
- **Commandes** (`set_config`, `record_start`, `record_stop`, `devices`, `unpair`, `new_code`,
  `signalk_access`) : connexion
  authentifiée par `auth` ou `pair`, ou ouverte **depuis la machine elle-même** (`127.0.0.1`, `::1`) sans code.
- **Autre site** : une connexion dont l'en-tête `Origin` existe et diffère de `http://<Host>` (page d'un autre site
  ouverte dans le navigateur du bord) ne peut ni s'appairer, ni s'authentifier, ni commander, même depuis la
  machine elle-même. Un client qui n'est pas un navigateur n'envoie pas `Origin`.
- **Essais faux** : après 5 codes faux, `pair` reçoit `error` `busy` pendant 60 s (tous les appareils).
- Un appareil révoqué (`unpair`) perd ses droits tout de suite sur toutes ses connexions ; un nouveau code
  (`new_code`) ne révoque personne.
- La page est en HTTP simple : un jeton peut être vu par un appareil qui écoute le Wi-Fi du bord (zone de
  confiance de Q5).

## 2. Requêtes et réponses

Toute requête peut porter `req` (entier) ; la réponse (ou l'`error`) le reprend.

| Requête | Champs | Réponse |
|---|---|---|
| `get_state` | — | `state` complet, avec `log` (200 derniers messages) |
| `whoami` | — | `whoami` : `authorized` (cette connexion peut commander), `local` (machine elle-même), `device`, `name` (appareil authentifié) |
| `get_config` | — | `config` ; `data_dir` seulement pour une connexion autorisée (le chemin contient souvent le nom de l'utilisateur) |
| `pair` | `code`, `name` (facultatif ; défaut « Appareil n ») | `paired` : `device` (UUID), `name`, `token` |
| `auth` | `token` | `auth_ok` : `device`, `name` |
| `set_config` | `config` : objet partiel (clés du fichier `hydrobridge.json` — depuis T09, `connections[].format` : `nmea0183` par défaut, `yd_raw`, `actisense_n2k_ascii`, `actisense_ngt1`, depuis T19c `ping1d`, `omniscan450` ; sondeur NMEA 2000 `sounders[].key` = `<connexion>/<adresse>` (0 à 251, ex. `n2k/35`) ou `<connexion>` (toutes les adresses) —, `format` facultatif ; une clé absente garde sa valeur, une liste donnée remplace l'ancienne) | `config_ok` : `restarted` (nouvelle session ouverte, Q23), `recording`, `network_next_launch` |
| `record_start` / `record_stop` | — | `record_ok` : `recording`, `session` |
| `devices` | — | `devices` : `self` (appareil de cette connexion), `devices` : [`id`, `name`, `added` (µs UTC)] |
| `unpair` | `device` | `unpair_ok` : `device` |
| `new_code` | — | `new_code_ok` : `code` |
| `set_language` | `language` : `fr`, `en` ou `ru` | `set_language_ok` : `language`, puis un `state` complet (avec `log`) dans cette langue ; ensuite `state`, `log` et messages d'erreur de cette connexion dans cette langue (A-VALIDER Q45 b) |
| `sonar_logs` | `session` (facultatif ; défaut : la session en cours, sinon la dernière qui a des journaux relus) | `sonar_logs` : `sessions` (noms des dossiers de session du dossier des données qui ont une recette `sonar/*.sonar.json`), `session`, `logs` : [`id` (nom de la recette sans `.sonar.json`), `file`, `found` (journal retrouvé), `format`, `size`, `simulated`, `start_utc`, `end_utc`, `alignment` {`method`, `source`, `hb_navigation`, `offset_s`, `drift_ppm`, `drift_known`, `u95_s`, `warnings`}, `mosaic`, `soundings`] (T14g) ; `live_session` (session de l'enregistrement en cours, null sans) et `live` : [`id` (`live:<connexion>`), `file` (connexion), `found` (vrai), `live` (vrai), `format` (`ping-1d`, `ping-omniscan450`), `simulated`, `pings`, `no_nav`, `dropped`, `mosaic` (mosaïque en direct envoyée)] : sonars ouverts de l'enregistrement en cours, quelle que soit la session choisie (T19d, A-VALIDER Q60) |
| `sonar_log` | `session`, `log` (`id`) | `sonar_log` : `session`, `log`, `file`, `format`, `simulated`, `date_known`, `alignment`, `channels` : [`channel`, `chan` (code de voie), `pings`, `t0_us`, `t1_us`, `top_m`, `bottom_m`, `f_khz`, `samples`, `ping_s`], `t0_us`, `t1_us` (heure du journal), `gnss_t0_us`, `gnss_t1_us` (bouts recalés ; null sans recalage) ; lance la lecture de la navigation de la session (curseur). Journal `live:<connexion>` (T19d) : `session` ignorée, `live` vrai, `pings`, `no_nav`, `dropped`, `alignment.method` `live`, heures GNSS (`gnss_*` = `t0_us`, `t1_us`), voies des pings gardés (vide tant qu'aucun ping) ; `GET /echogram.png?log=live:<connexion>&…` (sans `session`) rendu à chaque demande, jamais en cache |
| `sonar_cursor` | `session`, `log`, `channel`, `t_us` (heure du journal, µs) | `sonar_cursor` : ping le plus proche — `session`, `log`, `file` (T16), `channel`, `chan`, `ping`, `t_log_us`, `t_gnss_us` (null sans recalage), `alignment`, `position` {`source` : `hydrobridge`, `pending` (navigation en lecture), `log`, `log_pending`, `none` ; `lat`, `lon`, `transducer` (bras de levier de la recette appliqué)}, `depth_m` (écran), `pick_m` (lu sur l'image), `f_khz`, `upper_m`, `lower_m`, `samples`, `simulated` (T16) ; champs écrits par `libs/c2` `WriteCursorFields` (contrat C2 § 4.3, message `cursor`). T16 : le même curseur est poussé (`cursor`, `origin` `echogram`) aux **autres** clients abonnés à « cursor » (BathyView, autres pages) et gardé comme dernier curseur |
| `cursor_clear` | — | `cursor_clear_ok` ; `{"type":"cursor","proto":"2.0","clear":true}` poussé aux autres abonnés de « cursor » ; plus de dernier curseur (T16, A-VALIDER Q53 c) |
| `contact_list` | `session` | `contact_list` : `session`, `contacts` : [`session`, `id`, `t_us`, `lat`, `lon`, `kind`, `label`, `note`, `length_m`, `width_m`, `height_m`, `simulated`, `log`, `file`, `channel`, `chan`, `t_log_us`, `slant_m` (oblique, bâbord < 0), `altitude_m`, `shadow_start_m`, `shadow_end_m`, `log_position` (position du journal, non recalée), `thumb` (vignette présente), `seq`, `outline` (contour dans l'image `[[t_us, y_m], …]`, vide : aucun), `outline_length_m` et `outline_width_m` (dimensions du contour, s'il y en a un)] ; contacts de la session et, en plus, ceux des sonars en direct de l'enregistrement en cours (T19e, A-VALIDER Q69 f). Lecture libre |
| `contact_measure` | nouveau : `session`, `log`, `channel`, `t_us` (heure du journal), `y_m` (ordonnée de la bande) ; existant : `session`, `id` ; `shadow_start_m`, `shadow_end_m` (obliques, même bord, ou null) ; `outline` facultatif (T19e suite) : `[[t_us, y_m], …]` de 3 à 64 sommets dans l'image (heure du journal, ordonnée de la bande), `[]` ou null : contour effacé, absent : contour gardé | `contact_measure` : `t_us`, `t_log_us`, `lat`, `lon` (avec un contour : son centre), `slant_m`, `ground_m`, `altitude_m` (médiane sur ± 12 pings ; null : fond non trouvé), `height_m` (h × ombre / (distance + ombre)), `shadow_m`, `log_position`, `simulated`, `upper_m`, `lower_m`, `outline` (avec un contour : `length_m`, `width_m` du plus petit rectangle, `heading_deg` de la longueur, `area_m2`) ; rien n'est gardé ; `invalid` : contour mal formé. `error` `pending` : navigation de la session en lecture (redemander) ; `invalid` : ombre de l'autre bord. Lecture libre (T19e) |
| `contact_save` | ceux de `contact_measure`, plus `kind` (`wreck`, `rock`, `structure`, `other`), `label` (vide : « Contact n »), `note`, `length_m`, `width_m` (plus de 0 et au plus 1 000 m, ou null) | `contact_save` : `contact` (champs de `contact_list`) ; gardé dans `<session>/contacts/contacts.json` et `<id>.png`, envoyé à BathyView (contrat C2 `contacts`), `contacts_changed` poussé. Appareil appairé (T19e) |
| `contact_delete` | `session`, `id` | `contact_delete` ; retiré du fichier, message `delete` à BathyView, `contacts_changed` poussé. Appareil appairé (T19e) |
| `contact_ready` | — | `contact_ready` : cette page veut les demandes de la carte (`contact_request`). Appareil appairé (T19k) |
| `contact_request_take` | `id` (de `contact_request` ou de l'adresse `#contact=<id>`) | `contact_request_take` : `session`, `passes` : [`log`, `file`, `channel`, `chan`, `t_log_us`, `y_m`, `slant_m`, `distance_m`, `simulated`], le plus proche d'abord ; `not_found` : expirée (5 min), remplacée ou déjà ouverte ailleurs. Appareil appairé (T19k) |
| `targets_find` | `session`, `log` (journal relu, jamais un sonar en direct), `mode` (`careful` : « Prudente », `sensitive` : « Sensible »), `from` (0, puis `next`) | `targets_find` : `next`, `total` (pings latéraux cherchés, en tout ; égaux : fini), `simulated`, `targets` : [`log`, `channel`, `chan`, `t_log_us`, `t0_us`, `t1_us`, `slant_m`, `ground_m`, `shadow_start_m`, `shadow_end_m`, `pings`], sans les objets écartés ni ceux déjà devenus des contacts ; rien n'est gardé. 1 000 pings par demande. Lecture libre (T19k, A-VALIDER Q72 d à g) |
| `target_dismiss` | `session`, `log`, `t0_us`, `t1_us`, `slant_m` | `target_dismiss` ; gardé dans `<session>/contacts/suggestions.json` : objet plus proposé (même journal, même bord, moins de 3 s et 3 m d'écart). Appareil appairé (T19k) |
| `seabed_state` | `session` | `seabed_state` : `running`, `percent`, `error`, `simulated`, `classes` (nombre demandé), `logs`, `skipped` : [`log`, `code` (`coarse`, `no_data`, `error`), `text`, `sample_m`], `layers` : [`id`, `label`, `source` (`sidescan`, `sounder`), `log_files`, `undetermined`, `classes` : [`name`, `color`, `level_db`, `area_m2`, `texture` (`smooth`, `medium`, `strong` ; vide : non mesurée)], `warnings` : [`code` (`jump`, `deep`, `uniform` : classes très proches, `depths` : profondeur très variable), `t_us`, `log` (vide : tous les journaux de la couche)]]. Lecture libre (T19i, A-VALIDER Q73) |
| `seabed_run` | `session`, `logs` (1 à 64 journaux relus), `classes` (2 à 6) | comme `seabed_state`, calcul lancé en tâche de fond ; `busy` : un calcul est en cours. Le résultat remplace le précédent. Appareil appairé (T19i) |
| `seabed_rename` | `session`, `layer` (`id`), `names` | comme `seabed_state` ; noms gardés avec le résultat et envoyés à BathyView. Appareil appairé (T19i) |
| `export_list` | `session` (absent ou vide : la plus récente) | `export_list` : `sessions`, `session`, `simulated`, `items` : [`product` (`soundings`, `mosaic`, `contacts_gpx`, `contacts_geojson`, `classes_tif`, `classes_csv`, `recipes`, `csb`), `log` (journal relu, vide : la session), `available`, `reason` (pourquoi il manque)]. Lecture libre (T19h, A-VALIDER Q71) |
| `csb_settings` | — | `csb_settings` : `csb` (`organization`, `email`, `prefix`, `vessel_type`, `vessel_length_m` (0 : inconnue), `sounder_make`, `sounder_model`, `vessel_name`, `vessel_id`), `missing` (champs à remplir avant un export). Appareil appairé. Ces réglages ne sont ni dans `config`, ni dans le brut (T19h) |
| `csb_save` | `csb` (mêmes champs) | `csb_save` : comme `csb_settings` ; `error` `invalid` avec `errors`. Gardé dans `hydrobridge.json`. Appareil appairé (T19h) |
| `csb_export` | `session`, `from_us`, `to_us` (ou null), `form` (`geojson`, `csv`), `accept_cc0` (vrai, sinon `invalid`) | `csb_export` : `simulated`, `written`, `rejected`, `doubtful`, `interpolated`, `dead_reckoning`, `files` : [`name`, `url`] ; adresses à ticket, valables 2 min ; rien n'est écrit sur le disque ni envoyé ailleurs. Appareil appairé (T19h) |
| `signalk_access` | `connection` : connexion Signal K enregistrée | `signalk_access_ok` : `connection` ; la demande suit son cours (`state.signalk_access`) (A-VALIDER Q45 c) |

`set_config` : réglages vérifiés en entier (comme au lancement) ; refusés ⇒ `error` `invalid` avec `errors` (liste
de messages) et rien ne change. Acceptés ⇒ fichier réécrit d'un coup ; langue appliquée tout de suite ; adresse et
port de la page au prochain lancement ; connexions (dont la variante de `$PASHR`, le format et la latence
`latency_s`), sondeurs (dont leur position par rapport au GNSS et leur latence `latency_s`, T10 : 0 à 5 s, refusée
au-delà), cap / assiette / pilonnement, renvoi, brut, lots, dossier des données ou session
simulée changés pendant un enregistrement ⇒ session fermée et nouvelle session ouverte (Q23). Puis `config`
(sans `data_dir`) aux abonnés de `config`. Refusés aussi (T09, A-VALIDER Q36) : `pashr` sur une connexion NMEA 2000,
adresse de sondeur NMEA 2000 hors de 0 à 251 (ou écrite autrement qu'en chiffres sans zéro devant), choix de phrases
du renvoi (`forward.filters`) pour une connexion NMEA 2000 (jamais renvoyée).

Sonar au protocole Ping (T19c, A-VALIDER Q59) : `"format": "ping1d"` (Blue Robotics Ping 1D) ou `"omniscan450"`
(Cerulean Omniscan 450 SS), `kind` `serial`, `udp` ou `tcp` comme une connexion NMEA 0183 ; pas de `pashr` ; jamais
renvoyé vers OpenCPN (choix de phrases du renvoi refusé) ; rien n'est émis vers l'appareil (il doit déjà diffuser ses
pings, comme HydroSim). Page : formats « Sonar — Ping 1D (protocole Ping) » et « Sonar — Omniscan 450 SS (protocole
Ping) », transport proposé au choix du format : UDP 9090 (Ping 1D), TCP 51200 (Omniscan), ports du set de HydroSim.

Connexion SocketCAN (T13, A-VALIDER Q43 ; **Linux seulement**) : `"kind": "socketcan"`, `interface` (`can0` par
défaut ; 1 à 15 lettres, chiffres, « _ », « - », « . ») ; pas de `format` (refusé, format imposé : NMEA 2000), ni
`port`, ni `pashr` ; `interface` refusée pour un autre type ; jamais renvoyée vers OpenCPN (Q43 d). Le bus est monté
par le système (`ip link set can0 up type can bitrate 250000`) ; HydroBridge n'émet jamais rien dessus. Interface
absente ou arrêtée : motif « port absent », détail « interface can0 absente ou arrêtée (ip link set can0 up type
can bitrate 250000) ». Hors de Linux : un fichier qui en contient une est accepté, la connexion reste « perdue »,
motif « réglage refusé », détail « SocketCAN n'existe que sous Linux ». Page : type « SocketCAN (Linux) » proposé
seulement quand l'état dit `socketcan` vrai (ou si la connexion en est déjà une), champ « Interface ». Sondeurs,
appareils vus, sources ignorées et état : comme une connexion NMEA 2000 (`can/35`).

Connexion Signal K (T12, A-VALIDER Q42) : `"kind": "signalk"`, `address` (hôte du serveur, obligatoire), `port`
(3000 par défaut) ; pas de `format` (refusé), ni `pashr` ; jamais renvoyée vers OpenCPN (choix de phrases du
renvoi refusé). Lecture anonyme : le serveur doit l'autoriser (signalk-server : *Security* → *Allow Readonly
Access*) ; sinon motif « accès refusé » et détail qui le dit. Serveur arrêté ou mauvais port (connexions TCP et
Signal K) : motif « connexion refusée », détail « aucun serveur n'écoute sur ce port : serveur arrêté ou mauvais
port » (délai de connexion 3 s). Sources ignorées (A-VALIDER Q42 c bis 3, toutes
connexions) : `connections[].ignore`, liste de noms — émetteur NMEA 0183 (`GP`, adresse entière d'une phrase
propriétaire : `PASHR`), adresse NMEA 2000 (`35`), `$source` Signal K (`n2k.c078880010efade2`) ; absente : aucune.
Sur la page : éditeur de la connexion, liste des sources vues (onglet État) avec une case « Ignorer » chacune ;
une source ignorée mais pas vue reste dans la liste (« non vue »). Conseils pour signalk-server : ne pas classer
les sources dans *Priorities* (HydroBridge lit chaque source et choisit lui-même), laisser *No correction* dans
les positions d'antenne GNSS (*Preferences*) ; une source qui arrive aussi par une connexion directe peut être
ignorée d'un côté.

**Serveur Signal K et dorsale NMEA 2000 lus ensemble** (A-VALIDER Q44 c ; vérifié par l'essai `hydrobridge_cli`
« Signal K + dorsale », capture T12) : une connexion Signal K et une connexion NMEA 2000 directe (passerelle ou
SocketCAN) sur la même dorsale. Le serveur publie chaque appareil NMEA 2000 sous `n2k.<NAME>` ; pour ne pas le
lire deux fois, l'ignorer sur la connexion Signal K et le garder sur la connexion directe (date de réception sans
les arrêts du serveur, pilonnement que signalk-server ne convertit pas) :
```
"connections": [
  {"name": "sk", "kind": "signalk", "address": "192.168.1.20", "ignore": ["n2k.c0789100e82c18d6", "n2k.c078880010efade2"]},
  {"name": "n2k", "kind": "tcp", "address": "192.168.1.30", "port": 1457, "format": "yd_raw"}]
```
Les sources NMEA 0183 du serveur (`sonde0183.SD`…) restent lues par Signal K. Pas de choix automatique : HydroBridge
n'émet rien sur la dorsale et ne peut pas demander les NAME des appareils ; il ne les connaîtrait qu'au gré des
annonces, parfois en cours de session.

Section `gnss` (T11, A-VALIDER Q39 b ; **fichier seulement**, aucun champ sur la page) : `dr_max_s` (durée d'estime
après laquelle les sondes passent « rejetées », 10 s par défaut, 0 à 60) et `k` (croissance de `thu` pendant
l'estime, 0,05 par défaut, 0 à 1) ; refusés hors bornes ; enregistrés dans le brut, relus par `rejeu` ; changés
pendant un enregistrement ⇒ nouvelle session (comme les autres réglages de la recette).

Section `tvu` (recette 0.9, A-VALIDER Q41 b ; **fichier seulement**, aucun champ sur la page) : incertitude verticale
de chaque sonde, écarts-types — `a_m` (sondeur, 0,10 m, 0 à 5), `b` (sondeur, part proportionnelle à la profondeur,
0,005, 0 à 0,1), `draft_m` (immersion, 0,05 m, 0 à 2), `heave_m` (pilonnement appliqué, 0,05 m, 0 à 2),
`heave_missing_m` (pilonnement non appliqué, forfait, 0,25 m, 0 à 5). Par sondeur, facultatif :
`sounders[].tvu` {`a_m`, `b`, `draft_m`} (valeurs absentes : celles de la section). La page renvoie le
`sounders[].tvu` qu'elle a reçu sans le montrer. Refusés hors bornes ; enregistrés dans le brut, relus par `rejeu` ;
changés pendant un enregistrement ⇒ nouvelle session. Règle : contrat C2 § 2 bis.

**`error`** (format du contrat C2) : `code` parmi `refused` (non appairé, code faux, autre site), `busy` (trop de
codes faux), `invalid` (type inconnu, réglages refusés : `errors`), `failed` (commande acceptée mais impossible :
port occupé, disque…) ; `message` dans la langue de l'appareil (`set_language`), sinon celle du service. Les
détails des couches basses (détail d'une connexion perdue, erreur d'enregistrement, demande d'accès Signal K) sont
gardés sous forme de modèle français et traduits au moment de les montrer (`io/Message.h`), donc eux aussi dans la
langue de l'appareil. Restent tels quels : le texte venu d'une bibliothèque après « : » (CivetWeb, MCAP : en
anglais), un nom de fichier ou d'hôte, et le message du système pour un code rare (dans la langue du système si
elle n'a pas celle de l'appareil ; code toujours donné).

**Jeton d'accès Signal K** (A-VALIDER Q45 c) : `signalk_access` envoie au serveur de la connexion une demande
d'accès d'appareil (`POST /signalk/v1/access/requests`, `clientId` `hydrobridge-<identifiant anonyme de
l'installation>`, `description` « HydroBridge », `permissions` « readonly ») puis suit la demande toutes les 2 s
(`GET /signalk/v1/requests/<id>`) jusqu'à la réponse de l'administrateur du serveur (*Security → Access
Requests*), 15 min au plus. Accordé : jeton écrit dans `hydrobridge.json` (`connections[].token`) et donné à la
connexion, qui se rouvre avec lui sans changer de session (adresse du flux `…&token=<jeton>`). Le jeton n'est
jamais dans le brut, l'état, le journal ni la configuration envoyée aux pages (`"token_set": true` à la place) ;
`set_config` sans `token` garde celui de la connexion de même nom, hôte et port ; `"token": ""` l'efface ; un
jeton obtenu ailleurs peut être écrit à la main dans le fichier. Jeton refusé (expiré, révoqué) : motif « accès
refusé », détail qui conseille de redemander l'accès.

Registre des **écrans** (T14g, A-VALIDER Q48 b 2, Q51 i, Q52 g) : `displays` : [`name` (1 à 40 caractères
imprimables, unique), `sounder` (facultatif : clé du sondeur par lequel l'écran envoie sa profondeur ; sa connexion
doit exister), `offset_m` [avant, tribord, dessous] (facultatif, −50 à 50 m), `transducer_depth_m` (facultatif, 0
à 50 m)] ; valeur absente (ou `null`) = inconnue ; clé écrite seulement s'il y a des écrans. Changés pendant un
enregistrement : **pas** de nouvelle session (seule la commande `sonar` s'en sert).

Erreurs de l'échogramme : `invalid` (session ou journal inconnus, demande incomplète), `failed` (journal
introuvable, empreinte différente de celle de la recette, illisible).

## 3. Messages poussés

- **`state`** (abonnés `state`, toutes les secondes et après chaque commande) :
  `hb_version`, `host` (identifiant anonyme), `language` (du service), `recording`, `session` (en cours ou dernière),
  `signalk_access` (A-VALIDER Q45 c : [`connection`, `state` : `pending` | `granted` | `denied` | `failed`,
  `detail`]),
  `session_start` (µs UTC), `now` (heure du service, µs UTC : durée juste même si l'horloge de l'appareil est fausse), `simulated`, `network_next_launch`, `socketcan` (T13 : SocketCAN possible sur cette machine, Linux), `error`
  (dernière erreur du service) ;
  `raw` : `files_closed`, `bytes` (dossier de la session), `free_bytes` (place libre, −1 inconnue) ;
  `sources` : `name`, `transport`, `state` (`waiting` | `active` | `lost`), `open`, `reason` (motif de la perte,
  traduit), `detail`, `sentences` (unités reçues : phrases, lignes ou trames de la passerelle), `bytes`,
  `bad_checksum`, `discarded_bytes`, `cut`, `losses`, `gnss_marks`, depuis T09b `format` (`nmea0183`, `yd_raw`…) et
  `forwarded` (`false` pour une connexion NMEA 2000 : jamais renvoyée vers OpenCPN, A-VALIDER Q36 d) ; connexion
  NMEA 2000 seulement, `n2k` : `messages` (messages complets), `incomplete` (fast-packets écartés), `unreadable`
  (unités illisibles, sommes NGT-1 fausses), `devices` (appareils vus sur la dorsale, par adresse croissante :
  `address`, `model` (PGN 126996, vide s'il n'est pas encore reçu), `simulated`, `moved_from` (adresse précédente
  du même NAME 60928 pendant la session, ou `null`), `pgns` : [`pgn`, `count`]) ; connexion NMEA 0183 (T12),
  `emitters` : émetteurs vus (`emitter` : `GP`, `PASHR`… ; `sentences` : [`sentence`, `count`] ; 64 émetteurs et
  32 phrases chacun au plus) ; connexion Signal K (T12), `signalk` : `server` (nom et version du hello),
  `unreadable` (messages illisibles), `sources` : [`source` (`$source`), `origin` (`PGN 128267`, `DPT`… : dernière
  vue), `paths` : [`path`, `count`]] ; `forwarded` `false` ; sonar au protocole Ping (T19c), `ping` : `frames`,
  `bad_checksum`, `bad_length`, `lost_bytes`, `resyncs`, `cut`, `unknown` (messages non interprétés), `unreadable`,
  `echo_pings`, `echo_no_bottom` (Ping 1D), `side_pings`, `side_incomplete` (Omniscan), `simulated` (l'appareil
  annonce des données simulées), `text` (dernier `ascii_text`), `device` (`type`, `revision`, `firmware`, ou `null`),
  `protocol` (version, ou `null`), `last_distance_m` (`null` sans fond), `last_confidence`, `last_range_m`,
  `last_side_samples`, `messages` : [`id`, `name` (`null` si non interprété), `count`] ; pour ces connexions,
  `sentences` = trames, `bad_checksum` = trames à somme fausse, `discarded_bytes` = octets perdus, `cut` = trames
  coupées ; `forwarded` `false` ;
  `forward` : `enabled`, `destination`, `open`, `sent`, `filtered`, `bad_checksum`, `dropped`, `send_errors`,
  `last_error` ; `live` : `clients`, `soundings`, `batches`, `streams` (`id`, `sensor`, `rate_hz`, `simulated`,
  `order_refused`), `journal` (fichier en cours), `nav` (T08, recette 0.2) : `heading`, `attitude`, `heave` —
  chacun `connection`, `sentence` (`HDT`, `THS`, `HDG`, `PASHR`, `XDR`, `COG` ; depuis T09 `PGN 127250`,
  `PGN 127257`, `PGN 127252`), `variant`, `rate_hz`, `address` (T09b : adresse NMEA 2000 de l'appareil, `null` en
  NMEA 0183), ou `null` —
  et `pashr_variant_missing` ;
  depuis T10b (A-VALIDER Q37 b, c, e), dans `live` :
  `clock` (horloge de la recette) : `reference` (`gnss` : heure GNSS par le modèle d'horloge ; `system` : heure de
  l'ordinateur, aucune heure GNSS reçue), `connection` (connexion de la source, `null` sans heure GNSS), `device`
  (émetteur NMEA 0183 ou adresse NMEA 2000), `sentence` (dernier repère : `GPZDA`, `GPRMC`, `PGN 126992`,
  `PGN 129029`), `pc_minus_gnss_s` (écart de l'horloge de l'ordinateur sur l'heure GNSS, `null` sans heure GNSS),
  `last_mark_age_s` (âge du dernier repère, `null`), `marks`, `rejected` (repères pris, écartés), `system_time`
  (sondes datées à l'heure de l'ordinateur), `jumps` (sauts de l'horloge GNSS : `utc_us`, `step_s`,
  `source_changed`) ;
  `latency_s` (latences appliquées par la recette de la session, réglages `latency_s` ou `rejeu --latence`) :
  `sounders` (clé du sondeur → s), `connections` (connexion → s) ; une latence nulle n'y figure pas ;
  `path_offsets` (écart mesuré entre deux sondeurs, contrat C2 § 3 bis ; information, jamais appliqué ; liste vide
  tant que rien n'est sûr) : `ahead`, `behind` (clés des sondeurs : `ahead` reçoit une même profondeur `offset_s`
  avant `behind`), `offset_s` (≥ 0), `at` (µs UTC de la mesure, fin de sa fenêtre de 120 s), `points` (points de
  grille de 0,1 s comparés), `residual_m` (écart résiduel), `signal_m` (variation du fond dans la fenêtre) ;
  depuis T11b (A-VALIDER Q39 f), dans `live` :
  `gnss` (récepteur suivi par la recette, `null` tant qu'aucune position n'est reçue) : `receiver` (« n2k/10 »,
  « gnss0183/GP » : connexion/adresse ou émetteur), `connection`, `device` (adresse NMEA 2000 ou émetteur NMEA 0183),
  `model` (modèle de l'appareil NMEA 2000 par le PGN 126996, vide sinon), `sentence` (dernier message de position :
  `PGN 129029`, `PGN 129025`, `GGA`, `RMC`), `fix` (code du contrat C2 § 2 bis ; 6 pendant une estime), `valid`,
  `satellites` (utilisés, `null` inconnu), `hdop` (`null` inconnu), `receivers` (récepteurs vus), `dr` (`null` sans
  estime, sinon `by` : `receiver` | `hydrobridge`, `since` : µs UTC du début, `age_s` ; estime de HydroBridge
  seulement : `cog_deg`, `speed_ms`), `dr_max_s` (estime au-delà de laquelle les sondes sont rejetées),
  `discarded` (positions écartées depuis le début de la session : `jumps` sauts, `frozen` périodes de position figée),
  `switches` (changements de récepteur).
- **`log`** (abonnés `state`) : `t` (µs UTC), `level` (`info` | `warning` | `error`), `text`.
- **`cursor`** (abonnés `cursor`, T16) : message du contrat C2 § 4.3 (curseur posé par une autre page ou demandé
  par la carte de BathyView par `cursor_at`, ou `clear`) ; dernier curseur envoyé à l'abonnement, après `status`.
- **`config`** (abonnés `config`, après `set_config`) : `config` sans `data_dir`.

- **`contact_request`** (T19k, pages qui ont envoyé `contact_ready`) : `id`, `pages` ; contact demandé depuis la carte.
  Une seule page : elle ouvre sa fenêtre ; plusieurs : bandeau « Ouvrir / Ignorer ». **`contact_request_end`** : `id` ouvert
  ailleurs ou remplacé, bandeau retiré.
- **`seabed_changed`** (T19i, abonnés à « state ») : classes de fond calculées ou renommées ; la page relit `seabed_state`.
- **`contacts_changed`** (T19e, abonnés à « state ») : un contact a été ajouté, modifié, supprimé ou a reçu sa
  vignette ; la page relit la liste (`contact_list`).

## 4. Sans enregistrement

Le service reste joignable sans enregistrer : `status.state` = `idle`, `status.session` = la dernière session (ses
sondes restent servies par `fetch` et `resume` jusqu'au prochain enregistrement). Un nouvel enregistrement est une
nouvelle session (contrat C2 : BathyView change de session à réception du `status`).

## 5. Page web (T05b)

Servie sur la même adresse : `GET /` (ou `/index.html`), `/style.css`, `/app.js` (fichiers de
`apps/hydrobridge/web/`, compilés dans l'exécutable) et `/lang.json?lang=en|ru` (`{"language":"<langue du
service>","table":"en|ru","t":{français: traduction}}` ; anglais sans `lang` ; clé `contexte|texte` quand un même
mot a deux traductions). Langue de la page (A-VALIDER Q45 b) : choisie dans la barre du haut (Français, English,
Русский) et retenue par le navigateur, sinon langue du navigateur si HydroBridge la connaît, sinon celle du
service ; donnée au service par `set_language`. Mode nuit (A-VALIDER Q45 a) : bouton « Nuit » de la barre du haut,
rouge sur noir, retenu par le navigateur. Bloc « Jeton d'accès » dans l'éditeur d'une connexion Signal K (Q45 c) :
« présent » ou « aucun : lecture anonyme », bouton « Demander l'accès » (connexion enregistrée seulement) et état
de la demande. **Contacts** (T19e) : `GET /contacts.gpx?session=<dossier>[&lang=fr|en|ru]` (GPX 1.1 de tous les contacts de
la session, nom précédé de « SIMULATION » pour un contact simulé ; 404 session inconnue) et
`GET /contact.png?session=…&id=…` (vignette ; 404 absente), lecture libre. **Échogramme** (T14g) : `GET /echogram.png?session=…&log=…&ch=<voie>&t0=<µs>&t1=<µs>&w=<1 à
4096>&h=<1 à 4096>&top=<m>&bottom=<m>[&pal=gray|amber|night][&lines=0|1]` (heures du journal ; latéral : `top`
négatif = bâbord) : PNG indexé 8 bits (253 couleurs, palette rendue par HydroBridge) ; 400 demande invalide ou voie
absente, 404 session ou journal inconnu ou introuvable, 500 image impossible (texte du motif) ; images gardées en
mémoire (32 Mio, 8 journaux ouverts). `&auto=1` (T19j, échelle automatique) : `top` et `bottom` ignorés, ordonnées
des pings de [`t0`, `t1`] (sinon de la voie entière ; sondeur depuis 0 m au moins) ; ordonnées de l'image (avec ou
sans `auto`) dans l'en-tête `X-Echo-Range: <top> <bottom>` (m, point décimal) de la réponse. Autre chemin : 404 ;
autre méthode que `GET` / `HEAD` : 405. En-têtes : `Content-Security-Policy` (rien d'extérieur : scripts, styles
et connexions vers HydroBridge seulement ; aucun cadre), `Referrer-Policy: no-referrer`, `Cache-Control: no-store`,
`X-Content-Type-Options: nosniff`. Carte *Direct* (T11b, A-VALIDER Q39 f), sous la ligne « Horloge » : une ligne
GNSS (« GNSS : HS75 (n2k, PGN 129029) — RTK fixe, 18 satellites, HDOP 0,7 — 2 récepteurs » ; à l'estime :
« GNSS : HS75 (n2k) — à l'estime du récepteur depuis 12 s (sondes rejetées après 10 s) » ou « GNSS : aucun fix
depuis 4 s — estime de HydroBridge (route 87°, 3,1 m/s) », en couleur d'alerte), puis « Positions écartées : 2 sauts,
1 position figée » seulement s'il y en a. Onglet ouvert par l'adresse : `#status`, `#echogram`, `#settings`, `#devices`. Onglet « Échogramme » (T14g,
A-VALIDER Q52) : session et journal, palette (ambre, gris ; nuit suivie), bandes par voie, barre de temps,
glisser, molette ou pincement, flèches, clic = curseur. Curseur partagé (T16, A-VALIDER Q53) : la page s'abonne à
« cursor » ; un curseur demandé depuis la carte de BathyView (`origin` `map`) est suivi si l'onglet est ouvert
(session et journal choisis, vue centrée sur le ping, largeur gardée, ligne « Carte » avec la distance au point
choisi), sinon gardé pour la prochaine ouverture de l'onglet ; les curseurs posés par les autres pages sont ignorés ;
bouton « Retirer le curseur » (`cursor_clear`). Le jeton
d'appairage est gardé dans le stockage local du navigateur (propre à l'adresse de HydroBridge).

**Exports** (T19h, A-VALIDER Q71) : `GET /export?session=<dossier>&product=<produit>[&log=<journal>][&from=<µs>][&to=<µs>]
[&rejected=1][&lang=fr|en|ru]`, produits de `export_list` sauf `csb` ; lecture libre. Nom du fichier dans
`Content-Disposition` ; sondes : `X-Export-Count: <écrites> <rejetées laissées>`. Refus : 400 (demande mal formée) ou 404
(produit absent, inconnu), raison en texte, sans chemin de la machine. `GET /export/csb?ticket=<t>&file=<n>` : fichiers
préparés par `csb_export`.
