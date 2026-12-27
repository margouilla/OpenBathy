# Halmai et al. 2020 : sonar interférométrique de plaisance sur la Drave

Note de lecture du 2026-12-27. **Pistes à examiner ; seule la lecture des sondes 3D (piste 1) est acceptée par
l'auteur.** Une piste retenue passe par la voie habituelle, et par `docs/A-VALIDER.md` si elle touche l'interface.

- **Référence** : Á. Halmai, A. Gradwohl-Valkay, S. Czigány, J. Ficsor, Z. Á. Liptay, K. Kiss, D. Lóczy,
  E. Pirkhoffer, « Applicability of a Recreational-Grade Interferometric Sonar for the Bathymetric Survey and
  Monitoring of the Drava River », *ISPRS Int. J. Geo-Inf.* 2020, 9(3), 149.
  [doi:10.3390/ijgi9030149](https://doi.org/10.3390/ijgi9030149)
- **Fichier** : `ijgi-09-00149.pdf`, à côté de cette note (22,5 Mo, 21 pages, SHA-256 `f8857e50…9c57c`).
- **Licence** : CC BY 4.0 (p. 21), redistribution permise en citant les auteurs. Le PDF est ignoré par git à cause de
  son poids seulement (`.gitignore` de ce dossier).
- Les pages citées sont celles de l'article. « Chez nous » : état du dépôt au commit `2f99b88`.

## En bref

Les auteurs ont levé environ 130 km de rivière en 20 jours avec un écran Lowrance HDS-7 Gen3, un transducteur
StructureScan 3D et un GNSS RTK (p. 6, 12, 18). Ils ont écrit leur propre lecteur `.sl3` pour en tirer un nuage de
sondes sur toute la largeur de la fauchée.

L'apport principal pour OpenBathy est là : **un `.sl3` de StructureScan 3D contient une vraie bathymétrie de
fauchée, déjà calculée par l'appareil, que nous ne lisons pas.** Viennent ensuite deux idées utiles à tous les
journaux Lowrance : retrouver une position plus fine que le mètre, et se servir de l'altitude GNSS.

## Ce qui serait nouveau

### 1. Sondes de fauchée des `.sl3` (StructureScan 3D)

- **Article** (p. 12) : chaque trame 3D donne une suite de couples (`x` distance latérale, `z` profondeur), bâbord
  puis tribord, tous les 0,3048 m (1 pied). Il y a des sauts là où l'appareil juge la mesure mauvaise, et les deux
  bords peuvent avoir un nombre de points différent. Au-delà de 70° de la verticale, les points sont rejetés (p. 14).
- **Chez nous** : `SonarLog` parcourt ces trames sans les interpréter (le contrat C2 § 2 cite la voie 9, « 3D des
  `.sl3` », rangée en 255). `LogDepths` ne garde qu'une profondeur par ping, sous le bateau.
- **Intérêt** : à 3 m d'eau, une fauchée de ± 70° couvre environ 16 m de large au lieu d'une ligne (notre calcul, fond
  plat). BathyView sait déjà mettre en grille un nuage dense.
- **Ce qui manque** :
  - l'article **ne donne pas** la disposition des octets de la trame ; elle a été relevée sur un fichier réel
    (ci-dessous) ;
  - un export de référence du même journal (ReefMaster, SonarWiz…) pour contrôler les valeurs ;
  - le contrat C2 dit que le latéral ne produit pas de sondes : une voie 3D demanderait un code de voie à elle.

**Fichier réel trouvé (2026-12-27)** : `sonar-log-api-testdata.sl3` (dépôt GitHub `opensounder/sample-data-lowrance`,
gardé dans `DATAtest`, hors du dépôt ; SL3 version 1) contient 2 498 trames de voie 9. Disposition relevée, vérifiée sur
les 2 498 trames, petit-boutienne, après l'entête de trame de 168 octets :

| Position | Contenu |
|---|---|
| 0 | six u32 : taille de cet entête (76), taille du bloc 1, taille du bloc 2, taille du bloc 3, puis deux tailles dont la somme est celle du bloc 3 |
| 24 | 52 octets, nuls dans toutes les trames |
| 76 | bloc 1, puis bloc 2 : couples f32 (`x`, `z`) en pieds, `x` à partir de 0, par pas de 1 pied |
| ensuite | bloc 3 : sens inconnu (peut-être les données brutes dont parle l'article p. 9), puis 0 à 3 octets de bourrage |

- 346 358 sondes en tout, toutes positives ; fauchée de 43 m de large en médiane.
- Le champ « taille des échantillons » de l'entête ne convient pas à cette voie : il dépasse la taille de la trame dans
  1 466 trames sur 2 498. La première trame porte aussi une heure fausse (269 s au lieu de 0).

**Contrôle des valeurs (2026-12-27).** Second fichier : un journal privé, non diffusable (SL3
version 1), 111 trames de voie 9, comparées à un lidar du Shom sur un fond plat de 14 à 16 m.

| Question | Résultat |
|---|---|
| Quel bord ? | **Bloc 1 = tribord** dans le premier fichier : là où le bateau repasse (147 cases de 1 m, 20 s d'écart ou plus), les passages s'accordent à 0,33 m en médiane, contre 3,03 m avec bloc 1 = bâbord. Un seul virage. Le lecteur des auteurs (SL3Reader) place le bloc 1 du même côté par défaut, avec une option pour inverser. Le second fichier, une ligne droite sur fond plat, ne tranche pas |
| Écart au centre | Sondes 3D moins profondes que l'entête de 0,4 m (premier fichier) et 0,6 m (second), en médiane. Un retard entre voies ne l'explique pas : le décaler de ± 6 s ne change presque rien. Cause inconnue |
| Bords de fauchée | **Sondes trop hautes sur les bords.** Face au lidar, l'écart (marée comprise) passe de + 1,3 m au centre à − 1,6 m entre 60 et 70° : environ 3 m de courbure pour 15 m d'eau. Le premier fichier montre la même forme (− 0,4 m au centre, − 1,4 m vers 65°), sans référence extérieure |
| Assiette | Pente de quelques degrés d'un bord à l'autre dans le second fichier : montage ou gîte, non séparés |

**Conclusion** : les sondes sont lisibles et cohérentes, mais **pas utilisables telles quelles comme profondeurs**. Une
lecture devrait prévoir : l'inversion des bords (selon le montage), une coupure d'angle réglable et plus stricte que
les 70° de l'article (± 45° paraît prudent, à régler sur d'autres fichiers), un calage au centre sur la profondeur de
l'entête et un angle de montage. La cause de la courbure (célérité, traitement de l'appareil, montage) reste à trouver.

**Décision de l'auteur (2026-12-27)** : oui, OpenBathy doit lire les sondes 3D des `.sl3`. La tâche reste à écrire par
la voie habituelle.

### 2. Position plus fine que le mètre dans les journaux Lowrance

- **Article** (p. 10-11, fig. 7 et 8) : la position des trames est un entier en mètres, d'où une route en escalier. Les
  auteurs la reconstruisent à l'estime, de trame en trame, avec la vitesse et le cap (nombres à virgule de l'entête), et
  la recalent chaque seconde sur la trace `.usr` de l'écran, non arrondie.
