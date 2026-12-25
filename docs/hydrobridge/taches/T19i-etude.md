# T19i — étude avant code : ce que chaque attribut sépare (2026-12-24)

Données **SIMULÉES** seulement (HydroSim 0.9.17, exécuté sans modification). Calculs par le code d'OpenBathy (`PingBottom`,
`BuildSideScanMosaic`) ; analyse par des scripts hors dépôt. Fonds de HydroSim : vase, sable, gravier, roche.

**« Écart »** ci-dessous : différence des moyennes de deux fonds voisins, divisée par leur écart-type. Au-dessus de 4, ils
se séparent presque sans erreur ; au-dessous de 1, ils se confondent.

## 1. Données du dépôt : insuffisantes seules

| Données | Contenu | Manque |
|---|---|---|
| T14f (HDS) | vase et roche francs, vérité `truth_seabed` | sable, gravier, latéral |
| T14d (latéral) | fond analytique continu | vérité du fond |
| T19d (Ping 1D, Omniscan) | dureté continue, Ping 1D à 17,5 cm | fonds francs |

HydroSim sait déjà faire les fonds francs et le latéral ensemble : un jeu T19i se fabrique **sans changer HydroSim**, comme
les jeux précédents. Seules la texture et le gain manquent ([HS-5](HS-5-texture-du-fond.md)).

## 2. Sondeur vertical : `bi`, `e1`, `e2`

Voie 200 kHz, 3 072 échantillons par ping. Écart entre fonds voisins, ping par ping :

| Profondeur | `bi` vase-sable | sable-gravier | gravier-roche | `e1` vase-sable | sable-gravier | gravier-roche |
|---|---|---|---|---|---|---|
| 5 m | 7,5 | 3,7 | 1,4 | 10,2 | 3,5 | −1,2 |
| 15 m | 5,5 | 2,3 | 1,0 | 7,1 | 2,9 | −0,5 |
| 40 m | 2,7 | 1,6 | 0,0 | 3,9 | 1,7 | −0,5 |

- **Gravier et roche se séparent mal**, et `e1` les range à l'envers : l'écho de la roche est plus fort, mais plus court.
- **Le pas des échantillons compte plus que la profondeur.** Classes apprises sur le HDS à 10 m (moyennes de 10 pings), puis
  appliquées ailleurs, part juste sur 4 fonds :

| Sondeur | 5 m | 15 m | 25 m | 40 m |
|---|---|---|---|---|
| 200 kHz, 3 072 échantillons | 100 % | 100 % | 88 % | 56 % |
| 200 kHz, 1 920 échantillons | 100 % | 100 % | 60 % | 42 % |
| 200 kHz, 1 024 échantillons | 100 % | 59 % | 29 % | 25 % |
| 83 kHz, 3 072 échantillons | 100 % | 100 % | 88 % | 76 % |
| Ping 1D, échelle automatique | 32 % | 25 % | 25 % | 25 % |

  Le hasard donne 25 %. Tout reste juste jusqu'à un pas d'environ 1 cm ; les erreurs commencent entre 1 et 2 cm. Apprises
  sur place, les classes tiennent mieux (90 % à 40 m avec 3 072 échantillons).
- **Ping 1D à 35 m de portée** (17,5 cm) : même apprises sur place, 55 à 71 % de justes sur 4 fonds.
- **Ping 1D du dépôt (T19d)**, corrélation avec la dureté vraie, moyennes de 30 pings : `bi` 0,54, `e1` 0,61, **`e2` 0,07**.
- **`e2`** : sur les écrans, hors de l'image en échelle automatique au-delà d'environ 3 m de fond. Poids nul partout.

## 3. Sonar latéral : niveau et texture

Six scènes, mailles de 5 m : fonds à 8, 12 et 22 m, portées de 20 et 40 m, dunes, bandes de 260 m, frontière parallèle à la
route. Écart entre fonds voisins, scène à 12 m :

| Attribut | vase-sable | sable-gravier | gravier-roche |
|---|---|---|---|
| Niveau de la **mosaïque actuelle** (égalisée) | 0,2 | −0,1 | 0,4 |
| Niveau **sans égalisation**, une seule courbe de distance pour tout le journal | 5,7 | 5,5 | 3,7 |
| Texture (contraste ; les autres mesures se valent) | 1,1 | 0,3 | −0,1 |

- **La mosaïque actuelle ne peut pas servir** : l'égalisation glissante et la correction des rayures, faites pour une belle
  image, ramènent tous les fonds au même niveau. Il faut repartir du journal.
- **Regroupement non supervisé en 4 classes, sur le niveau sans égalisation** : 94 à 99 % des mailles justes sur les cinq
  scènes à 4 fonds, 100 % sur la scène à 3 fonds. Sur la mosaïque actuelle : 33 à 42 % (51 % pour la scène à 3 fonds, soit
  le hasard).
- **Texture seule** : 34 à 41 % sur 4 fonds. **Ajoutée au niveau, elle fait baisser** le résultat à 50 à 68 %. Cela ne dit
  rien des vrais fonds : HydroSim donne le même grain à tous (HS-5).
