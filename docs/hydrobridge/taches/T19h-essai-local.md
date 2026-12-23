# T19h — essai à l'œil des exports (A-VALIDER Q71)

Données **SIMULÉES** seulement (session fabriquée par `test_contacts`, comme pour T19e). Rien n'entre dans le dépôt.
Commandes PowerShell, depuis la racine du dépôt.

## 0. Compiler et préparer

OpenCPN fermé (`-Installer` copie BathyView dans `%LOCALAPPDATA%\opencpn\plugins`) :

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible hydrobridge
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview -Installer
```

Une session complète (`session`), une session avec son brut seulement (`brut_seul`), page sur le port 10120 :

```powershell
$d = "$env:TEMP\t19h"; $s = "$d\données\session"
& "build-x64\bin\Release\test_contacts.exe" --dir $d --capture tests\hydrobridge\data\hydrosim_n2k_t14f.tsv `
  --t19e tests\libs\data\sonar\t19e --t19d tests\libs\data\sonar\t19d --seul journal --garder
& "build-x64\bin\Release\hydrobridge.exe" rejeu $s --sortie $s
New-Item -ItemType Directory -Force "$d\données\brut_seul" | Out-Null
Copy-Item "$s\*.hbr.mcap" "$d\données\brut_seul"
$c = Get-Content "$d\conf\hydrobridge.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$c.network.port = 10120
$c | ConvertTo-Json -Depth 10 | Set-Content "$d\conf\hydrobridge.json" -Encoding UTF8
```

Attendu : « Tous les essais des contacts réussis », puis un journal `.hbj` dans la session.

## 1. Lancer

Fenêtre 1 :

```powershell
& "build-x64\bin\Release\hydrobridge.exe" --config "$env:TEMP\t19h\conf\hydrobridge.json"
```

Fenêtre 2 :

```powershell
Start-Process "http://127.0.0.1:10120/#exports"
```

## 2. L'onglet « Exports »

1. Session `session` : SIMULATION affiché, cinq lignes avec « Télécharger ». Session `brut_seul` : lignes grisées, avec
   leur raison (« aucune mosaïque : hydrobridge sonar --mosaique »).
2. Revenir à `session`, télécharger les cinq produits : le navigateur les enregistre, tous les noms finissent par
   `_SIMULATION`. Rien de nouveau dans le dossier de la session.
3. Intervalle du 26/11/2026 10:01:00 au 26/11/2026 10:02:00, puis « Sondes (CSV) » : moins de sondes, intervalle dans le
   nom.
4. « Nuit », English, Русский ; puis la page sur la tablette ou le téléphone, si vous l'avez sous la main.

## 3. Le CSB de l'OHI

5. Case CC0 non cochée : « Télécharger » reste gris. La cocher : le fichier est écrit **sans aucun réglage** (session
   simulée, valeurs d'essai) ; le message compte les sondes écartées ; la case se décoche après l'export.
6. Remplir l'organisme, une adresse sans « @ », puis « Enregistrer » : refusé avec la raison. Avec une adresse
   d'essai (`essai@example.org`) : « Réglages enregistrés ». Vos vraies valeurs ne sont pas utiles ici.
7. Forme « CSV + métadonnées JSON » : deux fichiers (le navigateur peut demander d'autoriser plusieurs téléchargements).

## 4. Relire les fichiers

```powershell
New-Item -ItemType Directory -Force "$env:TEMP\t19h\relus" | Out-Null
Copy-Item "$env:USERPROFILE\Downloads\session_*SIMULATION*" "$env:TEMP\t19h\relus"
python -I -B tools\check_data_exports.py "$env:TEMP\t19h\relus"
```

Attendu : « conforme » partout, « 0 erreur(s) ». Si vous avez QGIS : ouvrir `session_contacts_SIMULATION.geojson` et la
mosaïque ; le contour de l'épave tombe sur sa tache (près de 48,380 N, 4,490 O).

## 5. La ligne de commande

```powershell
& "build-x64\bin\Release\hydrobridge.exe" export "$env:TEMP\t19h\données\session" --produit contacts-geojson `
  --sortie "$env:TEMP\t19h\relus" --remplacer
```

## 6. BathyView

OpenCPN, onglet *Données* : dossier de base neuf, vide ; onglet *Direct* : « Recevoir le direct », `localhost`, port 10120.

8. Page, onglet « Échogramme » : session `session`, cocher `hds.sl2`, « Modifier » l'épave puis la roche et enregistrer
   sans rien changer : elles arrivent dans BathyView.
9. Clic droit près du symbole, « Contacts… » : bouton « Exporter les contacts validés… » **grisé**. « Valider » l'épave :
   il s'active.
10. L'exporter en GPX, puis en GeoJSON sous le nom `epave` : le fichier écrit s'appelle `epave_SIMULATION.geojson` et ne
    contient que l'épave (la roche n'est pas validée).

Rapporter : captures de 1, 5 et 9, et tout ce qui gêne à l'usage.
