# T19j — essai à l'œil de l'affichage de l'échogramme (A-VALIDER Q62, Q65)

Données **SIMULÉES** seulement : journaux de T14 et T19f (session gardée par `test_echogram`) et flux de T19d rejoués
par `tools/rejoue_t19d.py` (comme HydroSim). Rien n'entre dans le dépôt. Commandes PowerShell, depuis la racine du
dépôt.

## 0. Compiler et préparer

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible hydrobridge
$bin = "build-x64\bin\Release"
$d = "$env:TEMP\t19j"
& "$bin\test_echogram.exe" --dir $d --capture tests\hydrobridge\data\hydrosim_n2k_t14f.tsv `
  --log tests\hydrobridge\data\simule_hds_t14f.sl2 --autre tests\libs\data\sonar\simule_gen_9xx.DAT `
  --autre tests\libs\data\sonar\simule_gen.RSD --garder
# configuration de l'essai : page sur le port 10120 (celui de BathyView), enregistrement au démarrage, sonars de T19d
# (NMEA sur 10115 : 10110 est souvent pris par OpenCPN)
$c = Get-Content "$d\conf\hydrobridge.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$c.network.port = 10120
$c.record_at_start = $true
$c.connections = @(
  $c.connections[0],
  [pscustomobject]@{ name = "gnss"; kind = "udp"; format = "nmea0183"; address = "127.0.0.1"; port = 10115; silence_s = 60; retry_s = 2 },
  [pscustomobject]@{ name = "ping1d"; kind = "udp"; format = "ping1d"; address = "127.0.0.1"; port = 9090; silence_s = 60; retry_s = 2 },
  [pscustomobject]@{ name = "omniscan"; kind = "tcp"; format = "omniscan450"; address = "127.0.0.1"; port = 51200; silence_s = 60; retry_s = 2 })
