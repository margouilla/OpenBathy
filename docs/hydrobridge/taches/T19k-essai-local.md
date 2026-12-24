# T19k — essai à l'œil : contact depuis la carte, recherche d'objets (A-VALIDER Q72)

Données **SIMULÉES** seulement. Commandes PowerShell, depuis la racine du dépôt. Environ 15 minutes.

## 1. Préparer

OpenCPN et HydroBridge fermés. La première commande compile BathyView et le copie dans OpenCPN :

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview -Installer
$d = "$env:TEMP\t19k"
& "build-x64\bin\Release\test_contacts.exe" --dir $d --capture tests\hydrobridge\data\hydrosim_n2k_t14f.tsv `
  --t19e tests\libs\data\sonar\t19e --t19d tests\libs\data\sonar\t19d --seul journal --garder
Remove-Item "$d\données\session\contacts" -Recurse   # contacts de l'essai automatique : on repart de zéro
$c = Get-Content "$d\conf\hydrobridge.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$c.network.port = 10120
$c | ConvertTo-Json -Depth 10 | Set-Content "$d\conf\essai.json" -Encoding UTF8
& "build-x64\bin\Release\hydrobridge.exe" --config "$d\conf\essai.json"
```

Laisser cette fenêtre ouverte. Page : `http://127.0.0.1:10120/#echogram` ; session `session`, journal `hds.sl2` coché.

## 2. Chercher des objets (page)

1. Sous les bandes, « Suggestions » : « Prudente », « Chercher des objets ». Attendu : **2 suggestions** (roche à tribord,
   14 m ; épave à bâbord, 25 m), cercles en pointillé sur la bande.
2. « Voir » : la vue se centre. « Garder… » sur l'épave : les traits de l'ombre sont déjà placés ; les vérifier, choisir
   « Épave », enregistrer. La suggestion disparaît, le contact est dans la liste « Contacts ».
3. « Écarter » la roche, puis chercher de nouveau (« Prudente », puis « Sensible ») : elle ne revient pas.

## 3. Contact depuis la carte

OpenCPN, BathyView, onglet *Direct* : « Recevoir le direct », `localhost`, port 10120. Se placer près de 48,3796 N,
4,4906 O (l'épave gardée au point 2 y est).

4. Page ouverte : clic droit sur la carte à côté de l'épave, « Contact ici dans HydroBridge… ». La fenêtre « Contact ici »
   s'ouvre dans la page, sur cet endroit. Enregistrer : le contact arrive sur la carte.
5. Clic droit loin du levé : bandeau « Aucun sonar latéral à cet endroit ».
6. **Deux** onglets de la page ouverts : même demande ; bandeau « Contact demandé depuis la carte : Ouvrir / Ignorer » dans
   les deux ; « Ouvrir » dans l'un le retire de l'autre.
7. **Tous** les onglets de la page fermés : même demande ; le navigateur s'ouvre sur la fenêtre.
8. « Nuit », puis English et Русский.

« Autre passage » n'apparaît que si le sonar est passé plusieurs fois sur le point : ce journal n'a qu'un passage sur
chaque objet.

Rapporter : captures de 1, 2 et 4, et tout ce qui gêne. Puis arrêter HydroBridge (Ctrl+C).