- **Nombre de classes trouvé automatiquement** (critère BIC) : 3 à 5 pour 4 fonds. Pas fiable.
- **Certitude calculée** : trompeuse. Quand deux fonds sont réunis dans une classe, 82 à 97 % des mailles se disent sûres à
  plus de 0,9, et un quart d'entre elles sont fausses.
- **D'un journal à l'autre** : classes d'une scène appliquées aux autres, 92 à 99 % de justes si la proportion des fonds est
  la même, **78 %** sinon : la courbe de distance dépend des fonds rencontrés. Les journaux à comparer doivent être calculés
  ensemble.

## 4. Ce que ces chiffres ne prouvent pas

HydroSim n'a ni gain automatique, ni texture propre au fond, ni végétation, ni vase sur roche, et ses niveaux par fond sont
des constantes. Sur de vrais journaux, attendre **nettement moins bien**. Un changement de gain d'un écran réel, absent du
journal, peut créer une fausse limite entre deux classes, en travers de la route.

## 5. Méthode de référence

La classification de **PINGMapper est supervisée** : réseau de neurones SegFormer entraîné sur des images de rivière, puis
appliqué ([Bodine et Buscombe, 2024](https://doi.org/10.1029/2024JH000135)). Elle ne correspond donc pas à Q56 h 1 (classes
non supervisées). La référence proche est [Hamill, Buscombe et Wheaton, 2018](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC5851640/) :
textures et mélange de gaussiennes, 2 à 5 classes, sonar de plaisance ; justes à 80 % pour le sable, 49 % pour le gravier,
61 % pour les blocs. Aucun code tiers n'est repris à ce stade.

## 6. Résultats du code (données SIMULÉES)

Latéral, 4 classes, marge « Indéterminé » de 10 %, mailles à plus de 5 m des limites :

| Scène | Justes | Indéterminées |
|---|---|---|
| 12 m, portée 40 m | 99,4 % | 3,3 % |
| 22 m | 96,2 % | 7,9 % |
| portée 20 m | 99,0 % | 5,0 % |
| dunes | 99,5 % | 3,3 % |
| frontière parallèle à la route | 100 % | 8,6 % |
| bandes longues | 98,3 % | 3,3 % |
| pente, tous les fonds aux mêmes profondeurs | 91,0 % | 7,4 % |
| **pente, chaque fond à sa profondeur (6 à 20 m)** | **67,4 %** | 15,3 % |
| deux journaux ensemble | 98,9 % | 3,1 % |

- **Profondeur** : quand chaque fond est à sa profondeur, la courbe de distance ne se sépare plus du fond. Réestimer la
  courbe (77 %), retirer le bruit ou suivre une dérive avec la profondeur : pas fiable, non retenu.
- **Fond uniforme** : 4 classes quand même, séparées de 0,1 à 0,2 dB, 14 % d'indéterminées.
- **Sondeur seul**, pas de 6 mm : 3 classes, 100 % (55 mailles) ; il ne sépare pas le gravier de la roche.
- **Saut de niveau** de ±3 dB signalé ; aucune fausse alerte sur 9 scènes.
- Avec 5 ou 6 classes pour 4 fonds : 88 à 100 % (classes voisines d'un même fond réunies).
- **`e2`** : jamais utilisé. **Texture** : à mesurer après HS-5.

## 7. Seuils des deux avertissements (Q74, données SIMULÉES)

- **« Classes très proches : le fond est peut-être uniforme »** : écart de niveau si le fond est coupé en **2** classes,
  quel que soit le nombre demandé (à 6 classes, un fond uniforme s'étale jusqu'à 2,9 dB et ne se distingue plus). Portions
  du journal d'un seul fond ou presque : 0,5 à 1,1 dB ; XTF et JSF presque uniformes : 0,3 dB ; journaux à plusieurs
  fonds : 2,2 dB au moins. Seuil : **1,5 dB**.
- **« Profondeur très variable : classes moins sûres »** : hauteur d'eau, 95e centile sur 5e centile. Scène à 67 % de
  mailles justes : 3,1 ; autres journaux au latéral : 1,4 au plus. Seuil : **2**. Rien n'a été mesuré entre 1,4 et 3,1, ni
  au sondeur seul (un journal à 5,8, justesse inconnue) : le même seuil y est repris par prudence.

## 8. Texture : première mesure (HS-5, HydroSim 0.9.18, données SIMULÉES, 2026-12-25)

Vingt scènes tirées de `essai_texture_fond.json` (copies hors de HydroSim) : 4 bandes de 120 m, 3 lignes. Niveau : code
actuel. Texture : écart-type, dans la maille de 5 m, des variations de 0,6 à 5 m en travers et de 0,6 à 5,5 m le long de la
route, **divisé par l'amplitude moyenne** (sans cela elle suit le niveau, même sans texture), puis moyenne sur 3 x 3 mailles
(15 m). Scripts hors dépôt. **Poids 0,35 non retenu : § 9.** Part des mailles justes, 4 classes non supervisées, sans marge :

| Scène | Niveau seul | poids 0,25 | poids 0,35 | poids 0,5 |
|---|---|---|---|---|
| Texture, 4 niveaux différents (5 scènes) | 97 à 100 % | 99 à 100 % | 100 % | 99 à 100 % |
| **Sable et gravier au même niveau** (2 graines) | 76 à 77 % | 98 à 99 % | 98 à 99 % | 98 à 99 % |
| … texture deux fois plus faible | 76 % | 91 % | 91 % | 91 % |
| … à 22 m de fond | 73 % | 74 % | 96 % | 96 % |
| **Chaque fond à sa profondeur** (6 à 20 m, 2 graines) | 60 à 66 % | 67 % | 89 % | 91 à 92 % |
| Tous les fonds au même niveau | 29 % | 29 % | 29 % | 44 % |
| Sans texture, 4 niveaux différents (3 scènes) | 99 % | 99 % | 97 à 99 % | 89 à 95 % |
| Sans texture, chaque fond à sa profondeur | 67 % | 67 % | 67 % | 68 % |
| Gain de l'écran + 4 dB à 60 s, avec texture | 68 % | 69 % | 70 % | 96 % |

- **La texture aide** là où le niveau échoue. Trop lourde, elle abîme le cas où il suffit : 0,35 est le compromis mesuré
  (2 points perdus au plus sans texture).
- Elle ne sauve ni un fond de même niveau partout, ni un journal au gain changé. Le saut de gain est signalé dans les deux
  scènes ; sans texture, le résultat y monte aussi à 97 %, donc la hausse ne prouve rien.
- Lissage sur 15 m utile : sans lui, 94 % au lieu de 98 %, et 91 % au lieu de 97 % sans texture. Contrepartie : limites
  entre fonds moins fines (mailles à moins de 5 m d'une limite non comptées ici).
- **Limites** : poids réglé sur ces mêmes scènes, textures **supposées** ; sable et gravier de même niveau et sans texture
  restent confondus. Roche près du nadir saturée dans HydroSim : zone déjà écartée (moins de 0,7 fois la hauteur). Cadence
  de 5 pings/s : à cadence plus lente, les rides le long de la route se verront moins (non mesuré).

## 9. Texture dans le code (Q75, données SIMULÉES, 2026-12-25)

**Correction du § 8** : le poids 0,35 était réglé sur les scènes mêmes de la mesure. Sur les neuf scènes du § 6, sans texture
et jamais utilisées pour le régler, il faisait tomber « deux journaux ensemble » de 98,9 à 76,2 % et les dunes de 99,5 à
93,8 %. Cause : chaque mesure était rapportée à sa dispersion totale ; sans texture vraie, c'était agrandir du bruit.

**Retenu** : niveau et texture rapportés chacun à leur **bruit** (écart médian entre mailles à 15 m l'une de l'autre). Un poids
de 1 est alors naturel ; stable de 0,7 à 0,85, il est mis à **0,8**. Code C++, 4 classes, marge de 10 % :

| Scène | Niveau seul | Niveau et texture |
|---|---|---|
| Texture, 4 niveaux différents (5 scènes) | 98,7 à 99,9 % | 99,7 à 100 % |
| Sable et gravier au même niveau (2 graines) | 78,6 et 79,2 % | 97,7 et 98,8 % |
| … à 22 m de fond | 76,2 % | 97,0 % |
| … texture deux fois plus faible | 78,7 % | 78,6 % |
| Chaque fond à sa profondeur, avec texture (2 graines) | 66,1 et 62,6 % | 92,3 et 88,8 % |
| Tous les fonds au même niveau | 29,8 % | 87,2 % |
| Sans texture, scènes de HS-5 à 4 niveaux (3) | 99,4 à 99,7 % | 99,4 à 99,7 % |
| Sans texture, chaque fond à sa profondeur, ou deux fonds confondus | 66,8 et 78,5 % | 65,3 et 77,7 % |
| Sans texture, scènes du § 6 (9) | 67,4 à 100 % | au pire 0,8 point de moins |
| Gain de l'écran + 4 dB en route | 68,4 % | 68,9 % |

- Avec **3** classes demandées pour 4 fonds, la scène « chaque fond à sa profondeur » sans texture perd 11 points (66 → 55 %,
  mesuré au poids 1) ; elle donne l'avertissement de profondeur.
- Texture d'une classe : écart à la moyenne de la couche, en écarts-types du bruit ; « lisse » au-dessous de −2, « marquée »
  au-dessus de 2. Sans texture vraie, toutes « moyenne » sur les scènes planes à 12 m ; faux « lisse » ou « marquée » possibles
  en eau plus profonde, en pente ou après un saut de gain.
- « Fond peut-être uniforme » : plus donné si la texture change (écart de 4 bruits ou plus entre deux classes de texture ;
  mesuré : 2,1 à 2,9 sur fond uniforme, 11,7 avec texture).
- Limite entière : textures **supposées**, aucun journal réel.
