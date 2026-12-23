# T19e, suite — essai à l'œil de la loupe et du contour (A-VALIDER Q70)

Données **SIMULÉES** seulement, comme l'essai de T19e ([`T19e-essai-local.md`](T19e-essai-local.md)). Rien n'entre
dans le dépôt. Commandes PowerShell, depuis la racine du dépôt.

## 0. Compiler

OpenCPN fermé :

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible hydrobridge
powershell -ExecutionPolicy Bypass -File build.ps1 -Cible bathyview -Installer
```

Le dossier `$env:TEMP\t19e` de l'essai de T19e est **réutilisé tel quel** (ses contacts et la base de BathyView
d'avant le contour : la colonne du contour y est ajoutée à l'ouverture). S'il n'existe plus : § 0 de
`T19e-essai-local.md`.

## 1. Lancer (journal seul, sans le levé simulé)

```powershell
& "build-x64\bin\Release\hydrobridge.exe" --config "$env:TEMP\t19e\conf\direct.json"
```

```powershell
Start-Process "http://127.0.0.1:10120/#echogram"
```

Puis OpenCPN, BathyView sur **la même base** que l'essai de T19e, direct reçu (`localhost`, port 10120).

## 2. La loupe (Q70 a)

Session `session`, cocher `hds.sl2`, « Modifier » l'épave (10:03:45, heure du journal).

1. Molette dans la loupe : zoom autour du pointeur ; Maj + molette : profondeur seule. L'image se refait nette
   environ 0,2 s après le dernier cran (entre-temps : l'ancienne, agrandie).
2. Glisser hors d'un trait : la vue se déplace. Au plus loin : ± 60 s autour du contact et toute la portée ; au plus
   près : 4 pings sur 2 m.
3. Boutons « − », « + », « Vue de départ ».
4. Mode « Ombre » : un clic sans bouger pose un trait ; glisser un trait le déplace ; la hauteur suit.

## 3. Le contour (Q70 b)

1. Dézoomer (« − » deux fois) jusqu'à voir toute l'épave (écho clair en biais). Mode « Contour ».
2. Cliquer 4 à 6 sommets autour de l'écho clair, puis sur le premier sommet (ou double-clic) : le contour se ferme
   et se remplit ; sous la loupe « Contour … × … m (≈ … m²) » ; la position devient « Position (centre du
   contour) » ; longueur et largeur se remplissent. Vraie épave : **20 × 5 m, cap 60°**. Attendu : longueur
   19 à 23 m, largeur 5 à 8 m (écho étalé sur l'oblique : largeur surestimée).
3. Glisser un sommet : les dimensions suivent. Saisir une longueur à la main puis déplacer un sommet : la
   longueur saisie reste.
4. « Effacer le contour » puis Enregistrer : position du point pointé. Retracer, Enregistrer.
5. « Modifier » de nouveau : le contour est là, en mode « Contour ».
6. « Exporter GPX » : description de l'épave avec « contour : 48.… -4.… ; … ».

## 4. BathyView

1. 1 à 2 s après l'enregistrement : à 1:5 000 et plus près, contour fin autour de la pastille de l'épave, de la
   couleur de la pastille, liseré blanc ; au-delà de 1:5 000 : pastille seule.
2. Clic droit, « Contacts… », l'épave : ligne « Contour de … sommets (carte à partir de 1:5 000) ».
3. Si l'épave était validée : « modifié depuis votre choix » (le contour est nouveau), toujours validée.
4. Les autres contacts (sans contour) : inchangés, choix gardés, pas « modifié ».
5. Mode nuit d'OpenCPN, puis mode OpenGL coupé (Options, Affichage) : contour toujours dessiné.

## 5. À dire

Capture de la loupe avec le contour, capture de la carte à 1:2 000 ; dimensions lues ; tout geste qui gêne
(trait posé en voulant déplacer la vue, sommet difficile à saisir, image lente à se refaire).

Limites connues (Q70 b) : image en temps × oblique, déformée selon la vitesse et le cap ; fond en pente ; un objet
haut s'étale sur l'oblique. Le contour reste une emprise approchée.