- **Chez nous** : HydroBridge fait mieux quand il a enregistré la navigation du bord (T14c, T14d). Sans elle, la
  mosaïque lisse la route, mais l'import en traces garde les positions arrondies : une sonde par position, à la
  médiane des pings.
- **Piste** : la même estime, recalée sur les positions arrondies, ou sur le `.usr` s'il existe. `SonarLog` lit déjà la
  vitesse, la route et le cap. Nous ne lisons pas les `.usr`.
- **À corriger par rapport à l'article** :
  - les mètres de la grille Lowrance ne sont pas des mètres réels : il faut diviser la distance par cos(latitude), soit
    un facteur 1,44 à 46° et 1,5 à 48°. L'article n'en parle pas ;
  - la moyenne simple de deux caps (éq. 5) est fausse au passage du nord (359° et 1°) ;
  - l'éq. 7 imprimée met le même signe ± sur les deux axes : une perpendiculaire à la route demande des signes opposés.

### 3. Altitude GNSS : contrôle de qualité et niveau de l'eau

- **Article** : le fond est calculé en hauteur absolue, altitude GNSS moins la perche moins `z`. Le niveau de l'eau et la
  charge du bateau n'interviennent plus (p. 14). L'altitude sert aussi à repérer les mauvaises positions : hors bornes,
  ou à plus de 0,5 m de la médiane de la sortie (p. 11).
- **Chez nous** : la réduction par la hauteur RTK est prévue comme option (contrat C2 § 3) mais laissée hors champ de T11.
  L'altitude des trames est lue (`altitudeFt`) et rien ne s'en sert. HydroBridge écarte déjà les sauts et les positions
  figées.
- **Piste** : l'écart d'altitude comme signe supplémentaire d'une position douteuse, en RTK fixe. Le seuil de 0,5 m
  vaut pour une rivière ; en mer il faudrait suivre la marée, donc une médiane glissante.
- **Attention** : l'article parle d'altitude sur l'« ellipsoïde » (p. 10), puis sur le « géoïde WGS84 » (p. 13-14). La
  référence du champ altitude des `.sl3` est à vérifier avant tout usage vertical.

### 4. Incertitude selon l'angle du faisceau

