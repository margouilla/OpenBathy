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
   presque uniforme : les classes ne sont séparées que de 0,1 à 0,2 dB et ne veulent rien dire : « Classes très proches : le fond est peut-être
   uniforme » sous chaque tableau (Q74).
7. Onglet « Exports » : « Nature du fond (GeoTIFF) » et « Nature du fond, légende (CSV) ».

Refaire le point 1 avant de passer à la carte.

## 3. BathyView

Chaque lancement du programme d'essai crée une **nouvelle session** : les couches « Nature du fond » d'un essai précédent
restent dans la base, sur la carte et dans la légende, comme celles d'un autre levé. Les supprimer d'abord (« Gestion des
données »).

OpenCPN, onglet *Direct* : « Recevoir le direct », `localhost`, port 10120. Aller vers 48,3801 N, 4,4902 O.

8. La couche arrive en quelques secondes : quatre bandes de couleur, sans mélange entre elles ni flou, à tous les zooms.
   Classer ensuite un autre journal : la carte ne garde que le dernier classement, comme la page, en une dizaine de
   secondes. Cocher ou décocher un journal sans classer ne change pas la carte.
9. **Légende** (Q74), au bord droit : noms, « Indéterminé », SIMULATION et « Classes d'écho, non vérifiées ». Souris dessus :
   appareil, part indéterminée et phrase entière. La faire glisser : elle suit, la carte ne bouge pas, et la place est
   gardée après un redémarrage d'OpenCPN. Un simple clic dessus ne fait rien sur la carte.
10. Curseur sur une bande : « Nature du fond : sable ».
11. Changer un nom dans la page : la légende suit en une dizaine de secondes, sans que la couche clignote.
12. Opacité de l'imagerie, inversion et palette : l'opacité agit, l'inversion et la palette ne changent pas les classes.
13. English et Русский, dans OpenCPN et dans la page.

Si OpenCPN se bloque : noter l'heure et la dernière action, et **le laisser ouvert** si possible.

Rapporter : captures de 2, 6 et 9, et tout ce qui gêne. À la fin, supprimer dans « Gestion des données » les couches de
cet essai.

## 4. Texture (Q75)

Ajouter `--texture "$env:TEMP\t19i_texture.sl2"` à la commande du § 1 : journal de HydroSim (HS-5, hors du dépôt), 4 bandes de
120 m, **sable et gravier au même niveau**. Seul `texture.sl2` coché (décocher les autres d'abord), « Classer les fonds… » :

14. Échos −5,3, 1,2, 1,3 et 3,8 dB ; textures lisse, marquée, moyenne, marquée ; environ 4 % de mailles indéterminées.
15. Carte : quatre bandes franches ; sans la texture, les deux du milieu seraient mélangées.
16. `fonds.sl2` : les quatre bandes d'avant, noms à redonner. `appareil_2.xtf` et `appareil_3.jsf` : toujours « peut-être uniforme ».
