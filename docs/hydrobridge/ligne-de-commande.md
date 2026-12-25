# HydroBridge — ligne de commande

*English: [`command-line.md`](command-line.md).*

Version du 2026-12-07 (consigne T06, A-VALIDER Q28). Les commandes sont dans le même programme que le service :
`hydrobridge` sans commande lance le service ; `hydrobridge <commande>` fait un travail puis s'arrête. Les noms
français et anglais sont acceptés (`rejeu` / `replay`, `--sortie` / `--output`…). Codes de sortie : **0** réussi,
**1** échec (message sur la sortie d'erreur), **2** commande ou option mal écrite.

```powershell
hydrobridge --aide                 # liste des commandes
hydrobridge rejeu --aide           # détail d'une commande
hydrobridge info <…> --langue en   # langue : --langue, sinon celle de la configuration, sinon celle du système
```

Une **session** est un dossier de `Documents\HydroBridge\` (`~/HydroBridge/` sous Linux) : un ou plusieurs
fichiers bruts `.hbr.mcap` et le journal de sondes `.hbj` (avec `_2.hbj`, `_3.hbj`… si un sondeur est apparu en
cours de route). Le brut n'est **jamais modifié** par ces commandes.

## `info` — décrire une session

```powershell
hydrobridge info "$env:USERPROFILE\Documents\HydroBridge\2026-11-30_1828_213f4876"
hydrobridge info …\20261130_182825_213f4876_001.hbr.mcap      # un brut (et les autres fichiers de sa session)
hydrobridge info …\2026-11-30_1828_213f4876.hbj --json         # un journal, sortie JSON (clés anglaises)
```

- **Brut** : session, version de HydroBridge, identifiant anonyme de l'installation, **SIMULATION** le cas échéant,
  début, fin et durée, fichiers (taille, *complet* ou *coupé (arrêt brutal)*), connexions (transport, nombre de
  messages, première et dernière heure), navire enregistré (immersion et position de chaque sondeur par rapport
  au GNSS ; cap, assiette et pilonnement « automatique » ou « ne pas corriger » ; variante de `$PASHR` des
  connexions), repères d'horloge, **horloge** (T10 : `GNSS (n2k, PGN126992) — ordinateur +2.10 s — saut de -2.00 s
  à …`, repères de `/hb/clock` passés dans le modèle de la recette 0.4, ou `ordinateur (aucune heure GNSS reçue)`),
  **latences** réglées (`n2k/35 0.20 s · sonde0183/SD 0.20 s · n2k (navigation) 0.05 s`), **qualité GNSS** (T11b,
  A-VALIDER Q39 f ; la recette de la session rejoue le brut, sans écrire de journal) : temps passé par code `fix`
  (`GNSS : autonome 38 s, RTK fixe 2 min 47 s, RTK flottant 10 s, estime 10 s`), périodes d'estime
  (`estime du récepteur gnss0183/GP : … → … (9 s)`, `estime de HydroBridge (depuis n2k/10) : … → … (6 s)`),
  positions écartées (`1 saut, 1 position figée`) et changements de récepteur (heure, de → vers), événements (début et fin
  de session, pertes et retours de source, réglages
  changés, notes). Connexion NMEA 2000 (T09) : encodage (`n2k-ydraw`, `n2k-actisense-ascii`, `n2k-actisense-ngt1`),
  messages complets, fast-packets incomplets, unités illisibles, et **appareils vus** (adresse, modèle donné par
  le PGN 126996, « simulé », PGN reçus et leur nombre). Sonar au protocole Ping (T19c, encodages `ping-1d`,
  `ping-omniscan450`) : flux du canal relu par le décodeur du direct (`sonar ping (Ping 1D) : 243 trames, 0 sommes
  fausses, 0 octets perdus, 0 resynchronisations, 0 trames coupées, 0 messages inconnus`), pings (`120 pings de
  sondeur, dont 120 avec profil, 0 sans fond` ou `60 pings latéraux (deux bords), 0 incomplets`), texte annoncé par
  l'appareil et `SIMULATION : l'appareil annonce des données simulées` (HydroSim).
- **Journal** : format, référence des profondeurs, recette, nombre de sondes par état (valides, douteuses,
  rejetées, interpolées), à l'estime, rejouées, sondes par flux (sondeur) avec leur période, emprise et
  profondeurs extrêmes.
- Un dossier de session montre le brut, le journal du direct et, s'il existe, celui de `rejeu\`.
- Un brut abîmé (somme de contrôle fausse) est **refusé** ; un brut coupé par un arrêt brutal est lu.

## `rejeu` — recalculer les sondes à partir du brut

```powershell
hydrobridge rejeu <dossier de session>                          # nouveau journal dans <session>\rejeu\
hydrobridge rejeu <dossier de session> --sortie D:\essais\r1    # ailleurs
hydrobridge rejeu <dossier de session> --remplacer              # remplace le journal déjà rejoué
```

Les phrases du brut (NMEA 0183, et NMEA 2000 des passerelles : recette 0.3) passent, à leur **heure de réception enregistrée**, dans la recette « direct » (celle du
service) avec les **réglages du navire enregistrés dans le brut** (immersion et position des sondeurs, cap,
assiette, pilonnement, variante de `$PASHR` : corrections navire, recette 0.2) ; un brut enregistré avant ces
réglages est rejoué sans décalage ni assiette. Le résultat affiche aussi les sondes sans cap, sans assiette ou
sans pilonnement, les messages NMEA 2000 lus (fast-packets incomplets, illisibles), les sonars au protocole Ping relus (T19c : mêmes lignes « sonar … » que `info`,
mêmes trames, sommes fausses, octets perdus et pings qu'en direct ; leurs pings ne donnent pas encore de sondes,
T19d), et prévient si des `$PASHR` sont arrivées d'une connexion sans variante réglée (pilonnement
écarté, phrases gardées dans le brut). Recette 0.4 (T10) : il montre l'**horloge** comme `info`, les **latences**
enregistrées, et compte les sondes datées à l'heure de l'ordinateur (aucune heure GNSS), les mesures datées à leur
réception (heure GNSS en désaccord avec l'horloge, pendant un saut) et les mesures écartées (instant antérieur à la
précédente). Le modèle d'horloge est causal : le rejeu redonne exactement le direct (A-VALIDER Q37 d). Depuis
T10b, il donne aussi l'**écart mesuré entre deux chemins** d'un même transducteur (par exemple
`écart entre chemins : n2k/35 en avance de 0.18 s sur sonde0183/SD (mesuré à …)` : le DST810 reçu en NMEA 2000
arrive 0,18 s plus tôt qu'en NMEA 0183 ; contrat C2 § 3 bis ; information seulement, à 0,04 s près environ). Recette 0.6 (T11) : les réglages de l'estime
(`gnss.dr_max_s`, `gnss.k` de `hydrobridge.json`) sont relus dans le brut ; choix du récepteur, contrôles des
positions (saut, position figée, géométrie faible) et estime de HydroBridge redonnent exactement le direct (contrat
C2 § 2 bis). Recette 0.7 (T11b) : `thu` de chaque sonde (contrat C2 § 2 bis), et la **qualité GNSS** comme `info`
(temps par code `fix`, périodes d'estime, positions écartées, changements de récepteur). `info --json` : objet
`gnss` (`fix_s` : code → s ; `dead_reckoning` : `by`, `receiver`, `start_ns`, `end_ns` ; `discarded` : `jumps`,
`frozen` ; `switches` : `t_ns`, `from`, `to`). Recette 0.8 (A-VALIDER Q40 a) : RTK fixe 0,10 m et `thu` + vitesse × 0,02 s. Recette 0.9 (A-VALIDER Q41) :
`tvu` de chaque sonde (contrat C2 § 2 bis), réglages `tvu` de `hydrobridge.json` relus dans le brut. Recette 0.10
(A-VALIDER Q42) : connexions Signal K (canal `signalk-delta` du brut relu comme en direct), sources ignorées
(`ignore`) relues dans le brut. SocketCAN (T13, A-VALIDER Q43) : canal `n2k-socketcan` relu comme une passerelle
NMEA 2000, sur toute machine (le rejeu n'ouvre pas le bus). Le
résultat est un nouveau journal `.hbj`,
de même nom que celui du direct, dont les sondes portent la marque **« rejeu »** (données simulées : toujours
marquées). Sur une session complète, ce sont les mêmes sondes que celles du direct ; c'est la base du
post-traitement (autres recettes plus tard). Un journal de la même session déjà présent dans le dossier de sortie
n'est remplacé qu'avec `--remplacer`.

### Retrouver le sens du pilonnement : `--pashr`

```powershell
hydrobridge rejeu <dossier de session> --sortie <session>\rejeu_novatel --pashr gnss=novatel
```

`--pashr <connexion>=<variante>` remplace, **pour ce rejeu seulement**, la variante de `$PASHR` enregistrée pour
cette connexion (`novatel`, `sbg` ou `sbg_wassp` : sens du pilonnement ; répétable, une connexion à la fois). Les
phrases `$PASHR` sont toujours dans le brut, même sans variante réglée pendant la sortie : comparer deux rejeux
(`info`, ou BathyView) montre la variante qui annule la houle. Le journal rejoué porte la variante dans sa recette
(identifiant différent de celui du direct si elle change). Valable aussi avec `--servir`.

### Essayer une latence : `--latence`

```powershell
hydrobridge rejeu <dossier de session> --sortie <session>\rejeu_latence --latence n2k/35=0.05
hydrobridge rejeu <dossier de session> --sortie <session>\rejeu_latence --latence n2k=0,1 --latence nmea/SD=0.2
```

`--latence <clé>=<secondes>` remplace, **pour ce rejeu seulement**, la latence enregistrée (A-VALIDER Q38 b) :
clé d'un sondeur (`n2k/35`, `nmea/SD` : temps entre la mesure et sa réception) ou d'une connexion seule (`n2k` :
cap, assiette, pilonnement et repères d'horloge de cette connexion, sauf ses sondeurs) ; de 0 à 5 s (virgule ou
point) ; répétable, une clé à la fois. La ligne `latences` du résultat montre celles appliquées ; le journal rejoué
les porte dans sa recette (identifiant différent de celui du direct) ; `info` montre toujours celles du brut. Utile
pour régler une latence à partir de l'écart mesuré entre deux chemins, puis la reporter dans les réglages du
sondeur pour les sorties suivantes. Valable aussi avec `--servir`.

### Revoir une sortie dans OpenCPN sans bateau : `--servir`

```powershell
hydrobridge rejeu <dossier de session> --servir                 # au rythme d'origine
hydrobridge rejeu <dossier de session> --servir --vitesse 4     # 4 fois plus vite (0,1 à 100)
```

HydroBridge sert la session rejouée **comme le direct** : BathyView (onglet *Direct*, réglé sur cette machine)
reçoit les sondes, et la navigation est renvoyée vers OpenCPN (le bateau suit sa route sur la carte). Réseau
(adresse, port 10120) et renvoi (adresse, port 10111) sont ceux du fichier de configuration (`--config` pour en
donner un autre) ; toutes les phrases du brut sont renvoyées. Le service ne doit pas tourner en même temps (même
port). Arrêt à la fin de la session, ou par **Ctrl+C**. Rien n'est écrit dans le dossier de la session (journal
temporaire, effacé à la fin) ; la session servie a son propre identifiant et l'état `replay`.

**Mosaïques du sonar latéral** (T14e) : celles que `sonar --mosaique` a écrites dans le dossier `sonar` de la
session (recette de la même session, empreinte du GeoTIFF vérifiée) sont annoncées au départ, puis envoyées en
tuiles à BathyView **une fois les sondes rejouées**, avant la fin de session ; BathyView les range dans sa base
d'imagerie (source « Direct » de la session, marquée SIMULATION si besoin). Aucune option à donner.

```
mosaïque servie après le rejeu : Sonar0001.mosaique.tif, 126 tuiles au niveau 20 (3.56 Mio compressés)
…
rejeu servi terminé : … sondes, … phrases renvoyées vers OpenCPN
tuiles envoyées : 2 messages, 126 tuiles, 3729379 octets compressés
```

**Sondes des journaux d'écran** (T14f) : les journaux `.sondes.hbj` écrits par `sonar --sondes` sont servis de même,
une fois la session rejouée, comme des flux de plus (attributs de fond compris).

### Mosaïque du sonar latéral en direct : `--sonar` (T19b)

```powershell
hydrobridge rejeu <dossier de session> --servir --sonar <journal.sl2>                 # au rythme d'origine
hydrobridge rejeu <dossier de session> --servir --vitesse 4 --sonar <journal.sl2>     # 4 fois plus vite
```

`--sonar <journal>` relit un journal d'écran (`.sl2`, `.sl3`, Humminbird `.DAT`, Garmin `.RSD`) ou de sonar latéral (XTF, EdgeTech JSF) **ping par ping au rythme du rejeu servi** et construit
sa mosaïque du sonar latéral **en direct** : BathyView la voit se dessiner pendant le rejeu, comme pendant un levé.
Chaque ping part à son heure GNSS (heure du journal recalée : recette « sonar » du journal reprise si
`sonar` l'a déjà écrite, sinon recalage calculé au départ, rien n'est écrit) et il est placé avec la **navigation
de HydroBridge** (piste tirée du brut, cap, roulis, tangage, bras de levier de la recette, sinon de l'écran ou du
sondeur du registre). Calcul de `libs/sonar` (A-VALIDER Q56) : égalisation sur les 150 pings passés, un ping apparaît
13 pings après sa réception ; contraste figé sur les 300 premiers pings (rien n'est envoyé avant : 1 min à 5 pings/s) ;
tuiles changées envoyées au plus une fois par seconde. La mosaïque en direct est **provisoire** : si `sonar
--mosaique` a déjà calculé la mosaïque de ce journal, elle est envoyée à la fin et la remplace dans BathyView (même
produit, autre version). Répétable, un journal à la fois. Rien n'est écrit dans le dossier de la session.

```
relecture du brut de la session a5075218-… (1 fichiers bruts)…
rejeu servi de la session a5075218-… (×4) : session servie deb72436-…
BathyView : HydroBridge sur cette machine, port 10120
mosaïque servie après le rejeu : hds_SIMULATION.mosaique.tif, 126 tuiles au niveau 20 (3.56 Mio compressés)
  elle remplacera la mosaïque en direct du même journal
mosaïque en direct du journal hds.sl2, envoyée en tuiles pendant le rejeu
  recalage repris de la recette …\session\sonar\hds_SIMULATION.sonar.json
  recalage : route (positions du journal)
  heure GNSS = heure du journal +0.195 s, dérive non mesurée
  mosaïque : navigation de HydroBridge, bras de levier avant -3.50 m, tribord -0.40 m, bas +3.70 m (recette du journal)
SIMULATION : données simulées (HydroSim)
…
mosaïque en direct hds.sl2 : 2125 pings placés sur 2125, 345 messages, 2491 tuiles (58.47 Mio compressés), compression 2.7 ms par tuile
```

Le service (`hydrobridge` sans commande) fait de même pour la dernière session : une mosaïque ou des sondes
calculées pendant ou après l'enregistrement sont envoyées dès qu'elles sont écrites (dossier relu toutes les 5 s). Moment de l'envoi, forme
et nom de la source dans BathyView : A-VALIDER **Q50** (recommandations appliquées en attendant la réponse).

## `export` — sondes en CSV

```powershell
hydrobridge export <dossier de session>                         # <journal>.csv à côté du journal
hydrobridge export …\rejeu\2026-11-30_1828_213f4876.hbj --sortie D:\levés\sortie1.csv
hydrobridge export <dossier de session> --rejetees              # garde aussi les sondes rejetées
```

- Virgule, point décimal, une ligne d'entête, une sonde par ligne, **triées par heure** ; champ vide = inconnu ;
  les sondes rejetées sont laissées de côté sauf `--rejetees` (les douteuses restent : colonne `quality`).
- **Session simulée** : le nom du fichier finit toujours par `_SIMULATION` (`sortie1_SIMULATION.csv`), colonne
  `simulated` = 1 : la marque reste visible une fois le fichier importé.
- Un fichier existant n'est remplacé qu'avec `--remplacer`.
- `--debut 2026-12-23T14:05 --fin 2026-12-23T15:00` : intervalle UTC, l'une des bornes ou les deux (`--fin` sans
  secondes : toute la minute) ; l'intervalle est ajouté au nom du fichier.

| Colonne | Contenu |
|---|---|
| `time_utc` | heure de la sonde, ISO 8601 UTC à la µs (`2026-11-30T18:28:31.250000Z`) |
| `lat`, `lon` | position de la sonde, degrés WGS84 |
| `z_m` | profondeur (m, positive vers le bas) |
| `zref` | référence : `surface` (sous la surface, sans marée) ou nom du zéro |
| `quality` | `valid`, `doubtful`, `rejected`, `interpolated` |
| `simulated`, `dead_reckoning` | 1 / 0 : donnée simulée, position à l'estime |
| `fix` | qualité de la position (contrat C2 § 2 bis) |
| `tvu_m` | incertitude verticale (m, 95 % ; contrat C2 § 2 bis ; recette 0.9, A-VALIDER Q41) |
| `stream` | flux (un par sondeur et par phrase) |
| `chan`, `f_khz`, `bi_db`, `e1`, `e2` | voie, fréquence, attributs de fond (sondeurs qui les donnent) |
| `thu_m` | incertitude horizontale (m, 95 % ; contrat C2 § 2 bis ; A-VALIDER Q40 b) |

**Import dans BathyView** : *Importer* → *Colonnes* : **Format personnalisé** → *Format…* : 1 ligne d'entête,
séparateur virgule, point décimal, **X = colonne 3**, **Y = colonne 2**, **Z = colonne 4**, **date = colonne 1** ;
*Valeurs Z* : profondeurs positives vers le bas ; *Référence verticale* : surface (sans marée) tant que les sondes ne
sont pas réduites.

### `export --produit` — exports pour la recherche (T19h, A-VALIDER Q71)

```powershell
hydrobridge export <dossier de session> --produit contacts-geojson              # écrit dans le dossier de la session
hydrobridge export <dossier de session> --produit recettes --sortie D:\levés\exports
hydrobridge export <dossier de session> --produit csb --cc0 --debut 2026-12-23T14:05
```

Mêmes fichiers que l'onglet « Exports » de la page. **HydroBridge n'envoie rien** : il écrit des fichiers.

| Produit | Fichier | Intervalle |
|---|---|---|
| `sondes` (par défaut) | CSV ci-dessus, à côté du journal ou à `--sortie <fichier.csv>` | oui |
| `sondes-journaux` | `<session>_<journal>_sondes.csv` : un par journal d'écran relu avec `--sondes` | oui |
| `mosaiques` | `<session>_<journal>_mosaique.tif` : un GeoTIFF par journal relu avec `--mosaique` | non |
| `contacts-gpx` | `<session>_contacts.gpx` : un point par contact, dimensions et contour dans la description | oui |
| `contacts-geojson` | `<session>_contacts.geojson` (RFC 7946) : par contact un `Point` et, s'il a un contour, un `Polygon` de même `id` (`part` = `point` / `outline`) ; `kind`, `label`, `note`, `length_m`, `width_m`, `height_m`, `time_utc`, `session`, `simulated` | oui |
| `classes-tif`, `classes-csv` | classes de fond (`sonar --classes`) : GeoTIFF des numéros de classe et légende CSV (`class,name,level_db,area_m2`) | non |
| `recettes` | `<session>_recettes.json` (`hydrobridge-recipes/1`) : recette et capteurs de chaque journal de sondes, réglages de l'enregistrement, recettes des journaux sonar ; ni chemin de la machine, ni jeton, ni adresse de connexion | non |
| `csb` | `<session>_csb.geojson`, ou avec `--csv` `<session>_csb.csv` et `<session>_csb.json` | oui |

- Pour tous les produits sauf `sondes`, `--sortie` est un **dossier**.
- Session simulée : `_SIMULATION` au bout de chaque nom, et la marque dans chaque fichier (la mosaïque GeoTIFF ne la
  porte que dans son nom).
- Contour qui se croise (tracé à main levée) : mêmes sommets, parcours remis dans un ordre sans croisement, pour un
  polygone valide dans un SIG. Le GPX garde le tracé d'origine.
- **CSB de l'OHI** (schéma 3.1.0, révision 2024-04) : sondes `valid` et non à l'estime seulement, sous la surface de
  l'eau ; les autres sont comptées et affichées. Les sondes rejetées dans BathyView y figurent quand même. `--cc0`
  obligatoire : vous acceptez que ces données soient versées au domaine public (CC0 1.0) si vous les transmettez.
  Organisme, adresse de contact et préfixe : bloc « CSB de l'OHI » de la page, gardés dans `hydrobridge.json`
  (section `csb`, `--config` s'il est ailleurs), jamais dans le brut. Identifiant du bateau : tiré au hasard une fois,
  gardé dans `csb-vessel.json` à côté de la configuration. Session simulée : valeurs d'essai, « SIMULATED DATA - DO NOT
  SUBMIT », ni nom ni MMSI. Le fichier montre où et quand le bateau a navigué : `--debut` et `--fin` permettent
  d'écarter le port.

Relecture sans HydroBridge : `python tools\check_data_exports.py <dossier>`.

## `sonar` — recaler l'heure d'un journal d'écran (T14c), mosaïque du sonar latéral (T14d), sondes (T14f)

```powershell
hydrobridge sonar <dossier de session> D:\levés\Sonar0001.sl2               # recette dans <session>\sonar
hydrobridge sonar <dossier de session> Sonar0001.sl2 Sonar0002.sl3          # plusieurs journaux
hydrobridge sonar <dossier de session> Sonar0001.sl2 --decalage -3,5        # décalage connu, imposé
hydrobridge sonar <dossier de session> D:\levés\R00012.DAT                  # Humminbird (dossier R00012 à côté)
hydrobridge sonar <dossier de session> D:\levés\Sonar001.RSD                # Garmin
hydrobridge sonar <dossier de session> D:\levés\Ligne001.xtf --mosaique     # XTF (ou EdgeTech .jsf)
```

Journaux lus (T19f) : Lowrance, Simrad, B&G (`.sl2`, `.sl3`) ; **Humminbird** (9xx, Helix, Solix, Onix) : on
donne le fichier `.DAT`, le dossier du même nom (pings `B000.SON` à `B004.SON` et leurs index `.IDX`) doit être
à côté ; **Garmin** `.RSD` (sommes de contrôle vérifiées). Recette, mosaïque, sondes et échogramme sont les mêmes
pour tous ; l'empreinte et la taille de la recette d'un journal Humminbird couvrent tous ses fichiers. Un journal
incomplet est signalé par des lignes « remarque : … » (bord latéral absent, index différent, lecture arrêtée avant
la fin du fichier et pourquoi).

Journaux de sonar latéral de levé (T19g) : **XTF** (`.xtf`) et **EdgeTech JSF** (`.jsf`). Recalage par la route et
mosaïque comme pour les écrans ; ni sondes ni attributs de fond (ces fichiers donnent la hauteur du poisson
au-dessus du fond, pas une profondeur). La paire latérale de plus basse fréquence fait la mosaïque. Poisson remorqué :
le « layback » n'est pas appliqué ; la mosaïque par la navigation de HydroBridge place le sonar au bras de levier fixe
de `--levier` (juste pour un sonar de coque). Ces fichiers donnent la position du **capteur** (A-VALIDER Q63 b) : le
recalage par la route prend la position du **navire** quand le fichier la donne (XTF ; JSF sans le drapeau « position
interpolée », dont la position est la dernière reçue par le logiciel d'acquisition) ; sinon (JSF avec ce drapeau, XTF
sans position du navire), il compare la position du capteur à la piste de HydroBridge portée au transducteur par le bras de levier
(`--levier`, sinon l'écran du registre ; `--levier` s'emploie donc aussi sans `--mosaique`) ; sans bras de levier connu,
le recalage est fait et la commande avertit « positions du capteur : recalage décalé du bras de levier ; donner
--levier ». Le bras de levier du recalage est gardé dans la recette (`options.sensor_lever_arm_m`).

L'écran enregistre ses journaux avec **sa** montre ; la commande cherche
de combien elle s'écarte de l'heure GNSS de la session enregistrée par HydroBridge, pour placer plus tard chaque
ping avec la navigation de HydroBridge (cap, assiette, pilonnement, bras de levier : mosaïque T14d). Le **journal
et le brut ne sont jamais modifiés** : le résultat est écrit dans une **recette « sonar »**
`<session>\sonar\<journal>.sonar.json` (`…_SIMULATION.sonar.json` pour une session simulée).

Méthodes, dans l'ordre (A-VALIDER Q46 g) :

1. **profondeurs** : celles du journal comparées à celles d'un sondeur du brut — l'écran qui envoie sa profondeur
   sur le NMEA (meilleur cas : même transducteur) ; un sondeur placé ailleurs donne des fenêtres en désaccord et
   est écarté ;
2. **route** : positions du journal (GPS que l'écran a enregistré) comparées à la navigation de HydroBridge ;
3. **heure du journal** telle quelle, si le navire n'a pas assez bougé pour mesurer mieux et que les positions du
   journal sont à moins de 10 m de la navigation (avertissement) ;
4. sinon **repli** : navigation du journal, avec un avertissement (aucune donnée de la session à l'heure du journal,
   fond plat et navire immobile…).

`--decalage <s>` impose le décalage (heure GNSS = heure du journal + s) : les méthodes sont tout de même essayées,
avec un avertissement si la mesure s'en écarte de plus de 0,1 s (ou de son incertitude). Profondeurs et route
retenues toutes deux mais en désaccord : avertissement (GPS de l'écran en retard ou loin de l'antenne ?).

Le décalage est mesuré par fenêtres de 30 s ; la droite qui passe au mieux par les fenêtres donne le décalage et la
**dérive** de la montre de l'écran (gardée seulement si elle se distingue du bruit, sinon « dérive non mesurée »).
**Qualité** : incertitude à 95 % de l'heure recalée aux deux bouts du journal, et écart des fenêtres à la droite.
Une méthode est retenue si l'incertitude est d'au plus 0,2 s et l'écart des fenêtres d'au plus 0,1 s
(A-VALIDER Q47).

```
journal Sonar0001.sl2 : SL2, voie 0, 1200 pings, 2026-11-26 10:00:00 UTC → 2026-11-26 10:03:59 UTC (heure du journal)
  recalage : profondeurs du sondeur n2k/2
  heure GNSS = heure du journal +0.118 s, dérive non mesurée
  qualité : ± 0.042 s (95 %), 8 fenêtres de 30 s, 1146 pings, écart des fenêtres 0.068 s
  essai profondeurs n2k/2 : retenu, +0.118 s ± 0.042 s
  essai profondeurs n2k/35 : écarté, fenêtres en désaccord (autre transducteur ou autre GPS ?) ; …
  essai route : retenu, +0.138 s ± 0.004 s
  recette : …\sonar\Sonar0001.sonar.json
```

Recette (JSON, clés anglaises, sans heure d'écriture : deux passages donnent le même fichier) : `format`
`hydrobridge-sonar/1`, versions, session, fichiers bruts et recette « direct », journal (`file`, `size`, `sha256`,
`format`, `channel`, `pings`, `date_known`, `start_utc`, `end_utc`), piste de navigation (`step_s` 0,1, `points`),
recalage (`method` : `depth`, `track`, `log_time`, `forced` ou `log_nav` ; `source`, `hb_navigation`,
`origin_log_us`, `offset_s`, `drift_ppm`, `drift_known`, `u95_s`, `scatter_s`, `windows`, `pings`, `warnings`,
`trials`) et réglages. Heure GNSS d'un ping = heure du journal + `offset_s` + `drift_ppm` × 10⁻⁶ × (heure du
journal − origine). Une recette existante n'est remplacée qu'avec `--remplacer`. Code de sortie 0 même en repli ;
1 si un journal est illisible.

### Mosaïque du sonar latéral : `--mosaique` (T14d)

```powershell
hydrobridge sonar <dossier de session> Sonar0001.sl2 --mosaique                       # bras de levier du registre
hydrobridge sonar <dossier de session> Sonar0001.sl2 --mosaique --levier "-3,5;-0,4;3,7"
hydrobridge sonar <dossier de session> Sonar0001.sl2 --mosaique --pixel 0,25 --remplacer
```

Place chaque ping de la voie de sonar latéral du journal avec la **navigation de HydroBridge** à l'heure recalée :
position de la piste (point de position GNSS), **cap compas** (sinon route), **roulis et tangage**, **bras de
levier** du transducteur de l'écran ; fond supposé plat (distance au sol tirée de la portée oblique et de la
hauteur d'eau, colonne d'eau écartée), comme la mosaïque de BathyView. Le résultat est un **GeoTIFF**
`<session>\sonar\<journal>[_SIMULATION].mosaique.tif`, à côté de la recette : niveaux de gris 8 bits (étirement de
la mosaïque ramené à 1 – 255, 0 = sans donnée), emprise en degrés WGS84 (EPSG:4326) ; BathyView l'importe comme
toute imagerie. La recette reçoit un objet `mosaic` (fichier, empreinte, navigation, bras de levier et sa source,
pas, pings placés, emprise).

- **Recalage** : celui de la recette déjà écrite pour ce journal (vérifiée : même session, même journal) ; sans
  recette, il est fait au passage ; `--remplacer` le refait et remplace recette et mosaïque.
- **Bras de levier** (avant, tribord, bas ; m ; par rapport au point de position GNSS de la session) :
  `--levier "a;t;b"` (virgule décimale) ou `--levier a,t,b` (point décimal) ; sinon celui de l'**écran du
  registre** (T14g, voir plus bas) ; sinon celui du sondeur du registre dont les profondeurs ont servi au recalage
  (l'écran qui envoie sa profondeur : même transducteur) ; sinon nul, avec un avertissement (A-VALIDER Q48 d).
- **Pas** : automatique (portée / 400, de 0,1 à 1 m, élargi si la mosaïque dépasserait 25 millions de pixels) ;
  `--pixel <m>` l'impose (0,02 à 10 m).
- **Repli** (recalage impossible, A-VALIDER Q46 g) : navigation du journal, décalage antenne / sonde estimé sur les
  lignes de sens opposés comme dans BathyView, avec un avertissement.

```
  mosaïque du sonar latéral…
  mosaïque : navigation de HydroBridge, bras de levier avant -3.50 m, tribord -0.40 m, bas +3.70 m (option --levier)
  mosaïque : 2125 pings placés sur 2125, pixel 0.10 m, 4729 × 1678 pixels, route 1.31 km
  mosaïque : …\sonar\Sonar0001.mosaique.tif
  recette : …\sonar\Sonar0001.sonar.json
```

Une mosaïque existante n'est remplacée qu'avec `--remplacer` ; `--pixel` ne s'emploie qu'avec `--mosaique` ;
`--levier` sert à la mosaïque, aux sondes et au recalage des journaux XTF et JSF. Forme de la commande, réglage du bras de levier, pas et noms de fichiers : A-VALIDER **Q48**
(recommandations appliquées en attendant la réponse).

### Sondes et attributs de fond : `--sondes` (T14f)

```powershell
hydrobridge sonar <dossier de session> Sonar0001.sl2 --sondes                         # bras de levier du registre
hydrobridge sonar <dossier de session> Sonar0001.sl2 --mosaique --sondes --levier "-3,5;-0,4;3,7"
hydrobridge sonar <dossier de session> Sonar0001.sl2 --sondes --remplacer
```

Fait une sonde de chaque ping des voies **primaire** et **DownScan** du journal : profondeur de l'écran, plus
l'immersion du transducteur du sondeur du registre qui a servi au recalage, corrigée du bras de levier tourné par
l'assiette et du pilonnement (même règle que la recette « direct ») ; position de l'empreinte par la **navigation de
HydroBridge** à l'heure recalée et le bras de levier (même réglage que `--mosaique`). Chaque sonde porte les
**attributs de fond** lus sur l'image du ping (`libs/sonar`) : `bi` (intensité, dB), `e1` (1er écho), `e2`
(2e écho, seulement quand il est dans l'échelle) ; DownScan : `bi` seul. Une pente des attributs selon la profondeur
n'est corrigée que si elle est significative (étape `depth_slope` de la recette). Valeurs **relatives**, à comparer
pour un même sondeur et une même voie.

Le résultat est un journal `<session>\sonar\<journal>[_SIMULATION].sondes.hbj` (contrat C2 § 6 ; un flux par voie,
capteur `<journal>/<voie>`), relu par `tools/hbj.py` et importé par BathyView, qui en fait les couches
« Intensité du fond » et « Dureté du fond ». La recette reçoit un objet `soundings` (fichier, empreinte,
navigation, bras de levier, immersion, méthode, fenêtres, pente par voie). Le service et `rejeu --servir` envoient
ces sondes à BathyView comme des flux de la session, sans option.

- **Immersion** (T14g) : `--immersion <m>` (0 à 50, virgule ou point ; avec `--sondes` seulement), sinon celle de
  l'écran du registre, sinon celle du sondeur du registre qui a servi au recalage. **Inconnue** : profondeurs sous
  le transducteur, sondes marquées douteuses, avec un avertissement.
- **Repli** (recalage impossible) : position du journal, avec un avertissement.
- Un journal de sondes existant n'est remplacé qu'avec `--remplacer` (nouveaux identifiants de flux : BathyView
  remplace ses couches). `--mosaique` et `--sondes` peuvent aller ensemble ; une recette reprise garde ce qui a déjà
  été calculé.

```
  sondes et attributs de fond…
  sondes : navigation de HydroBridge, bras de levier avant -3.50 m, tribord -0.40 m, bas +3.70 m (sondeur n2k/2 du registre)
  sondes : immersion du transducteur 0.50 m (sondeur n2k/2 du registre), sous la surface
  sondes voie 0 (200 kHz) : 615 sondes, … avec attributs de fond ; fond lu sur l'image : … en désaccord avec l'écran, … sans saut net
  normalisation selon la profondeur, voie 0 (référence … m) : bi non significative (…), rien de corrigé ; …
  sondes : …\sonar\Sonar0001_SIMULATION.sondes.hbj
```

Forme de la commande, noms, textes et couches de BathyView : A-VALIDER **Q51** (recommandations acceptées).

### Écran du registre : `--ecran`, `--config` (T14g)

```powershell
hydrobridge sonar <dossier de session> Sonar0001.sl2 --sondes                              # écran lié au sondeur du recalage
hydrobridge sonar <dossier de session> Sonar0001.sl2 --sondes --ecran "HDS 12" --immersion 0,45
```

Les **écrans** se règlent dans la page web (Réglages, section « Écrans ») : nom, sondeur par lequel l'écran envoie
sa profondeur (facultatif), immersion et bras de levier de son transducteur (case vide : inconnu). `sonar` prend
l'écran donné par `--ecran <nom>` (avec `--mosaique` ou `--sondes`), sinon celui lié au sondeur du recalage, sinon
le seul écran du registre ; les écrans sont lus dans le registre du brut de la session, sinon dans le fichier de
configuration (`--config <fichier>`, sinon celui de cette machine). Un écran sans valeur reprend celles du sondeur
du recalage. La sortie dit d'où vient chaque valeur :

```
  écran du registre : HDS 12 (fichier de configuration)
  sondes : navigation de HydroBridge, bras de levier avant -3.40 m, tribord -0.40 m, bas +3.60 m (écran HDS 12 du registre)
  sondes : immersion du transducteur 0.45 m (option --immersion), sous la surface
```

La recette (version 0.4) garde l'écran (`display`), la source de chaque valeur et le chemin du journal
(`log.path`), pour la page « Échogramme ». A-VALIDER **Q52**.

### Classes de fond : `--classes` (T19i)

```powershell
hydrobridge sonar <dossier de session> Ligne1.sl3 Ligne2.sl3 --classes 4
hydrobridge export <dossier de session> --produit classes-tif      # ou classes-csv (légende)
```

Classe le fond en 2 à 6 classes d'après la force de l'écho et, au latéral, la texture, en mailles de 5 m. Les journaux de même appareil, fréquence et
portée sont classés ensemble ; les autres ont chacun leurs classes, **non comparables**. Un nouveau calcul remplace le
précédent. Les noms se donnent dans la page web (« Échogramme », « Nature du fond »).

⚠️ **Classes d'écho, non vérifiées : ce n'est pas une nature de fond.** À confirmer par un prélèvement ou une image. Essayé
sur des journaux **simulés seulement**. À savoir :
- fonds à des profondeurs très différentes : classes peu sûres (67 % de mailles justes de 6 à 20 m) ;
- fond uniforme : découpé quand même ; des classes séparées de quelques dixièmes de dB ne veulent rien dire ;
- ces deux cas donnent un avertissement, d'après des seuils réglés sur des données simulées ;
- réglage de l'écran changé pendant le levé : signalé, jamais corrigé.
