# T19g — essais en local (XTF, EdgeTech JSF)

Ce qui n'a pas pu être fait dans le cloud (Linux, sans HydroSim, sans OpenCPN ni Windows). Trois essais,
indépendants, dans l'ordre conseillé : **A** import dans BathyView sous OpenCPN (le plus rapide, fichiers
synthétiques), **B** vrais fichiers XTF et JSF, **C** comparaison avec HydroSim (HS-2). Aucun fichier réel n'entre dans
le dépôt (ni `DATAtest`) : on rapporte seulement les sorties texte et des captures d'écran.

Commandes en PowerShell, depuis la racine du dépôt, sur la branche `t19g` (ou `main` après fusion) :

```powershell
git fetch origin
git switch t19g
git pull
```

## 0. Compiler

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible hydrobridge
```

Attendu : « Erreurs : 0 ; avertissements : 0 », tous les essais verts, dont `sonar_xtf` et `hydrobridge_sonar_mosaic`.
Outils utilisés ensuite : `build-x64\bin\Release\test_sonar_xtf.exe` et `build-x64\bin\Release\hydrobridge.exe`.

```powershell
$t = "build-x64\bin\Release\test_sonar_xtf.exe"
$hb = "build-x64\bin\Release\hydrobridge.exe"
```

Fichiers **synthétiques** (les pings de l'essai `sonar_xtf`, au large de Brest, 48°22,8' N 4°29,4' W ; aller et retour
de 60 m, fond texturé, une cible brillante à tribord) :

```powershell
& $t --dir "$env:TEMP\t19g" --garder
Get-ChildItem "$env:TEMP\t19g"
```

`essai.sl2`, `essai8.xtf`, `essai16.xtf`, `ancien.xtf`, `essai.jsf`, `poids.jsf`, `ordre.jsf` : mêmes pings ;
`coupe.xtf`, `marque.jsf`… : fichiers abîmés.

## A. Import dans BathyView sous OpenCPN (Q61 b)

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview -Installer
```

OpenCPN fermé pendant l'installation, puis lancé. Dans BathyView, onglet **Données**, cadre **Imagerie** :

1. Survoler **Importer…** : la bulle d'aide cite « Garmin .RSD, journaux XTF et EdgeTech .JSF : sonar latéral
   (StructureScan, SideImaging, SideVü, sonars de levé) ».