- **Article** (p. 5, éq. 3, d'après Lurton 2000) : l'erreur est faible dans l'axe de l'antenne et grandit de part et
  d'autre (forme en papillon). Exemple calculé par nous pour une antenne inclinée à 30° : erreur relative environ 6 fois
  plus forte à 70° que dans l'axe.
- **Chez nous** : `tvu` dépend de la profondeur, de l'immersion, du pilonnement et de l'assiette, pas de l'angle.
- **Piste** : utile seulement avec la piste 1. Un terme d'angle dans `tvu`, et une coupure d'angle réglable.

### 5. Cap des fauchées

- **Article** (p. 12) : le cap brut fait se croiser des fauchées voisines. Remède : le cap du point `n+1` est la
  direction de `n` vers `n+2`, sur la route corrigée.
- **Chez nous** : la mosaïque tire déjà le cap de la route sur ± 5 m, ou prend le compas. Ce code servirait tel quel à
  la piste 1. Le cap tiré de la route reste faux quand le bateau dérive en crabe ; le compas est alors préférable.

## Ce que nous faisons déjà

| Article | Chez nous |
|---|---|
| Lecture des `.sl3`, Mercator Lowrance au rayon polaire 6 356 752,3142 m (p. 9-10) | `SonarLog`, même rayon : l'article **confirme** notre constante |
| Latéral ramené au sol sur fond plat, colonne d'eau retirée (p. 14) | `SideScan`, avec égalisation, bras de levier et assiette en plus |
| Images géoréférencées du latéral (p. 15) | mosaïque GeoTIFF et tuiles |
| Images droites, non géoréférencées, du DownScan et du latéral (p. 14-15) | échogramme de HydroBridge |
| Filtrage des sondes fausses (p. 8, 17) | `SpikeFilter` (T20), pour des routes : à revoir pour des fauchées, où les sondes voisines du fichier sont en travers |
| Rives et îles comme limites de l'interpolation (p. 13, 16) | trait de côte, contours personnels, rivage à 0 pour un plan d'eau non rattaché |
| Interpolation ANUDEM d'ArcGIS, pas de 1 m (p. 16-17) | TIN, voisin naturel, IDW ; cases interpolées marquées |

## Ce qui ne s'applique pas, ou peu

- **Calcul de l'angle par différence de phase** (p. 3-4) : l'appareil le fait lui-même. Les auteurs ont vu deux jeux de
  données brutes d'hydrophones dans le fichier (p. 9) sans les exploiter.
- **ANUDEM et krigeage** (p. 5, 16) : ANUDEM est employé à travers ArcGIS, non libre. Avec des fauchées denses,
  l'interpolation compte moins.
- **Lidar des berges, hauteurs hongroises** (p. 13) : propres à leur site ; BathyView importe déjà les données
  topographiques.
- **Plate-forme** (p. 5-8) : conseils de montage utiles à un guide, pas au logiciel. Perche à l'avant entre deux coques,
  sonde première à fendre l'eau, basculante en cas de choc ; 7 à 10 km/h ; au moins 5 passages pour 105 à 230 m de large.

## Limites de l'article

- **Précision peu établie** : un seul essai préliminaire, écart maximal de ± 0,2 m avec un monofaisceau, à un
  endroit. Les auteurs demandent eux-mêmes une vraie vérification (p. 18).
- « Dix ordres de grandeur » de points en plus (p. 19) n'est pas démontré.
- La célérité du son n'est pas abordée. Elle compte davantage pour les faisceaux inclinés que sous le bateau.
- Longueur levée variable selon les pages : 146 km (p. 1, 18), 128,6 km (p. 12), 75 à 198,6 km (p. 13).

## Pour aller plus loin

1. Trouver la cause de la courbure des fauchées : un passage aller et retour sur la même ligne, plus une ligne croisée,
   sur un fond déjà levé.
2. Demander à un testeur équipé d'un StructureScan 3D un journal `.sl3`, son `.usr` et un export de référence. Les deux
   fichiers étudiés sont de la version 1 : rien ne dit que les versions 2 et 3 rangent la voie 9 de la même façon.
3. Les JSF de l'EdgeTech 6205 (exemples SonarWiz, hors du dépôt) contiennent des messages de bathymétrie de fauchée
   (type 3000) que nous sautons. Leur format est décrit publiquement par EdgeTech : ils permettraient d'essayer la
   chaîne de fauchée avec un autre appareil.

Références citées par l'article à lire si une piste est retenue : Lurton 2000 (précision, réf. 20), Grall et Marszal 2015
(réf. 22), SonarLogAPI et node-sl2format (lecteurs publics, réf. 35 et 36 ; licences à vérifier avant tout emprunt).
Le lecteur des auteurs, [SL3Reader](https://github.com/halmaia/SL3Reader), est sous GPL 3 : à consulter, sans en copier
le code avant d'avoir vérifié la compatibilité des licences.
