# Données des essais de HydroBridge

**Données simulées** (HydroSim), publiables. Aucune donnée réelle (`DATAtest`) dans ce dossier. Fichiers gardés
octet pour octet (`.gitattributes`).

## `set_t04.json` : set HydroSim de T04

Tiré de `HydroSim\sets\essai_pilote_gnss.json` (même navire, trajectoire et environnement), réduit à deux
appareils et deux sorties en mémoire :

| Sortie | Appareil | Phrases |
|---|---|---|
| `gnss0183` | compas satellitaire HS75 (RTK) | `GPRMC`, `GPGGA`, `GPZDA` à 1 Hz, `$PHBSIM` |
| `sonde0183` | sondeur DST810 | `SDDPT`, `SDDBT` à 2 Hz, `$PHBSIM` |

Défauts programmés : trames abîmées sur `sonde0183` (probabilité 5 % : somme fausse, caractère changé, ligne
tronquée), sortie `sonde0183` coupée de 60 à 100 s, GNSS à l'estime de 120 à 150 s (`RMC` de statut `V`),
horloge du GNSS décalée de +2 s à 200 s. Départ 2026-11-26 10:00:00 UTC, graine 2026.

## `hydrosim_nmea0183.tsv` : capture rejouée par l'essai `hydrobridge_nmea`

240 s simulées de ce set, 1962 phrases (961 `gnss0183`, 1001 `sonde0183` dont 36 à somme fausse ; 450 heures
GNSS attendues : 240 `ZDA`, 210 `RMC` de statut `A`). Format décrit en tête de `tools/make_nmea_capture.py`.
Fabriquée sans rien modifier ni écrire dans le dossier de HydroSim :

```powershell
cd D:\Bathymetry\Projets\OpenBathy
..\HydroSim\.venv\Scripts\python.exe tools\make_nmea_capture.py --hydrosim ..\HydroSim          # écrit
..\HydroSim\.venv\Scripts\python.exe tools\make_nmea_capture.py --hydrosim ..\HydroSim --check  # vérifie
```

Session HydroSim figée (`t04ref00`) : la capture est reproduite à l'identique.

## `hydrosim_c2_attendu.tsv` : sondes attendues de la recette « direct » (essai `hydrobridge_ws`)

379 sondes (données simulées) calculées à partir de la capture ci-dessus par `tools/c2_expected.py`,
indépendamment du code C++ (chemin `DPT`, `z` = profondeur + décalage, position interpolée, états et estime du
contrat C2 § 2 bis). Temps en secondes simulées ; colonne `v` : vitesse de l'interpolation, qui fixe la
tolérance de position de l'essai. Reproduite à l'identique (essai `hydrobridge_c2_attendu`) :

```powershell
python tools\c2_expected.py           # écrit
python tools\c2_expected.py --check   # vérifie
```

## `set_t08.json`, `set_t08_xdr.json` : sets HydroSim de T08 (corrections navire)

Celui de T04 (navire, trajectoire, environnement, sondeur, défauts programmés), HydroSim **v0.9.2** ;
`simulation.truth_nav_rate_hz` = 10. Géométrie : transducteur [1,5 ; 0,3 ; 1,0], point de position GNSS
[0,5 ; 0 ; −2,8] ⇒ décalage du sondeur par rapport au GNSS [1,0 ; 0,3 ; 3,8] m (avant, tribord, dessous),
immersion statique 0,6 m (flottaison 0,4 m).