$c | ConvertTo-Json -Depth 10 | Set-Content "$d\conf\direct.json" -Encoding UTF8
```

Attendu : « Tous les essais de l'échogramme réussis ».

## 1. Lancer (deux fenêtres PowerShell)

Fenêtre 1 — le levé simulé (attend HydroBridge, puis 8 min 10 s de flux, données refaites le 2026-12-19) :

```powershell
python -I -B tools\rejoue_t19d.py --nmea 10115
```

Fenêtre 2 — HydroBridge, puis la page :

```powershell
& "build-x64\bin\Release\hydrobridge.exe" --config "$env:TEMP\t19j\conf\direct.json"
Start-Process "http://127.0.0.1:10120/#echogram"
```

Pour recommencer le direct : arrêter HydroBridge (Ctrl+C), relancer `rejoue_t19d.py`, puis HydroBridge. Sans direct
(journaux seuls) : `--config "$env:TEMP\t19j\conf\direct.json"` sans lancer `rejoue_t19d.py` (les sonars restent
« en attente »).

## 2. À regarder

**Liste « Journaux »** (Q65 a, c, d)
1. Sonars en direct d'abord (`ping1d`, `omniscan` · en direct · SIMULATION), puis `hds.sl2`, `simule_gen_9xx.DAT`,
   `simule_gen.RSD`. Le premier est coché au premier lancement.
2. Cocher `omniscan` et `hds.sl2` : sous chaque journal coché, une case par voie et la ligne « Recalage : … ».
3. Décocher une voie : sa bande disparaît ; la recocher : elle revient à sa place.

**Axe du temps commun** (Q62 c)
4. Les bandes de tous les journaux cochés suivent le même glisser, la même molette, ◀ ▶, « Tout ».
5. `hds.sl2` (10:00:00 → 10:03:24 UTC) et le direct (à partir de 10:03:10 UTC depuis le 2026-12-19) : en reculant vers 10:03:15, les trois
   bandes montrent la même heure ; au-delà de 10:03:24 la bande de `hds.sl2` est vide. **Deux levés simulés
   différents** partis du même point : `hds.sl2` = T14f (2 lignes de 280 m à 20 m, vers l'est puis retour à
   y = −20 m), le direct = T19d (4 lignes de 400 m à 30 m ; le rejeu commence sur la ligne y = −30 m vers l'ouest) ;
   ils se recouvrent dans le temps, pas sur la carte : le curseur de `hds.sl2` reste au nord de la trace du direct.
6. Clic sur une bande : un seul trait de curseur, dans **toutes** les bandes ; le cadre du curseur nomme le journal
   (« hds.sl2 · Primaire · n° … · SIMULATION »).
7. Le direct : vue des 60 dernières secondes qui avance toute seule ; glisser vers le passé l'arrête, revenir au bout
   la reprend.

**Profondeur** (Q62 a, Q65 e)
8. Sans rien toucher, chaque bande s'arrête à la plus grande portée **de la vue** (Ping 1D : 0 → environ 20 m quand
   la vue n'a pas de ping à longue portée, plus quand elle en a) ; la graduation change en zoomant le temps.
9. Maj + molette sur une bande : zoom autour du pointeur (la profondeur sous le pointeur ne bouge pas) ; l'étiquette
   dit « profondeur zoomée » ; les autres bandes ne changent pas.
10. Maj + glisser vertical : la profondeur se déplace. Double-clic : retour à l'échelle automatique.
11. Tablette : deux doigts écartés à la verticale = zoom de la profondeur, à l'horizontale = zoom du temps ; deux
    doigts déplacés ensemble à la verticale = déplacer la profondeur ; double appui = échelle automatique.

**Bandes** (Q62 b, Q65 b, f, h)
12. Poignée sous chaque bande : tirer pour agrandir ou réduire (60 à 1 000 px) ; double-clic sur la poignée : hauteur
    de départ.
13. ▲ ▼ et prise ⠿ (glisser la bande) : l'ordre change ; ✕ : la bande est cachée (sa case de voie se décoche).
14. Recharger la page (F5) : journaux cochés, ordre, hauteurs, voies cachées et zoom de profondeur sont retrouvés.
    « Disposition par défaut » : ordre, hauteurs, voies et zoom remis, journaux cochés gardés.

**Autres**
15. Cocher `simule_gen_9xx.DAT` ou `simule_gen.RSD` (petits journaux de contrôle, heure imposée) : la barre de temps
    s'étend à leur heure, « Tout » montre l'ensemble.
16. Curseur depuis BathyView (Q65 g). L'entrée « Échogramme : ping le plus proche » du clic droit sur la carte
    n'apparaît que si BathyView est connecté (onglet *Direct* : « Recevoir le direct » coché, `localhost`, port 10120,
    « connecté »). Cliquer sur une bande de `hds.sl2` : le curseur magenta apparaît sur la carte près de Brest
    (48,380 N, 4,492 W) ; décocher `hds.sl2` ; zoomer la carte, clic droit tout près du marqueur, « Échogramme : ping le
    plus proche » : `hds.sl2` est recoché, la vue centrée sur le ping, le curseur posé. Connecté, BathyView range la
    session simulée (« Direct … SIMULATION ») : à retirer ensuite dans *Gestion des données*.
17. Bouton « Nuit » de la barre du haut : bandes, liste, boutons et aide lisibles. Langue de la page (liste en haut
    à droite) en English puis Русский : « Journaux », « Aucun journal coché. », « Disposition par défaut », bulles de
    ▲ ▼ ✕ ⠿ et de la poignée, « profondeur zoomée », « heure du journal, non recalée » (journaux de contrôle) et aide
    sous les bandes traduits.

Rapporter : captures de 5, 9 et 14, et tout ce qui gêne à l'usage (gestes, tailles, textes).

## 3. Ping le plus proche dans le direct et la fauchée (A-VALIDER Q66, 2026-12-18)

Mêmes lancements (§ 0 et 1 ; recompiler d'abord HydroBridge **et BathyView**, `-Installer`, OpenCPN fermé : le
décodage du curseur d'un ping du direct est dans `libs/c2`), BathyView connecté (point 16), onglet « Échogramme »
ouvert, `omniscan` coché. 17 bis : un clic sur la bande `omniscan` ou `ping1d` de la page pose le marqueur sur la
trace verte (« Échogramme hh:mm:ss UTC · SIMULATION »). Attendre que la mosaïque de l'Omniscan soit sur la carte (environ 1 min de rejeu).

18. **Bâbord** : clic droit sur l'image de la mosaïque à **bâbord** de la trace du bateau, loin de toute trace (10 à
    30 m, à plus de 8 px de la trace de `hds.sl2` qui longe le bord nord), « Échogramme : ping le plus proche » : plus de « aucun ping » ; le marqueur magenta se pose **sur la
    trace**, en face du point cliqué ; dans la page, la bande de `omniscan` est centrée sur ce ping, le curseur posé,
    la vue **cesse d'avancer seule** (revenir au bout la relance) ; le cadre du curseur nomme `omniscan`.
19. **Fin du virage** (après 10:03:24 UTC, hors de `hds.sl2`) : même geste, à bâbord et à tribord, sur la mosaïque
    du virage : un ping est trouvé, à l'heure du passage du bateau en face du point.
20. **Viser une trace** (A-VALIDER Q67 2) : clic droit **sur la route** de `hds.sl2` (T14f, au nord de la trace
    verte, à moins de 8 px ; poser d'abord un curseur dans sa bande pour la repérer) : le ping de `hds.sl2` ; à côté du trait, sur l'image : le ping de l'Omniscan. Clic droit loin de
    toute mosaïque et de toute trace : « aucun ping à moins de … m », comme avant.

Rapporter : capture de 18 (carte et page), et toute réponse inattendue (ping trop loin du point, ligne voisine choisie
alors que le point est sur la mosaïque d'une autre).
