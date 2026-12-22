# T19e — essai à l'œil des contacts (A-VALIDER Q69)

Données **SIMULÉES** seulement : journal de T19e (session gardée par `test_contacts`) et flux de T19d rejoués par
`tools/rejoue_t19d.py`. Rien n'entre dans le dépôt. Commandes PowerShell, depuis la racine du dépôt.

## 0. Compiler et préparer

OpenCPN fermé (`-Installer` copie BathyView dans `%LOCALAPPDATA%\opencpn\plugins`) :

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible hydrobridge
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview -Installer
```

Session du journal, puis configuration (page sur le port 10120, NMEA sur 10115, sonars de T19d) :

```powershell
$d = "$env:TEMP\t19e"
& "build-x64\bin\Release\test_contacts.exe" --dir $d --capture tests\hydrobridge\data\hydrosim_n2k_t14f.tsv `
  --t19e tests\libs\data\sonar\t19e --t19d tests\libs\data\sonar\t19d --seul journal --garder
$c = Get-Content "$d\conf\hydrobridge.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$c.network.port = 10120
$c.record_at_start = $true
$c.connections = @(
  [pscustomobject]@{ name = "gnss"; kind = "udp"; format = "nmea0183"; address = "127.0.0.1"; port = 10115; silence_s = 60; retry_s = 2 },
  [pscustomobject]@{ name = "ping1d"; kind = "udp"; format = "ping1d"; address = "127.0.0.1"; port = 9090; silence_s = 60; retry_s = 2 },
  [pscustomobject]@{ name = "omniscan"; kind = "tcp"; format = "omniscan450"; address = "127.0.0.1"; port = 51200; silence_s = 60; retry_s = 2 })
$c.sounders = @(
  [pscustomobject]@{ key = "ping1d"; transducer_depth_m = 0.6; offset_m = @(1.0, 0.3, 3.8) },
  [pscustomobject]@{ key = "omniscan"; transducer_depth_m = 0.5; offset_m = @(-3.5, -0.4, 3.7) })
$c | ConvertTo-Json -Depth 10 | Set-Content "$d\conf\direct.json" -Encoding UTF8
```

Attendu : « Tous les essais des contacts réussis ».

## 1. Lancer

Fenêtre 1 — le levé simulé (attend HydroBridge, puis 8 min 10 s de flux) :

```powershell
python -I -B tools\rejoue_t19d.py --nmea 10115
```

Fenêtre 2 — HydroBridge :

```powershell
& "build-x64\bin\Release\hydrobridge.exe" --config "$env:TEMP\t19e\conf\direct.json"
```

Fenêtre 3 — la page ; puis OpenCPN, BathyView, onglet *Données* : **dossier de base neuf, vide** ; onglet *Direct* :
« Recevoir le direct », `localhost`, port 10120 :

```powershell
Start-Process "http://127.0.0.1:10120/#echogram"
```

Pour recommencer : arrêter HydroBridge (Ctrl+C), relancer la fenêtre 1, puis la fenêtre 2.

## 2. La page, sur le journal

Liste « Session » : `session` ; cocher `hds.sl2` (l'épave est vers 10:03:45, la roche vers 10:02:48, heure du journal).

1. « Contacts » sous les bandes : `Épave` et `Roche` · SIMULATION, déjà là (faits par l'essai). « Voir » centre la vue.
2. Clic droit sur la bande latérale (tablette : appui long) : « Contact ici… », « Curseur ici » ; sur un symbole :
   « Modifier le contact… », « Supprimer le contact… ».
3. « Modifier » l'épave : cliquer dans la loupe au début puis à la fin de l'ombre ; glisser un trait ; la hauteur suit.
   Vraies hauteurs : épave 3 m, roche 2 m, bloc 1 m. Attendu : un peu moins (§ 5). Enregistrer.
4. « Exporter GPX » : nom précédé de « SIMULATION ». Glisser le fichier dans OpenCPN (*Routes et marques*, *Importer*).
5. « Nuit », puis English et Русский.

## 3. BathyView, contacts du journal

6. Le contact modifié en 3 arrive sur la carte en 1 à 2 s, avec les autres de sa session (48,380 N, 4,490 O ; une
   session où rien n'a été changé depuis la page n'est pas envoyée). Pastille orange à tirets, dessin par type ;
   étiquette « Épave · ≈ … m · SIMULATION » à partir de 1:20 000, symbole seul en dessous ; bandeau SIMULATION.
7. Clic droit près du symbole, « Contacts… » : la fenêtre s'ouvre sur ce contact ; vignette, position, date, note avec
   « position du journal ».
8. « Valider » : vert, bord plein. « Rejeter » : disparaît de la carte, grisé dans la liste ; case « Contacts
   rejetés » de l'onglet *Données* : revient en gris barré. « Remettre à proposé », « Centrer ».
9. Valider l'épave, puis changer son nom ou sa note dans la page : nouveau nom sur la carte, toujours **validée**,
   « modifié depuis votre choix » dans la fenêtre.
10. Supprimer la roche (proposée) dans la page : elle disparaît. Supprimer l'épave (validée) : elle reste, avec
    « supprimé dans HydroBridge » et le bouton « Retirer ».
11. Fermer et rouvrir OpenCPN : contacts et choix retrouvés, même HydroBridge arrêté.

## 4. En direct

Page : cocher `omniscan`. La mosaïque arrive après environ 30 s. Passages (UTC) : roche 10:05:38, bloc 10:06:42,
épave 10:07:27, puis de nouveau épave vers 10:10:25 et bloc 10:11:12.

12. Clic droit sur la bande : la vue cesse d'avancer tant que la fenêtre est ouverte, puis reprend.
13. Mesurer l'ombre de l'épave, enregistrer : le contact est sur la carte en 1 à 2 s, **sur la tache de l'épave** de
    la mosaïque ; la vignette arrive ensuite et se complète.
14. Couper HydroBridge (Ctrl+C) puis le relancer : aucun contact perdu ni en double.

## 5. Écarts mesurés par les essais automatiques

Points et ombres pris dans la vérité de HydroSim : ils jugent la mesure, pas l'œil.

| | pings | position (médiane / max) | hauteur du sonar | hauteur mesurée / vraie |
|---|---|---|---|---|
| Journal, épave | 8 | 4,0 / 5,0 m | −0,02 m | 2,7 / 3 m |
| Journal, roche | 3 | 3,8 / 4,0 m | −0,04 m | 1,6 / 2 m |
| Journal, bloc | 1 | 3,5 m | +0,85 m | 0,8 / 1 m |
| Direct, roche | 13 | 1,2 / 1,5 m | +0,10 m | 1,6 / 2 m |

Non jugé : un journal **recalé** sur la navigation de HydroBridge (la session essayée n'est pas celle du journal, le
recalage est refusé : les positions du tableau sont celles du journal) ; l'épave et le bloc en direct, à voir au § 4.

Rapporter : captures de 3, 6, 8 et 13, et tout ce qui gêne à l'usage.
