# T19i — essai à l'œil : classes de fond (A-VALIDER Q73)

Données **SIMULÉES** seulement. Commandes PowerShell, depuis la racine du dépôt. Environ 15 minutes.

## 1. Préparer

OpenCPN et HydroBridge fermés. La première commande compile BathyView, lance ses essais et le copie dans OpenCPN :

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview -Installer
$j = "tests\hydrobridge\data"
& "build-x64\bin\Release\test_seabed.exe" --servir 10120 --dir "$env:TEMP\t19i" --t19i tests\libs\data\sonar\t19i `
  --autre "$j\simule_hds_t19g_xtf_SIMULATED.xtf" --autre2 "$j\simule_hds_t19g_jsf_SIMULATED.jsf" `
  --espace "$j\simule_ecran_nmea.sl2"
```

Laisser cette fenêtre ouverte (Entrée pour arrêter). Page : `http://127.0.0.1:10120/#echogram`.

## 2. Page : classer

1. Cocher `fonds.sl2` (sans date : il se montre seul). Sous les bandes, « Nature du fond », « Classer les fonds… ».
   Attendu : 4 classes, de −5,6 à +3,7 dB, environ 5 % de mailles indéterminées. La vérité, d'ouest en est : vase,
   sable, gravier, roche, 80 m chacun.
2. Nommer les classes (la liste propose vase, sable, gravier, roche, herbier, autre ; un nom libre est accepté).
3. Changer le nombre de classes pour 3, puis revenir à 4 : le calcul se refait et les noms des 4 classes reviennent.
4. Cocher `saut_de_niveau.sl2` et classer : « Niveau changé d'un coup à 10:00 UTC… ». Les classes sont fausses à partir
   du saut : c'est ce que l'avertissement annonce.
5. Cocher `trop_espace.sl2` et classer : refus, « Échantillons trop espacés (76,2 cm)… » ; le résultat précédent reste.
6. Cocher `appareil_2.xtf` et `appareil_3.jsf`, classer : deux tableaux et « Classes non comparables… ». Ce fond est
   presque uniforme : les classes ne sont séparées que de 0,1 à 0,2 dB et ne veulent rien dire.
7. Onglet « Exports » : « Nature du fond (GeoTIFF) » et « Nature du fond, légende (CSV) ».

Refaire le point 1 avant de passer à la carte.

## 3. BathyView

OpenCPN, onglet *Direct* : « Recevoir le direct », `localhost`, port 10120. Aller vers 48,3801 N, 4,4902 O.

8. La couche arrive en quelques secondes : quatre bandes de couleur, sans mélange entre elles ni flou, à tous les zooms.
   Classer ensuite un autre journal : la carte ne garde que le dernier classement, comme la page, en une dizaine de
   secondes. Cocher ou décocher un journal sans classer ne change pas la carte.
9. **Légende** : au bord droit, au milieu de la hauteur, avec les noms, « Indéterminé », SIMULATION et la phrase de
   prudence. Présentation et emplacement : A-VALIDER Q74.
10. Curseur sur une bande : « Nature du fond : sable ».
11. Changer un nom dans la page : la légende suit en une dizaine de secondes, sans que la couche clignote.
12. Opacité de l'imagerie, inversion et palette : l'opacité agit, l'inversion et la palette ne changent pas les classes.
13. English et Русский, dans OpenCPN et dans la page.

Si OpenCPN se bloque : noter l'heure et la dernière action, et **le laisser ouvert** si possible.

Rapporter : captures de 2, 6 et 9, et tout ce qui gêne. À la fin, supprimer dans « Gestion des données » les couches de
cet essai.