| Set | Appareil de `gnss0183` | Phrases |
|---|---|---|
| `set_t08.json` | centrale SBG Ellipse-D (Marine), fiche `sbg_ellipse_d_marine` (cap 0,2°, attitude 0,05°, pilonnement 0,05 m, fix 4, position 0,02 m) | `GPRMC`, `GPGGA`, `GPZDA` à 1 Hz ; `GPHDT`, `$PASHR` (variante `sbg` : pilonnement positif vers le bas) à 10 Hz |
| `set_t08_xdr.json` | HS75 de T04 (complément HydroSim : le HS75 réel n'a pas de NMEA 0183) | `GPRMC`, `GPGGA`, `GPZDA` à 1 Hz ; `GPTHS`, `YXXDR` (`PTCH`, `ROLL`) à 10 Hz ; pas de pilonnement |

## `hydrosim_nmea0183_t08.tsv`, `hydrosim_nmea0183_t08_xdr.tsv`, `hydrosim_verite_t08.tsv`

Captures de ces sets, même format que celle de T04 (version de HydroSim dans l'entête) : 300 s, 8502 phrases
(7201 `gnss0183`, 1301 `sonde0183` dont 36 à somme fausse), session figée `T08` ; 120 s, 3282 phrases, session
`T08X`. `hydrosim_verite_t08.tsv` : vérité terrain de la capture T08 (`truth_depth.csv` de HydroSim réduit, 520
pings : position et immersion vraies du transducteur, empreinte de l'axe incliné du faisceau, portée mesurée,
attitude et pilonnement vrais), copiée du dossier d'exécution avant sa suppression.

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"; $d = "tests\hydrobridge\data"
& $py tools\make_nmea_capture.py --hydrosim ..\HydroSim --set $d\set_t08.json --session T08 --duree 300 `
  --out $d\hydrosim_nmea0183_t08.tsv --verite $d\hydrosim_verite_t08.tsv          # écrit (--check : vérifie)
& $py tools\make_nmea_capture.py --hydrosim ..\HydroSim --set $d\set_t08_xdr.json --session T08X --duree 120 `
  --out $d\hydrosim_nmea0183_t08_xdr.tsv
```

## `hydrosim_c2_attendu_t08.tsv`, `hydrosim_c2_attendu_t08_xdr.tsv` : sondes attendues de la recette 0.2

499 et 154 sondes calculées par `tools/c2_expected.py --cas t08` / `--cas t08_xdr`, indépendamment du code C++
(corrections navire : règles en tête du script). Ligne `# reglages` : fragment de `hydrobridge.json` (décalage,
immersion, variante de `$PASHR`) relu par l'essai C++ `hydrobridge_recette_t08*`, qui fait passer la capture dans
la recette et compare les sondes. Essais Python : `hydrobridge_c2_attendu_t08*` (reproduits) et
`hydrobridge_verite_t08` (écarts à la vérité avant / après corrections, seuils et raisons : `THRESHOLDS` du
script ; mesuré : horizontal 1,24 → 0,15 m, travers 0,34 → 0,02 m, vertical 0,18 → 0,07 m en moyenne
quadratique ; restent la latence du GNSS, 0,05 s × 3 m/s le long de la route, et l'enfoncement dynamique de
HydroSim, 0,05 m, non corrigés en V1).

```powershell
py -3 tools\c2_expected.py --cas t08                                               # écrit (--check : vérifie)
py -3 tools\c2_expected.py --cas t08 --verite tests\hydrobridge\data\hydrosim_verite_t08.tsv
```

## `set_t09.json` : set HydroSim de T09 (NMEA 2000 par passerelle)

Le set de `set_t08_xdr.json` sur une dorsale NMEA 2000 (`networks` : `n2k`), lue par **trois passerelles** qui
portent les mêmes mesures : sorties `yd` (Yacht Devices RAW), `ascii` (Actisense N2K ASCII), `ngt1` (Actisense
NGT-1, binaire), plus la sortie NMEA 0183 `sonde0183`.

| Appareil (adresse) | PGN |
|---|---|
| HS75 (10) | 129029, 126992, 127257 à 1 Hz ; 129026 à 4 Hz ; 129025, 127250, 127252 à 10 Hz ; 60928, 126996 ; latence 0,05 s. 127252 (pilonnement) : complément d'essai, le HS75 réel n'en a pas |
| DST810 (35) | 128267 à 5 Hz ; 60928, 126996 ; et `SDDPT` / `SDDBT` à 2 Hz sur `sonde0183` |

Défaut : estime du GNSS (`gnss_dr`) de 60 s à 90 s.

## `hydrosim_n2k_t09.tsv`, `hydrosim_verite_t09.tsv`

Capture de ce set, 120 s, session figée `T09` (HydroSim v0.9.2) : 5044 écritures par passerelle (mêmes messages
par les trois : 5044), 601 phrases `sonde0183`. Colonnes `somme` et `gnss_utc_ns` : « - » pour les passerelles.
Sortie `ngt1` : octets binaires échappés (`\xNN`). `hydrosim_verite_t09.tsv` : vérité terrain (comme T08).

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"; $d = "tests\hydrobridge\data"
& $py tools\make_nmea_capture.py --hydrosim ..\HydroSim --set $d\set_t09.json --session T09 --duree 120 `
  --out $d\hydrosim_n2k_t09.tsv --verite $d\hydrosim_verite_t09.tsv               # écrit (--check : vérifie)
```

## `hydrosim_c2_attendu_t09.tsv`, `hydrosim_n2k_decode_t09.tsv` : recette 0.3 et valeurs décodées attendues

Calculés par `tools/n2k_expected.py`, indépendamment du code C++ (lecture des trois passerelles, réassemblage
fast-packet, champs canboat, recette 0.3 : règles en tête du script). `hydrosim_c2_attendu_t09.tsv` : 840 sondes
(600 PGN 128267 du sondeur `n2k/35`, 240 `DPT` de `sonde0183/SD`), 7e colonne = sondeur ; ligne `# reglages` relue
par les essais C++ `hydrobridge_recette_t09_yd`, `_ascii`, `_ngt1` (mêmes sondes par les trois passerelles).
`hydrosim_n2k_decode_t09.tsv` : valeurs décodées des 30 premières secondes de la passerelle `yd`, comparées une à
une par `hydrobridge_n2k`. Essais Python : `hydrobridge_n2k_attendu` (trois passerelles identiques, fichiers
reproduits) et `hydrobridge_verite_t09` (écarts à la vérité, moyenne quadratique / maximum : horizontal 0,18 /
0,27 m, travers 0,03 / 0,09 m, vertical 0,06 / 0,14 m).

```powershell
py -3 tools\n2k_expected.py                                                        # écrit (--check : vérifie)
py -3 tools\n2k_expected.py --verite tests\hydrobridge\data\hydrosim_verite_t09.tsv
```

## `set_t10.json` : set HydroSim de T10 (horloge et latences)

Celui de T09 avec, pour éprouver le modèle d'horloge et les latences (recette « direct » 0.4) : gigue de latence
(`lag_jitter_s` : DST810 0,2 ± 0,02 s en NMEA 2000 et en NMEA 0183, HS75 0,05 ± 0,005 s) ; horloge du HS75 décalée
de +0,25 s et dérivant de 50 ppm (`clock` : heure écrite dans 129029 et 126992) ; **saut de −2 s** de cette horloge
à 110 s (`clock_shift`) ; HS75 coupé de 30 à 36 s (`device_off` : GNSS absent puis revenu) ; estime de 60 à 90 s.
127257 (assiette) à 10 Hz au lieu de 1 Hz : complément d'essai (avec la gigue, deux mesures à 1 Hz sont souvent
espacées de plus de 1 s et ne sont pas interpolées, règle de la recette 0.2 ; le roulis ne serait pas corrigé).