2. **Importer…** : la liste des types propose « Imagerie (…;*.xtf;*.jsf) » et « Journaux de sondeur (…;*.xtf;*.jsf) ».
3. Importer `essai.sl2`, puis `essai8.xtf`, `essai16.xtf` et `essai.jsf` (dossier `%TEMP%\t19g`) ; aller au large de
   Brest (48°22,8' N 4°29,4' W). Attendu : **quatre mosaïques identiques** (même texture, même cible brillante à
   tribord de l'aller, même bande sombre sous le bateau), aux bords près pour le JSF (positions arrondies à 0,18 m).
4. Importer `coupe.xtf` : la mosaïque des 3 premiers pings, ou un message clair ; `entete.xtf` : message « Journal XTF
   illisible : entête illisible ».
5. Import de **bathymétrie** (Importer… du cadre Bathymétrie) : `*.xtf` et `*.jsf` n'apparaissent pas dans les filtres
   (pas de traces : Q61 b) ; avec « Tous les fichiers », un `.xtf` ne doit donner aucune trace (noter le message).
6. Langue d'OpenCPN en anglais puis en russe : bulle et filtres traduits.

Rapporter : captures de 3 et de la bulle d'aide ; tout message inattendu.

Textes de HydroBridge (Q61 a) :

```powershell
& $hb sonar --aide --langue fr
& $hb rejeu --aide --langue fr
& $hb sonar --aide --langue en
& $hb sonar --aide --langue ru
```

Attendu : « .xtf | .jsf » dans l'usage, ligne « sonar latéral XTF (.xtf) et EdgeTech JSF (.jsf) ».

## B. Vrais fichiers XTF et JSF (Q61 f)

Où les trouver : un fichier **prêté** (testeur, collègue) ou un jeu **public** (par exemple les levés au sonar latéral
publiés par l'USGS sur sciencebase.gov ou par la NOAA sur ncei.noaa.gov, souvent en XTF ou en JSF ; domaine public).
Ces adresses n'ont pas pu être vérifiées depuis le cloud. Garder les fichiers **hors du dépôt** (par exemple `D:\essais\`).

### B1. Ce qu'OpenBathy en lit

```powershell
& $t --decrire "D:\essais\ligne.xtf" --csv "$env:TEMP\ligne_xtf.csv"
& $t --decrire "D:\essais\ligne.jsf" --csv "$env:TEMP\ligne_jsf.csv"
```

À contrôler dans la sortie :
- « lecture : jusqu'au bout » (sinon le message dit où et pourquoi) ; remarques éventuelles ;
- voie 5 présente ; fréquence (kHz) et portée plausibles (ex. 100 / 400 / 900 kHz ; 25 à 150 m) ;
- premiers pings : date et heure du levé, position dans la zone, cap, vitesse (2 à 6 nœuds), hauteur au-dessus du fond
  plausible (poisson : 5 à 20 m) ;
- « référence des niveaux » : un nombre (le niveau moyen des pings, dans le CSV, autour de 80 à 180).

Pour un JSF, la sortie commence par un **relevé brut** : nombre de messages par type, sous-système et voie ; pour les
messages 80 (données sonar), les drapeaux de validité vus dans tout le fichier, le nombre de positions non nulles et
les champs bruts du premier ping (unités des coordonnées, longitude et latitude brutes, cap, altitude) ; début des
autres messages quand il est lisible en texte (trames NMEA par exemple). Il dit si une position « nan » vient du fichier
(drapeau de position jamais levé, coordonnées nulles) ou du lecteur.

Premier essai (2026-12-13, auteur) : XTF NBP0505 (Marine Geoscience Data System) lu jusqu'au bout, deux paires
(120 et 410 kHz), 2 790 pings, **identique à pyxtf** (heure 0 ms, position 4·10⁻⁸ °, hauteur 0,5 mm) ; JSF MBARI
(Arctique, 2022, 125 kHz et sédiments 3 kHz) lu jusqu'au bout, **sans position, cap ni hauteur** : à expliquer avec le
relevé brut (sonar d'un engin sous-marin dont la navigation est souvent rangée dans d'autres fichiers).
Relevé brut du JSF MBARI : 5 693 messages ; messages 80 du latéral (sous-système 20) et des sédiments (0) avec
validité 0x0000, unités 0, coordonnées, cap, route, vitesse et altitude **tous nuls** ; aucun message NMEA ; autres
types (40, 182, 426, 428, 1065, 2043) non lus. Le fichier **n'a pas de navigation** : rien à corriger dans le lecteur.
Mosaïque impossible avec ce seul fichier (message « Journal sans position GPS »), échogramme possible.

JSF réel avec navigation (2026-12-16) : EdgeTech 6205 (données d'exemple de SonarWiz, 4 fichiers) : lecture jusqu'au
bout, positions, cap, vitesse, hauteur valides (validité 0x40EF), 520 et 1 610 kHz. Contrôle de la colonne d'eau sans
conclusion (6 m d'eau pour 75 m de portée) : sens du bâbord à juger dans BathyView.
Jugé dans BathyView le même jour : lignes raccordées (rides de sable continues), ombres des objets du côté opposé
à la route, des deux côtés : **bon sens, lecteur JSF validé**.

Sortie filtrée par `Select-String` (accents abîmés) : PowerShell relit la sortie d'un programme dans le codage de la
console ; avant le filtre : `[Console]::OutputEncoding = [System.Text.Encoding]::UTF8`.

### B2. XTF : contrôle croisé avec pyxtf (MIT, installé à part, jamais copié dans le dépôt)

```powershell
py -3 -m pip install pyxtf
py -3 tools\xtf_check.py --exe $t --xtf "D:\essais\ligne.xtf"
```

Attendu : « OpenBathy = pyxtf : OK » (même nombre de pings ; heure, position, hauteur et portée identiques).
Ce contrôle vérifie les positions des champs relevées dans pyxtf, pas l'ordre des échantillons (B3).

### B3. À l'œil : les deux bords dans le bon sens

Importer le fichier dans BathyView (comme en A3). Sur la mosaïque :
- la **colonne d'eau** (bande sombre) est **au centre**, sous la route, des deux côtés ; si elle apparaît au bord
  **extérieur** de la fauchée bâbord, l'ordre des échantillons bâbord XTF est inversé (hypothèse de `DECISIONS`, T19g) ;
- les **ombres** partent des objets vers l'extérieur ; un objet connu (quai, épave cartographiée) est du **bon côté** ;
- avec plusieurs fréquences, la mosaïque est faite avec la plus basse (Q61 c).

Si possible, comparer à l'image du logiciel d'acquisition (SonarWiz, Discover d'EdgeTech, etc.) sur la même ligne.

Le même contrôle **en chiffres** (2026-12-16) : `--decrire` finit par une ligne « colonne d'eau » : niveau moyen des
échantillons sur la largeur de la hauteur au-dessus du fond, côté centre et côté large, bord par bord, et le verdict
(« sombre au centre des deux côtés, bâbord dans le bon sens » ou « BÂBORD PROBABLEMENT À L'ENVERS »). C'est ce qui
tranche **Q63 a** :

```powershell
& $t --decrire "D:\Bathymetry\Projets\DATAtest\9_Reflectivite\MarineGeoscienceDataSystem\NBP0505\NBP050506B.XTF"
```

### B4. Dans HydroBridge (facultatif, si une session HydroBridge a enregistré le même levé)

```powershell
& $hb sonar "D:\sessions\<session>" "D:\essais\ligne.xtf" --mosaique --levier "<avant;tribord;bas>"
```

Rapporter : la sortie (recalage, nombre de pings placés, remarques) et la mosaïque `<session>\sonar\ligne.mosaique.tif`
ouverte dans BathyView. Poisson remorqué : la mosaïque par la navigation de HydroBridge est décalée du « layback »
(Q61 e) ; la mosaïque de l'import BathyView (navigation du journal) ne l'est pas.

À rapporter pour B : les sorties texte de B1, B2 et B4, des captures de B3, le modèle du sonar et le logiciel
d'acquisition (les fichiers eux-mêmes restent chez toi).

## C. Comparaison avec HydroSim (HS-2)

HS-2 se fait **dans HydroSim** (session à part, HydroSim est ton logiciel) : des écrivains XTF et JSF qui sortent les
**mêmes pings** que le journal `.sl2` du HDS du set de T14d. Message proposé pour la session HydroSim :

> HS-2 (demandé en A-VALIDER Q56 j d'OpenBathy) : ajoute à HydroSim des sorties de journal **XTF** et **EdgeTech JSF**
> du sonar latéral, en plus du `.sl2`, pour le même transducteur et les mêmes pings (set `essai_cibles_sl` réduit de
> T14d : `tests/hydrobridge/data/set_t14d.json` d'OpenBathy). Écrire d'après les spécifications publiques (XTF de
> Triton Imaging / Exail, révision 42 ou plus ; JSF d'EdgeTech 0023492 rév. S). XTF : entête de 1 024 octets, deux voies
> (type 1 bâbord, type 2 tribord, même fréquence que le `.sl2`), `NavUnits` 3 (degrés), positions du capteur =
> transducteur, `SensorPrimaryAltitude` = hauteur au-dessus du fond, échantillons de 2 octets (format 3). JSF : messages
> 80, sous-système 20, voies 0 et 1, positions en minutes × 10 000 (unités 2), altitude en mm, échantillons en enveloppe
> u16 (format 0). Marquer les fichiers comme SIMULÉS (nom de fichier ; champ texte libre si le format en a un). Ajouter
> les champs relus à la lecture croisée (`read_xtf`, `read_jsf`, comme `read_rsd`).

Puis, dans OpenBathy, en local :

```powershell
& $t --comparer "D:\hydrosim\sorties\hds.sl2" "D:\hydrosim\sorties\hds.xtf"
& $t --comparer "D:\hydrosim\sorties\hds.sl2" "D:\hydrosim\sorties\hds.jsf"
```

Attendu (corrigé le 2026-12-16 : l'attente première valait pour les fichiers synthétiques, de mêmes positions) :
- tous les pings appariés ; si le `.sl2` n'a pas l'heure du XTF (heure de l'écran), `--comparer` estime le décalage
  B − A, l'affiche et le retire ; écart d'heure résiduel de quelques ms ;
- portée identique ; position et hauteur peuvent différer du bras de levier (le `.sl2` donne la position de l'écran,
  le XTF et le JSF celle du capteur) : quelques mètres, normal ;
- **échantillons** : corrélation tribord et bâbord voisines (≈ 0,8 : niveaux 8 et 16 bits, échelle logarithmique) ;
  si « bâbord de B retourné » est la plus forte, le bord bâbord de B est à l'envers par rapport au `.sl2` (Q63 a) ;
- mosaïques : corrélation **faible** attendue (chacune placée par ses propres positions, décalées de quelques mètres :
  la texture fine ne se superpose pas) ; ce chiffre ne juge pas les lecteurs.

**Fait le 2026-12-14** (HS-2 dans HydroSim 0.9.6) : `tools/make_t19g_data.py`, essais `hydrobridge_sonar_mosaic`
et `sonar_sllib` (voir `tests/hydrobridge/data/LISEZMOI.md`, « T19g ») ; écarts trouvés : A-VALIDER **Q63**. Sur les
fichiers de HydroSim, `--comparer` donne une position écartée d'environ 5 m et une faible corrélation des mosaïques :
le `.sl2` porte la position GNSS de l'écran, le XTF et le JSF celle du transducteur (bras de levier de 3,5 m, bruit
du GNSS du journal) ; la comparaison à navigation commune est celle de `hydrobridge_sonar_mosaic`.

Message d'origine de la suite locale (pour mémoire) : une session Claude Code **locale** (avec HydroSim) peut faire
comme en T19f : `tools/make_t19g_data.py` (journaux
SIMULÉS rangés dans `tests/hydrobridge/data`, petits, reproductibles) et les ajouter à l'essai
`hydrobridge_sonar_mosaic` (`--log-xtf`, `--log-jsf`, comparés à la vérité de HydroSim comme `--log-hum` et
`--log-rsd`), puis à `sonar_sllib` (lecture croisée champ par champ). Message proposé :

> T19g, suite locale (HS-2 fait dans HydroSim) : écris `tools/make_t19g_data.py` sur le modèle de
> `tools/make_t19f_data.py` (journaux XTF et JSF SIMULÉS du set de T14d, même session, mêmes vérités) et ajoute-les à
> `hydrobridge_sonar_mosaic` (comme `--log-hum` / `--log-rsd`, `TestFormat`) et à `tools/sonarlog_check.py`. Note les
> écarts trouvés dans `DECISIONS.md` ; toute hypothèse de format démentie par HydroSim est une question à l'auteur.
