# T19d — essai croisé avec HydroSim (en local)

Données **SIMULÉES** seulement : HydroSim (0.9.17 ou plus, non modifié) diffuse en temps réel les flux du set
`sets/essai_ping_cibles.json` avec les réglages des données de T19d (3 nœuds, Omniscan à 10 pings/s, portée de
35 m et aération du Ping 1D : `tools/make_t19d_data.py`), sans autre réduction (Omniscan 1 000 points par bord, GGA et HDT à 10 Hz).
HydroBridge les reçoit pendant un enregistrement ; sondes, attributs, échogramme et mosaïque **en direct** sont jugés
contre la vérité de HydroSim avec les contrôles de `hydrobridge_open_sonar`, puis le brut de la session est rejoué
(rejeu = direct). Rien n'entre dans le dépôt. Commandes PowerShell, depuis la racine du dépôt.

| Flux | Transport |
|---|---|
| NMEA 0183 du HS75 (position, cap, `$PHBSIM`) | UDP 10115 (10110 est souvent pris par OpenCPN ; `--nmea` des deux côtés) |
| Ping 1D (protocole Ping) | UDP 9090 |
| Omniscan 450 SS (protocole Ping) | TCP 51200, HydroSim serveur, HydroBridge client |

Le levé ne démarre qu'une fois HydroBridge connecté au port de l'Omniscan, pour qu'il reçoive les trames de
démarrage (« HydroSim SIMULATED DATA »). Durée : 690 s en temps réel (11 min 30 s).

## 1. Compiler

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible hydrobridge
```

## 2. Lancer (deux fenêtres PowerShell)

Fenêtre 1 — HydroBridge (service de l'essai, attend la fin du levé) :

```powershell
$d = "$env:TEMP\t19d-croise"
& "build-x64\bin\Release\test_open_sonar.exe" --croise "$d\hydrosim" --dir "$d\hydrobridge" --garder
```

Fenêtre 2 — HydroSim (après la ligne « Essai croisé : HydroBridge écoute… » de la fenêtre 1) :

```powershell
$d = "$env:TEMP\t19d-croise"
D:\Bathymetry\Projets\HydroSim\.venv\Scripts\python.exe -I -B tools\croise_t19d.py `
  --hydrosim D:\Bathymetry\Projets\HydroSim --sortie "$d\hydrosim"
```

## 3. Attendu

Fenêtre 1, à la fin : « Essai croisé avec HydroSim réussi », après :

- connexions : octets reçus, 0 somme fausse, 0 octet perdu ;
- échogramme en direct des deux sonars (tous les pings du Ping 1D, pings sans fond compris), images, curseur, ping
  le plus proche d'un point de la carte ;
- sondes du Ping 1D : profondeur et position comparées à `truth_depth` ping par ping ; pings sans fond : ni sonde ni
  attribut ; `e2` inconnu quand le 2ᵉ écho sort du profil, sa valeur comparée au modèle de HydroSim, par tranches de dureté vraie
  (`truth_bottom.csv`, écrit par l'outil) ;
- mosaïque en direct de l'Omniscan : épave, roche et bloc retrouvés à moins de 1,5 m de la mosaïque des mêmes pings
  placés avec la navigation vraie ;
- « Rejeu = direct : OK ».

Gardés : la session de HydroBridge (`$d\hydrobridge\croise`, brut MCAP) et les résultats de HydroSim
(`$d\hydrosim\<date>_Essai_T19d_reseau`).

## 4. Essai à l'œil (avec la page et BathyView)

Le même levé, vu dans la page et dans BathyView : HydroBridge lui-même à la place de la fenêtre 1, avec la
configuration de l'essai T19j (`T19j-essai-local.md`, § 0 : page sur le port 10120, celui de BathyView, NMEA sur
10115, enregistrement au démarrage) complétée des deux sonars dans « sounders » (immersion et décalage par rapport à
l'antenne GNSS du set, comme `hydrobridge_open_sonar`) :

```powershell
$c = Get-Content "$env:TEMP\t19j\conf\direct.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$c.sounders = @(
  [pscustomobject]@{ key = "ping1d"; transducer_depth_m = 0.6; offset_m = @(1.0, 0.3, 3.8) },
  [pscustomobject]@{ key = "omniscan"; transducer_depth_m = 0.5; offset_m = @(-3.5, -0.4, 3.7) })
$c | ConvertTo-Json -Depth 10 | Set-Content "$env:TEMP\t19j\conf\croise.json" -Encoding UTF8
& "build-x64\bin\Release\hydrobridge.exe" --config "$env:TEMP\t19j\conf\croise.json"
Start-Process "http://127.0.0.1:10120/#echogram"
```

puis la fenêtre 2 (HydroSim) ; OpenCPN avec BathyView connecté à HydroBridge (port 10120).

À regarder :
1. Page, onglet « Échogramme » : `ping1d` et `omniscan` en direct (· SIMULATION) ; la vue suit le dernier ping.
2. Ping 1D : fond net vers 12 à 17 m ; **pings sans fond** par courtes rafales (1 à 2 s) : colonnes sans trait de
   fond, sur une échelle de 50 m (portée maximale de l'appareil) au lieu d'environ 24 m.
3. Ping 1D : pas de 2ᵉ écho visible (au double de la profondeur) : l'échelle automatique de HydroSim ne l'atteint pas
   (A-VALIDER Q68).
4. BathyView sous OpenCPN : mosaïque en direct de l'Omniscan qui se construit ; **roche** vers 3 min 15 s et
   5 min 35 s du levé, **bloc** (1 m, surtout son ombre) vers 6 min 40 s et 11 min 10 s, **épave** vers 7 min 30 s
   puis survolée vers 10 min 15 s ; ombres du bon côté.
5. Sondes du Ping 1D rangées en source « Direct » (cocher « Inclure les sondes douteuses » : elles sont douteuses,
   sans RTK).