## `hydrosim_n2k_t10.tsv`, `hydrosim_verite_t10.tsv`, `hydrosim_c2_attendu_t10.tsv`

Capture de ce set, 150 s, session figée `T10` (HydroSim v0.9.2), et sa vérité terrain ; sondes attendues de la
recette 0.4 calculées par `tools/t10_expected.py`, indépendamment du code C++ (règles en tête du script ; horloge du
PC de l'essai à +2,1 s et 30 ppm ; latences réglées : sondeurs 0,2 s, connexion `n2k` 0,05 s). Temps des sondes au
µs, à l'heure GNSS. Essais : `hydrobridge_recette_t10_yd`, `_ascii`, `_ngt1` (C++ = calcul indépendant par les trois
passerelles), `hydrobridge_t10_compteurs_*` (horloge, saut, écart PC − GNSS et compteurs identiques),
`hydrobridge_t10_attendu` (reproduit), `hydrobridge_verite_t10` (avant / après : le long de la route 0,46 → 0,08 m,
heure 2,9 → 0,02 s par rapport à l'heure GNSS vraie de la mesure ; seuils et raisons : `THRESHOLDS` du script),
`hydrobridge_cli` (20 premières secondes au rythme réel par le service, horloge du PC décalée : sondes à l'heure GNSS,
rejeu = direct, `info`).

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"; $d = "tests\hydrobridge\data"
& $py tools\make_nmea_capture.py --hydrosim ..\HydroSim --set $d\set_t10.json --session T10 --duree 150 `
  --out $d\hydrosim_n2k_t10.tsv --verite $d\hydrosim_verite_t10.tsv               # écrit (--check : vérifie)
py -3 tools\t10_expected.py                                                        # écrit (--check : vérifie)
py -3 tools\t10_expected.py --verite $d\hydrosim_verite_t10.tsv
```

## `set_t10b.json` : set HydroSim de T10b (assiette à 1 Hz, écart entre deux chemins)

Celui de T10 avec deux changements (consigne T10b, A-VALIDER Q38) : **127257 (assiette) à 1 Hz**, cadence du manuel
du HS75 (avec la gigue de latence, deux mesures sont souvent espacées de plus de 1 s : écart d'interpolation de la
recette 0.5) ; **DST810 à 0,05 s ± 0,01 s en NMEA 2000** et toujours 0,2 s ± 0,02 s en NMEA 0183 (écart vrai de
0,15 s entre les deux chemins). Défauts, horloge du HS75 et reste du set : comme T10. Nom du set sans accent (il
part dans `$PHBSIM`, en ASCII).

## `hydrosim_n2k_t10b.tsv`, `hydrosim_verite_t10b.tsv`, `hydrosim_c2_attendu_t10b.tsv`

Capture de ce set, 150 s, session figée `T10B` (HydroSim v0.9.2), et sa vérité terrain ; sondes attendues de la
recette 0.5 calculées par `tools/t10_expected.py --cas t10b` (latences réglées : sondeur `n2k/35` 0,05 s,
`sonde0183/SD` 0,2 s, connexion `n2k` 0,05 s ; ligne `# ecart_chemins` : écart mesuré entre les deux chemins).
Essais : `hydrobridge_recette_t10b_yd`, `_ascii`, `_ngt1` (C++ = calcul indépendant), `hydrobridge_t10b_compteurs_*`
(horloge, compteurs, écart entre chemins à 2 ms près), `hydrobridge_t10b_attendu` (reproduit),
`hydrobridge_verite_t10b` (avant, règle de 1 s de la recette 0.4 / après, 0.5 : travers 0,150 → 0,038 m ; écart
entre chemins mesuré 0,18 s pour 0,15 s vrai ; seuils et raisons : `THRESHOLDS_B` du script). La capture T10 sert
aussi à l'écart entre chemins : mêmes latences sur les deux chemins, écart mesuré 0,011 s.

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"; $d = "tests\hydrobridge\data"
& $py tools\make_nmea_capture.py --hydrosim ..\HydroSim --set $d\set_t10b.json --session T10B --duree 150 `
  --out $d\hydrosim_n2k_t10b.tsv --verite $d\hydrosim_verite_t10b.tsv             # écrit (--check : vérifie)
py -3 tools\t10_expected.py --cas t10b                                             # écrit (--check : vérifie)
py -3 tools\t10_expected.py --cas t10b --verite $d\hydrosim_verite_t10b.tsv
```

## `set_t11.json` : set HydroSim de T11 (qualité GNSS et estime)

Celui de T10b avec un **second récepteur** et des défauts GNSS (consigne T11, A-VALIDER Q39) : Garmin GPS 19x
(catalogue `garmin_gps_19x`, autonome, σ 1,5 m, HDOP 1,3, 8 satellites) en NMEA 0183 sur la sortie `gnss0183`
(`GPRMC` + `GPGGA` à 1 Hz, latence 0,1 s, bras de levier [0,5 ; 0 ; −2,8] m) ; HS75 en RTK flottant de 15 à 25 s
(`gnss_modes`, σ 0,2 m) ; HS75 coupé et sortie du Garmin coupée de 30 à 36 s (aucune position : estime de
HydroBridge) ; HS75 à l'estime de 60 à 90 s (`gnss_dr`), Garmin de 70 à 80 s (estime du Garmin) ; perte du fix des
deux de 100 à 108 s (`gnss_loss` : estime de HydroBridge) ; saut de −2 s de l'horloge du HS75 à 110 s ; position du
HS75 figée de 150 à 160 s (`gnss_freeze`) ; saut de 50 m du HS75 à 180,05 s (`position_jump`, une position). Le
HDOP de HydroSim est constant par appareil : le HDOP > 5 et les satellites < 4 sont essayés par
`tests/hydrobridge/test_gnss.cpp` (phrases fabriquées). Nom du set sans accent (`$PHBSIM`, ASCII).

## `hydrosim_n2k_t11.tsv`, `hydrosim_verite_t11.tsv`, `hydrosim_defauts_t11.tsv`, `hydrosim_c2_attendu_t11.tsv`

Capture de ce set, 240 s, session figée `T11` (HydroSim v0.9.2), sa vérité terrain et ses défauts injectés
(`faults.csv` réduit) ; sondes attendues de la recette 0.7 calculées par `tools/t11_expected.py` (réglages de T10b
et connexion `gnss0183`, latence 0,1 s ; 8e colonne : estime 0 / 1 du récepteur / 2 de HydroBridge ; lignes
`# gnss` : compteurs, `# changement` : changements de récepteur). Essais : `hydrobridge_recette_t11_yd`, `_ascii`,
`_ngt1` (C++ = calcul indépendant, drapeau estime compris), `hydrobridge_t11_compteurs_*` (horloge, positions
écartées, figées, changements de récepteur à la ns), `hydrobridge_t11_attendu` (reproduit), `hydrobridge_verite_t11`
(erreur horizontale par période, en moyenne quadratique / maximum : RTK fixe 0,075 / 0,54 m, RTK flottant 0,31 /
0,48 m, Garmin 2,6 / 4,3 m, estime du Garmin 2,1 / 2,8 m, estime de HydroBridge 0,14 / 0,26 m ; sondes à l'estime
exactement sur les périodes sans fix déduites des défauts ; un saut et une position figée écartés ; seuils et
raisons : `THRESHOLDS` du script) ; `hydrobridge_cli` (rejeu = direct de la capture rejouée en UDP).

Recettes 0.7 et 0.8 (T11b, A-VALIDER Q39 e, Q40 a) : tous les fichiers `hydrosim_c2_attendu*.tsv` ont une dernière colonne `thu_m`
(incertitude horizontale à 95 %, m, `-` = inconnue) calculée par `tools/gnss_rules.py`, comparée au C++ à 0,2 mm
près (`hydrobridge_recette_*` ; `hydrobridge_ws` : colonne facultative `thu` de `sondes.tsv`) ; les autres colonnes
sont inchangées depuis la recette 0.6. `hydrobridge_t11_compteurs_*` compare aussi le résumé GNSS de `info` et
`rejeu` (temps par code `fix` à 1 ms près, périodes d'estime). `hydrobridge_verite_t11` compte, par période, les
sondes dont l'erreur horizontale dépasse `thu`, au plus 5 % contrôlé pour chaque période (recette 0.8 : RTK fixe
1,0 %, autres périodes 0 % ; en 0.7 : RTK fixe 34 %, estime de HydroBridge 7 %). `export_attendu.csv` a la colonne
`thu_m` (A-VALIDER Q40 b).

Recette 0.9 (A-VALIDER Q41) : colonne `tvu_m` après `thu_m` (incertitude verticale à 95 %, m) calculée par
`tools/tvu_rules.py`, comparée au C++ à 0,2 mm près (`hydrobridge_recette_*`, colonne `tvu` de `sondes.tsv` pour
`hydrobridge_ws_croise`) ; les autres colonnes sont inchangées. `hydrobridge_verite_t11` compte, par sondeur, les
sondes dont l'erreur verticale (profondeur − `seabed_below_surface_m` de la vérité) dépasse `tvu`, pilonnement
appliqué puis « ne pas corriger » : au plus 5 % contrôlé (mesuré : 3,3 % et 2,1 % ; 1,1 % et 0,8 %).

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"; $d = "tests\hydrobridge\data"
& $py tools\make_nmea_capture.py --hydrosim ..\HydroSim --set $d\set_t11.json --session T11 --duree 240 `
  --out $d\hydrosim_n2k_t11.tsv --verite $d\hydrosim_verite_t11.tsv `
  --defauts $d\hydrosim_defauts_t11.tsv                                            # écrit (--check : vérifie)
py -3 tools\t11_expected.py                                                        # écrit (--check : vérifie)
py -3 tools\t11_expected.py --verite $d\hydrosim_verite_t11.tsv --defauts $d\hydrosim_defauts_t11.tsv
```

## T12 : lecture d'un serveur Signal K (recettes 0.10 et 0.11, A-VALIDER Q42 et Q44)

Capture d'un **vrai serveur Signal K** (signalk-server 2.38.0, sur la machine de l'auteur) alimenté par HydroSim
(données SIMULÉES), outil `tools/capture_signalk.py` : `set_t12.json` (celui de T11, sorties UDP vers le serveur :
`yd` → 10140, `sonde0183` → 10141, `gnss0183` → 10142), 240 s en temps réel ; en même temps, abonnement WebSocket au
serveur (chemins lus par HydroBridge, sans jeton).

- `hydrosim_signalk_t12.tsv` : format de `make_nmea_capture.py` ; lignes `yd`, `sonde0183`, `gnss0183` : écritures de
  HydroSim vers le serveur (jamais lues par HydroBridge) ; lignes `sk` : messages reçus du serveur, au µs (heure de
  réception ramenée au temps simulé), dont le « hello » et les 12 valeurs du cache du serveur avant le départ (t < 0).
- `hydrosim_verite_t12.tsv`, `hydrosim_defauts_t12.tsv` : vérité et défauts (ceux de T11).
- `hydrosim_c2_attendu_t12.tsv` : sondes attendues (`tools/t12_expected.py`, règles en tête du script ; le reste :
  `t11_expected.py`) ; sondeurs `n2k.c078880010efade2` (DST810 en NMEA 2000) et `sonde0183.SD`.

Essais : `hydrobridge_recette_t12` (C++ = calcul indépendant, à la ns près pour l'horloge et les compteurs :
`hydrobridge_t12_compteurs`), `hydrobridge_t12_attendu` (reproduit), `hydrobridge_verite_t12` (seuils de T11 ; à
part, comptées et affichées sans seuil : les sondes des 2 premières secondes — 1 s de cache du serveur écartée ;
arrêts mesurés affichés : positions 129025 reçues du serveur plus de 0,1 s après leur écriture par HydroSim, 0,3 à
0,65 s toutes les 60 s à 18, 78, 138 et 198 s, sinon 11 ms en médiane ; ils viennent du serveur : HydroSim seul ne
prend jamais plus de 23,5 ms de retard, `tools/hydrosim_retard.py` ; depuis la recette 0.11, les sondes voisines
sont redatées et soumises aux seuils ordinaires), `hydrobridge_signalk`
(messages, réglages, recette sur des messages fabriqués, connexion à un serveur WebSocket local), `hydrobridge_cli`
(messages de la capture rejoués par un serveur WebSocket local : rejeu = direct).

Mesuré (`hydrobridge_verite_t12`, recette 0.11) : RTK fixe 0,076 / 0,60 m (moyenne quadratique / maximum), RTK
flottant 0,36 / 0,77 m, Garmin 2,2 / 3,5 m, estime du Garmin 1,7 / 2,4 m, estime de HydroBridge 0,15 / 0,28 m,
sondes voisines des arrêts comprises (4 arrêts, 146 valeurs redatées ; recette 0.10 : jusqu'à 1,5 m près des
arrêts, hors seuils) ; `tvu` dépassée par 1,1 % (NMEA 2000) et 1,7 % (NMEA 0183) des sondes (pilonnement du HS75 absent du flux du
serveur : forfait de 0,25 m).

Refaire la capture (serveur Signal K démarré, connexions UDP 10140 « yd » au format YD RAW, 10141 et 10142 en
NMEA 0183, « Allow Readonly Access » coché) :

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"; $d = "tests\hydrobridge\data"
& $py tools\capture_signalk.py --hydrosim ..\HydroSim --serveur 127.0.0.1:3000 --duree 240
py -3 tools\t12_expected.py                                                        # écrit (--check : vérifie)
py -3 tools\t12_expected.py --verite $d\hydrosim_verite_t12.tsv --defauts $d\hydrosim_defauts_t12.tsv
```

## T13 : SocketCAN (A-VALIDER Q43)

Pas de nouvelle capture : les trames YD RAW de `hydrosim_n2k_t09.tsv` sont de vraies trames CAN (HydroSim).
`hydrobridge_socketcan` les convertit au format du brut `n2k-socketcan` et vérifie qu'elles donnent exactement les
mêmes messages NMEA 2000 que YD RAW (5 044 messages, fast-packet compris) ; réglages ; refus hors de Linux. Sous
Linux, avec la variable `HB_VCAN` (bus virtuel monté, ex. `vcan0`, comme sur la CI) : `hydrobridge_socketcan` lit
une trame envoyée sur le bus, et `hydrobridge_cli` envoie la capture T09 trame par trame sur le bus (×20) : rejeu =
direct, info. Sans `HB_VCAN` (Windows, macOS, WSL dont le noyau n'a pas CAN) : ces essais sur bus sont sautés et le
disent. Monter le bus à la main (Linux, administrateur) :

```bash
sudo modprobe vcan && sudo ip link add dev vcan0 type vcan && sudo ip link set up vcan0
HB_VCAN=vcan0 ctest --test-dir build -R "socketcan|hydrobridge_cli$" --output-on-failure
```

## T14c : recalage des journaux d'écran (`set_t14c.json`, A-VALIDER Q46)

`set_t14c.json` : trajet, fond et environnement du set `essai_sl2.json` de HydroSim ; dorsale NMEA 2000 lue en YD
RAW : HS75 (adresse 10, 129029, 126992, 129025, 129026, cap, assiette, pilonnement), DST810 (adresse 35, 128267,
transducteur 1,5 m devant), écran HDS qui **envoie sa profondeur** (adresse 2, 128267) et écran Elite qui ne
l'envoie pas ; chaque écran écrit un journal `.sl2` réduit (voie primaire seule, 32 échantillons : 211 Ko). Seed
2026. Données **SIMULÉES**.

- `hydrosim_n2k_t14c.tsv` : capture de 240 s, session figée `T14C` (HydroSim v0.9.2) ;
- `hydrosim_nav_t14c.tsv` : vérité de navigation réduite (`truth_nav.csv` : point de référence, cap, assiette,
  pilonnement), précédée de l'**heure vraie du premier ping** de chaque journal (`# premier_ping`) : la date d'un
  journal est tronquée à la seconde et son heure relative part du premier ping, que HydroSim tire entre 0 et
  0,2 s ;
- `simule_ecran_nmea.sl2`, `simule_ecran_seul.sl2` : les deux journaux de la même exécution.

Essai `hydrobridge_sonar` (`test_sonar_cmd`) : brut fabriqué à partir de la capture, piste de navigation comparée à
la vérité, commande `sonar` sur des **copies** des journaux à l'heure décalée et dérivante (Q46 h 1) : heure vraie
de chaque ping retrouvée à moins de 0,05 s (profondeurs de l'écran HDS ; route pour l'Elite), repli et
`--decalage`, recette relue, journaux et brut inchangés.

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"; $d = "tests\hydrobridge\data"
& $py tools\make_nmea_capture.py --hydrosim ..\HydroSim --set $d\set_t14c.json --session T14C --duree 240 `
  --out $d\hydrosim_n2k_t14c.tsv --verite-nav $d\hydrosim_nav_t14c.tsv --journaux $d   # écrit (--check : vérifie)
```

## T14d : mosaïque du sonar latéral (`set_t14d.json`, A-VALIDER Q46 j 2, Q48)

`set_t14d.json` : copie réduite du set `essai_cibles_sl.json` de HydroSim 0.9.3 (épave `epave_A` 20 × 5 × 3 m,
roche `roche_B`, bloc `bloc_C` ; ombres), faite par `tools/make_t14d_data.py` : dorsale NMEA 2000 lue en **YD RAW**
(HS75 seul : cap et assiette à 5 Hz, position rapide 129025 à 5 Hz, 129026 à 2 Hz, 129029 à 1 Hz ; HydroBridge lit
le NMEA 2000, il n'a donc pas fallu ajouter de liaison NMEA 0183) ; DST810 retiré (recalage par la route) ;
journal `.sl2` de l'écran HDS réduit à la **voie latérale**, 400 échantillons (HydroSim en écrit toujours 2800
dans le profil HDS : sa table `Sl2Log.PACKET` est changée **en mémoire**, dans le processus de l'outil, HydroSim
n'est pas modifié) ; dorsale de 80 à 515 s, journal de 85 à 510 s (défauts `output_off` de la copie). Transducteur
de l'écran à (−3 ; −0,4 ; 0,9) m du point de référence, antenne du HS75 à (0,5 ; 0 ; −2,8) m : bras de levier
transducteur / antenne (−3,5 ; −0,4 ; 3,7) m. Données **SIMULÉES** (2,2 Mo en tout).

- `hydrosim_n2k_t14d.tsv` : capture (sortie `ydwg_udp`), session figée `T14D` ;
- `hydrosim_nav_t14d.tsv` : vérité de navigation réduite (à partir de 79 s), `# premier_ping` du journal ;
- `hydrosim_cibles_t14d.tsv` : `truth_targets.csv` (position, taille, cap des cibles) ;
- `hydrosim_lateral_t14d.tsv` : `truth_sidescan.csv` du journal (échos des cibles ping par ping : portée oblique,
  position vraie du transducteur, hauteur, cap, roulis) ;
- `simule_hds_t14d.sl2` : le journal de la même exécution.

Essai `hydrobridge_sonar_mosaic` (`test_sonar_mosaic`) : brut fabriqué à partir de la capture ; commande
`sonar` puis `sonar --mosaique --levier` (recalage repris de la recette), GeoTIFF et recette relus ; copie du
journal à l'heure décalée (−7,25 s, +200 ppm) : même mosaïque ; sans bras de levier : nul et avertissement ;
refus. Position des cibles : mosaïques d'un seul passage (pings de l'écho ± 2 s) avec la navigation vraie
(référence), celle du journal, celle du journal avec le décalage estimé par BathyView et celle de HydroBridge ;
déplacement de chacune par rapport à la référence mesuré par corrélation autour de l'écho, le long des lignes et en
travers ; écart des deux passages de sens opposés ; position de la tache par rapport au centre de la cible.
Contrôle par ping : transducteur (navigation de HydroBridge 0,72 m, bruit du GNSS du set 0,6 m ; journal 3,87 m) et
portée oblique de l'écho dans la voie latérale (écart médian −0,01 m). Journal et brut inchangés.

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"
& $py tools\make_t14d_data.py --hydrosim ..\HydroSim            # écrit (--check : vérifie les données rangées)
```

## T19f : journaux Humminbird et Garmin du set aux cibles (`set_t19f.json`)

`set_t19f.json` : le set réduit de T14d (`tools/make_t14d_data.py` : même dorsale NMEA 2000, HS75, trajectoire,
cibles, graine), l'écran HDS écrivant un journal **Humminbird 9xx** (voie latérale seule, 30 m de portée par bord,
2,5 pings/s, échantillons au pas fixe de 2 cm) et un journal **Garmin `.RSD`** (latéral composite, 40 m) au lieu
du `.sl2`, de 85 à 250 s (roche_B vue vers l'est puis vers l'ouest, bloc_C et épave_A vers l'ouest). Fait par
`tools/make_t19f_data.py` avec HydroSim 0.9.5, sans le modifier (encodeurs importés, set copié et réduit en
mémoire). La vérité de navigation de cette exécution est vérifiée identique, ligne pour ligne, à
`hydrosim_nav_t14d.tsv` : la capture `hydrosim_n2k_t14d.tsv` sert telle quelle. Données **SIMULÉES** (1,8 Mo).

- `simule_hum_t19f.DAT` et le dossier `simule_hum_t19f/` (`B002.SON`, `B003.SON` et leurs `.IDX`) : 824 pings,
  412 pings latéraux réunis ;
- `simule_rsd_t19f.RSD` : 825 enregistrements ;
- `hydrosim_journaux_t19f.tsv` : `# premier_ping` de chaque journal (heure vraie du premier ping) et
  `truth_sidescan.csv` des deux journaux (colonne `output` : `hds_hum`, `hds_rsd`).

Essai `hydrobridge_sonar_mosaic` (options `--journaux`, `--log-hum`, `--log-rsd`) : même session que T14d ; commande
`sonar` puis `sonar --mosaique --levier` sur chaque journal (Humminbird nommé par son `.DAT`), recette (format,
taille et empreinte de tous les fichiers du journal), GeoTIFF ; recalage comparé à l'heure vraie ; par ping,
transducteur (navigation de HydroBridge) et début de l'écho dans la voie latérale ; mosaïque de chaque passage
comparée à celle de la navigation vraie (corrélation). Journaux inchangés. Essai `sonar` (`--t19f`) : mosaïque,
ping au fil de l'eau, vitesse de lecture.

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"
& $py tools\make_t19f_data.py --hydrosim ..\HydroSim            # écrit (--check : vérifie les données rangées)
```

## T19g : journaux XTF et EdgeTech JSF du set aux cibles (`set_t19g.json`)

`set_t19g.json` : le set réduit de T14d (`tools/make_t14d_data.py`, table `PACKET` du `.sl2` changée en mémoire comme
en T14d), avec deux journaux de plus écrits par **HydroSim 0.9.6** (écrivains HS-2, `hydrosim/encoders/sidescanlogs.py`)
qui **recopient**, ping pour ping et octet pour octet, l'imagerie latérale du `.sl2` de l'écran HDS (journaux
« suiveurs » : aucun tirage aléatoire de plus). L'exécution est donc celle de T14d : `tools/make_t19g_data.py`
vérifie que le `.sl2` est identique octet pour octet à `simule_hds_t14d.sl2`, la vérité de navigation identique ligne
pour ligne à `hydrosim_nav_t14d.tsv` et les échos des cibles identiques à `hydrosim_lateral_t14d.tsv` ; la capture
`hydrosim_n2k_t14d.tsv` sert telle quelle. XTF et JSF de 85 à 235 s (roche_B à tribord vers l'est puis vers l'ouest,
bloc_C et épave_A à bâbord vers l'ouest), 750 pings, 200 échantillons par bord, 40 m. HydroSim n'est pas modifié.
Données **SIMULÉES** (1,9 Mo) ; HydroSim exige « SIMULATED » dans le nom des XTF et JSF.

- `simule_hds_t19g_xtf_SIMULATED.xtf` : XTF révision 42 (voies 1 bâbord et 2 tribord, échantillons de 2 octets =
  octet du `.sl2` × 257, position et cap du **capteur** = transducteur, hauteur au-dessus du fond, position du navire
  = celle du `.sl2`), une note « SIMULATED » ;
- `simule_hds_t19g_jsf_SIMULATED.jsf` : JSF (messages 80, sous-système 20, voies 0 et 1, enveloppe sur 16 bits,
  positions du capteur en minutes × 10 000) ;
- `hydrosim_journaux_t19g.tsv` : `# premier_ping` de chaque journal (heure vraie du premier ping écrit) et échos des
  cibles de la fenêtre (`truth_sidescan.csv` du `.sl2`, sortie `hds_sl2` : mêmes pings).

Essai `hydrobridge_sonar_mosaic` (options `--journaux-xtf`, `--log-xtf`, `--log-jsf`) : comme les journaux de T19f
(recette, GeoTIFF, transducteur par ping, portée oblique de l'écho, mosaïque de chaque passage comparée à celle de la
navigation vraie), plus **mêmes pings que le `.sl2`** : niveau lu = fonction croissante de l'octet du `.sl2`, bord par
bord (0 échantillon contraire). Recalage (A-VALIDER **Q63 b**) : XTF par la position du navire (à 0,4 ms de l'heure
vraie) ; JSF (position du capteur, drapeau « position interpolée ») sans bras de levier : décalé de −1,12 s (3,5 m en
arrière de l'antenne) et avertissement, puis avec `--levier` : piste portée au transducteur, à 1 ms de l'heure vraie.
Écart connu, affiché par l'essai (Q63 a, en attente d'un vrai fichier) : bord bâbord XTF lu dans l'ordre inverse de
celui de HydroSim. Essai `sonar_sllib` :
lecture croisée champ par champ avec `read_xtf` et `read_jsf` de HydroSim.

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"
& $py tools\make_t19g_data.py --hydrosim ..\HydroSim            # écrit (--check : vérifie les données rangées)
```

Note : sous HydroSim 0.9.6, `make_t14d_data.py --check` dit « DIFFÉRENT » pour `hydrosim_n2k_t14d.tsv` et
`hydrosim_nav_t14d.tsv` : seule la ligne d'entête qui porte la version de HydroSim change (0.9.3 → 0.9.6), les données
sont identiques ; les fichiers rangés ne sont pas récrits.
