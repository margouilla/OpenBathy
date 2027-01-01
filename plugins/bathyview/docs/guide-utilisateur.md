# BathyView — Mode d'emploi

[🇬🇧 English version](user-guide.md) · [README](../README.md) · [Nouveautés](../CHANGELOG.md#français)

> ⚠️ Logiciel en test — **ne pas utiliser pour la navigation**. Utilisez
> toujours les cartes officielles.

BathyView (nom provisoire) succède au plugin PersonalDepth. Certaines captures d'écran montrent encore le nom PersonalDepth.

BathyView affiche dans OpenCPN vos propres levés bathymétriques haute
résolution (nuages de points XYZ, grilles, TIN) sous forme de surface colorée
et ombrée, avec les sondes exactes. Les levés sont importés une seule fois dans
une base locale ; la palette, les seuils de profondeur, la zone dangereuse et
l'ombrage se règlent ensuite en direct, sans rien régénérer.

> 🧪 **Testeurs** — les encadrés comme celui-ci indiquent quoi vérifier dans
> chaque partie. Tout fonctionne, ou il y a un problème ? [Dites-le-nous](https://github.com/margouilla/OpenBathy/issues/new)
> — voir [§11](#11-signaler-un-problème) pour les informations utiles.

**Sommaire**
1. [Installation](#1-installation)
2. [Premier essai en 5 minutes (données d'exemple)](#2-premier-essai-en-5-minutes-données-dexemple)
3. [Le panneau principal](#3-le-panneau-principal)
4. [Importer un levé](#4-importer-un-levé)
5. [Gestion des données](#5-gestion-des-données)
6. [Palette et seuils de profondeur](#6-palette-et-seuils-de-profondeur)
7. [Isobathes, sondes et affichage](#7-isobathes-sondes-et-affichage)
8. [Marée](#8-marée)
9. [Imagerie du fond](#9-imagerie-du-fond)
10. [Unités et langue](#10-unités-et-langue)
11. [Signaler un problème](#11-signaler-un-problème)
12. [Questions fréquentes et limites connues](#12-questions-fréquentes-et-limites-connues)

---

## 1. Installation

Il faut **OpenCPN 5.14 ou plus récent**, avec OpenGL activé (*Options ›
Affichage › Avancé › Utiliser l'accélération graphique (OpenGL)*).

1. Prendre le fichier de votre système. BathyView n'a pas encore de version publique : utiliser le fichier ou le lien reçu, ou
   un fichier des [compilations automatiques](https://github.com/margouilla/OpenBathy/actions/workflows/build.yml?query=branch%3Amain+is%3Asuccess) (compte
   GitHub nécessaire) : ouvrir la plus récente, puis *Artifacts*, `bathyview-…`. GitHub l'entoure d'un `.zip` : le
   décompresser une fois, mais pas le fichier `.tar.gz` qu'il contient.

   | Système | Fichier `BathyView-<version>_…` |
   |---|---|
   | Windows, OpenCPN 5.14 (32 bits) | `msvc-wx32-10.tar.gz` |
   | Windows, OpenCPN 5.15 et suivants (64 bits) | `msvc-64-10.tar.gz` |
   | macOS 11 ou plus récent, Intel et Apple Silicon | `darwin-wx32-10-universal.tar.gz` |
   | Ubuntu 24.04 (PPA OpenCPN) — PC 64 bits | `ubuntu-x86_64-24.04-x86_64.tar.gz` |
   | Ubuntu 24.04 (PPA OpenCPN) — ARM 64 bits | `ubuntu-arm64-24.04-arm64.tar.gz` |
   | Ubuntu 26.04 (PPA OpenCPN) — PC 64 bits | `ubuntu-x86_64-26.04-x86_64.tar.gz` |
   | Ubuntu 26.04 (PPA OpenCPN) — ARM 64 bits | `ubuntu-arm64-26.04-arm64.tar.gz` |
   | OpenCPN en Flatpak (Flathub) — PC 64 bits | `flatpak-x86_64-25.08-x86_64.tar.gz` |
   | OpenCPN en Flatpak (Flathub) — ARM 64 bits | `flatpak-aarch64-25.08-aarch64.tar.gz` |
   | Debian 12 — PC 64 bits | `debian-x86_64-12-x86_64.tar.gz` |
   | Debian 13 (OpenCPN de trixie-backports) — PC 64 bits | `debian-x86_64-13-x86_64.tar.gz` |
   | Raspberry Pi OS 64 bits bookworm, Debian 12 ARM 64 bits | `debian-arm64-12-arm64.tar.gz` |
   | Raspberry Pi OS 64 bits trixie, Debian 13 ARM 64 bits | `debian-arm64-13-arm64.tar.gz` |
   | Raspberry Pi OS 32 bits bookworm, Debian 12 armhf | `debian-armhf-12-armhf.tar.gz` |
   | Debian 13 armhf (OpenCPN de trixie-backports) | `debian-armhf-13-armhf.tar.gz` |

   Parmi les paquets Ubuntu, Flatpak et Debian 13 armhf, seuls ceux du Flatpak et d'Ubuntu 26.04 pour PC 64 bits ont été
   essayés dans OpenCPN (chargement et dessin OpenGL, rendu logiciel).

   Le paquet Windows 64 bits a été essayé dans OpenCPN 5.15 (développement) sur un
   seul PC (bac à sable Windows, carte graphique Intel) : import du paquet et d'un fichier XYZ, affichage, fermeture et
   redémarrage.
   OpenCPN 5.14 (32 bits) et 5.15 (64 bits) pour Windows n'acceptent chacun que leur propre paquet. Installés ensemble pour le
   même utilisateur de Windows, ils partagent leurs réglages (`C:\ProgramData\opencpn`) et les plugins importés
   (`%LOCALAPPDATA%\opencpn\plugins`) : un seul des deux paquets de BathyView peut s'y trouver à la fois, et lancer l'autre
   OpenCPN peut bloquer les plugins du premier jusqu'à ce qu'ils soient importés de nouveau. Lu dans le code d'OpenCPN, non
   essayé. Le plus sûr : un seul des deux OpenCPN par ordinateur.
2. Dans OpenCPN : *Options › Plugins › Importer un plugin…*, choisir le fichier.
3. Cocher **Activer** en face de BathyView, puis *OK*.
4. Cliquer sur l'icône BathyView de la barre d'outils : le panneau
   principal s'ouvre. Le panneau s'ouvre aussi par le clic droit sur la
   carte (*BathyView…*) ; l'icône peut à la place afficher / masquer tout
   le plugin (onglet *Affichage*, cadre *Bandeau et curseur*, *Icône*).

![Plugin activé dans le gestionnaire de plugins d'OpenCPN](images/fr/01-plugin-manager.png)

> 🧪 **Testeurs — à vérifier :**
> - l'import est accepté (pas de message « plugin incompatible ») ;
> - l'icône apparaît et ouvre le panneau sans plantage ;
> - notez votre système, la version d'OpenCPN et le nom du fichier pour le
>   retour de test.

## 2. Premier essai en 5 minutes (données d'exemple)

Des fichiers de base prêts à l'emploi pour la mer d'Iroise (Litto3D®
Finistère 2014, résolution 1 m, affichés au zéro hydrographique)
permettent de voir le rendu sans rien importer. Ils ont été faits pour
PersonalDepth et BathyView les lit tels quels.

1. Télécharger les fichiers `.pdb` **et `PersonalDepth_datum.sqlite`** de la release
   [data-litto3d-finistere-samples](https://github.com/margouilla/PersonalDepth_pi/releases/tag/data-litto3d-finistere-samples)
   et les placer **dans un même dossier vide** (ex. `Documents/BathyView/base`).
2. Panneau BathyView, onglet *Données*, cadre *Dossier de la base* :
   cliquer sur **…** et choisir ce dossier. Les fichiers `.pdb` apparaissent dans la liste.
3. Sélectionner les fichiers et cliquer sur **Centrer** : la carte se place
   sur la mer d'Iroise.
4. Zoomer : la surface colorée apparaît, puis les sondes chiffrées aux grandes
   échelles.

![Données d'exemple affichées dans OpenCPN](images/fr/02-sample-rendering.png)

> 🧪 **Testeurs — à vérifier :**
> - la surface colorée et ombrée s'affiche (pas une couleur uniforme) ;
> - déplacement et zoom restent fluides ; les sondes apparaissent aux grandes
>   échelles ;
> - le curseur sur les données affiche la profondeur à côté du curseur
>   (et dans le panneau, *Curseur : …*).

### Le bandeau de palette

En bas de la carte, un bandeau présente la palette de couleurs :

```
 -10       [A][Vue]       80 m   ⚙
 ▇▇▇▇▇▇▇▇▇▇▇▇▇▇|▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇
```

| Clic sur | Effet |
|---|---|
| **A** / **M** | Palette automatique (seuils calculés d'après les profondeurs) ou manuelle |
| **Vue** / **Tout** (automatique seulement) | Seuils calculés sur la zone affichée ou sur toutes les données |
| Profondeur minimale ou maximale | Saisie d'une borne de la palette. Automatique : borne imposée (vide = calculée) ; manuel : seuils étirés sur la nouvelle plage |
| Rampe de couleurs | Choix d'un préréglage de couleurs |
| Petite rampe (à côté de ⚙) | Bascule le bandeau entre **horizontal** et **vertical** ; le bandeau vertical montre aussi les seuils intermédiaires |
| ⚙ | Ouvre le panneau principal |
| Anneaux (à côté de la petite rampe) | Menu des isobathes et des sondes : *Isobathes* (afficher), *Seuils de la palette* ou *Intervalle* (valeurs rondes, *Autre intervalle…*), *Sondes* (afficher), *Réglages des isobathes et des sondes…* (onglet *Affichage*) |

Les anneaux apparaissent dès que des profondeurs sont chargées (clairs si
isobathes ou sondes sont affichées). Couleurs de profondeur masquées, ils
restent seuls avec l'orientation et la roue (sous l'imagerie s'il y en a).
L'isobathe maîtresse, les décimales et la taille du texte se règlent dans
l'onglet *Affichage*. Le trait sur la rampe marque la profondeur de sécurité. **Faites glisser le
bandeau** à la souris pour le placer n'importe où sur la carte (la position
est gardée). Dans *Affichage*, on peut le masquer, choisir une position fixe
(en bas au centre, en haut au centre, en bas à gauche, libre) et **verrouiller
sa position**.

<img src="images/fr/11-banner_horizontal.png" alt="Bandeau horizontal" height="50"> &nbsp; <img src="images/fr/11-banner_vertical.png" alt="Bandeau vertical" height="220">

![Bandeau : borne minimale, A / M, Vue / Tout, menu des isobathes et des sondes, préréglages](images/gif/g1-banner.gif)

> 🧪 **Testeurs — à vérifier :** chaque clic sur le bandeau fonctionne (y
> compris le menu des anneaux isobathes / sondes), la carte ne se déplace pas quand on
> clique sur le bandeau ou qu'on le fait glisser, et le bandeau verrouillé ne
> se déplace pas.

## 3. Le panneau principal

Le panneau est découpé en trois onglets :

| Onglet | Contenu |
|---|---|
| **Données** | En haut : dossier de la base (bathymétrie `.pdb` et imagerie `.pdi`), *Arrêter* et ligne d'état de l'opération en cours. À gauche : liste des fichiers `.pdb` (case : afficher / masquer), **Gestion des données (import)…**, *Tout* / *Aucun*, *Centrer*, puis *Trait de côte* (§ 5). À droite : images importées, *Importer…* et réglages d'import de l'imagerie (§ 9), puis *Surfaces de référence verticale* (§ 5) |
| **Marée** | Source et moment de la marée, ligne d'information, **Courbe de marée…** (§ 8) |
| **Direct** | Réception du direct de HydroBridge, sondes du direct, source « Direct » de la session (§ 9 bis) |
| **Affichage** | Tous les réglages d'aspect, sans défilement : en haut, couches affichées et référence verticale des profondeurs (§ 5) ; à gauche, palette et seuils (§ 6), isobathes et sondes (§ 7) ; à droite, relief et lissage, imagerie (§ 9), bandeau et curseur (§ 7). |

La ligne *Curseur : …* (profondeur sous le curseur) reste affichée sous les
onglets, quel que soit l'onglet ouvert. Le dernier onglet ouvert est retenu.

![Onglet Données](images/fr/03-tab-database.png)

Le panneau prend à l'ouverture la taille qui fait tenir chaque onglet sans
défilement (dans les limites de l'écran).

Chaque réglage s'applique immédiatement sur la carte. Le panneau peut rester
ouvert pendant l'utilisation d'OpenCPN ; le fermer conserve l'affichage.

La base est découpée en **fichiers `.pdb`**, un par cellule géographique
(0,25° × 0,25° par défaut). Décocher un fichier masque sa zone, pratique pour
comparer avec la carte officielle.

> 🧪 **Testeurs — à vérifier :** cocher / décocher un fichier `.pdb` affiche /
> masque sa zone ; *Arrêter* interrompt une opération en cours.

## 4. Importer un levé

Onglet *Données* › **Gestion des données (import)…** › **Importer…**

![Fenêtre d'import](images/fr/04-import.png)

La fenêtre montre toujours les fichiers et les réglages courants ; les
réglages moins fréquents sont rangés dans des **sections repliables** dont
le titre résume le réglage en cours (ex. *▸ Coordonnées : Monde — WGS84 —
longitude / latitude*). Cliquer sur le titre pour ouvrir une section. Les
lignes qui ne servent pas au réglage choisi (fuseau UTM, fichiers de la
référence verticale…) sont masquées.

**Fichiers** — *Ajouter des fichiers…* ou *Ajouter un dossier…* (tous les
fichiers de bathymétrie du dossier et de ses sous-dossiers). Formats : XYZ
texte (`.xyz .txt .csv .dat`, tout séparateur, entêtes ignorés), grilles ESRI
ASCII (`.asc`), TIN LandXML (`.xml`), traces de sondeur GPX (`.gpx`) et
journaux sonar Lowrance / Simrad / B&G (`.sl2 .sl3`), grilles GeoTIFF
(`.tif .tiff`, lecteur intégré : le système de coordonnées est lu dans le
fichier) ; BAG si le plugin est compilé avec GDAL.

**Sondes 3D (StructureScan 3D)** — si un `.sl3` de la liste contient les
sondes 3D de l'appareil, la case *Sondes 3D de la fauchée (approchées)*
apparaît sous les fichiers. Décochée : une ligne de sondes sous le bateau,
comme pour les autres journaux. Cochée : toutes les sondes de part et d'autre
du bateau. **Ces valeurs sont approchées** : sur les journaux essayés, le fond
paraît trop haut vers les bords. *Angle gardé* limite la fauchée (45° par
défaut, soit deux fois la profondeur de large). *Angle de montage* redresse un
fond plat qui paraît en pente d'un bord à l'autre. *Inverser bâbord et
tribord* sert si le transducteur est monté à l'envers. Les sondes sont calées
au centre sur la profondeur du sondeur ; ce calage est écrit dans les
informations de la source, dans *Gestion des données*. Seuls les `.sl3` de
version 1 sont lus.

**Traces de sondeur** — GPX : points de trace, de route et waypoints portant
une profondeur (extension `gpxx:Depth` des Garmin, `gpxtpx:depth`…, en
mètres) et leur heure. SL2 / SL3 : seule la profondeur sous le transducteur
de chaque ping est lue (l'image sonar est sautée), sur le canal primaire
(sinon DownScan, sinon secondaire) ; les pings d'une même position GPS sont
réduits à leur médiane. Les coordonnées sont toujours en WGS84 et les
profondeurs en mètres (les réglages de colonnes, de sens et d'unité de Z
sont ignorés). Le **décalage Z** ajoute l'enfoncement du transducteur ; les
**hauteurs d'eau observées** corrigent chaque sonde à son heure. Pour un lac,
choisir la référence verticale *non rattachée*.

**Décalage sonde / GPS des traces** (section *Avancé*). Les journaux
enregistrent la position de l'antenne GPS (souvent dans l'écran, au poste de
barre), pas celle de la sonde (souvent au tableau arrière), et les fichiers
n'indiquent jamais si c'est corrigé. Sur une pente, une sonde est alors
décalée le long de la route : les deux sens d'un levé ne s'accordent pas,
d'où des marches entre lignes et des isobathes en dents de scie. *Traces :
décalage sonde / GPS estimé* le calcule sur les lignes parcourues en sens
opposés : d'abord sur les profondeurs (il faut une pente qui varie le long
des lignes : cuvette, haut-fond, tombant ; sur une pente uniforme, le
décalage ne se distingue pas d'un changement de niveau), sinon sur le sonar
latéral du journal. La valeur trouvée sur les profondeurs comprend aussi le
retard de la profondeur affichée par le sondeur (lissage), qui décale les
sondes de la même façon. Case cochée, les champs *avant* et *tribord* sont
grisés et montrent le décalage obtenu au dernier import (celui de la source
quand on modifie ses réglages). Case décochée, on y saisit le décalage mesuré
sur le bateau (*avant*, négatif si la sonde est en arrière ; *tribord*) ;
ces valeurs saisies s'appliquent aussi quand l'estimation échoue. Le
décalage utilisé figure dans l'analyse de la source (*Gestion des données*).

**Réglages courants** (toujours visibles)

| Réglage | Signification |
|---|---|
| Colonnes | `X Y Z` (lon lat z / Est Nord z), `Y X Z`, ou **Format personnalisé** (voir plus bas) |
| Valeurs Z | Sens : *Automatique*, *Profondeurs positives vers le bas*, ou *Altitudes* (fond négatif, ex. Litto3D) ; unité : mètres ou pieds (la base est toujours en mètres) |
| Type de données | *Automatique*, **grille** (pas régulier, déjà traitée : jamais interpolée), *sondeur monofaisceau* (routes, profils), *nuage dense* (multifaisceau, lidar), *sondes de carte*, *sondes au plomb*, *nuage de points (autre)*. Impose le résultat de l'analyse du levé et règle la distance maximale d'interpolation (voir plus bas) |
| Interpoler entre les sondes | Nuages de points seulement : surface calculée entre les sondes à l'import, avec la méthode choisie à côté : *méthode automatique* (voisin naturel pour un levé en lignes, sinon TIN), *TIN (linéaire)*, *voisin naturel (Sibson)* ou *IDW (inverse de la distance)* (voir plus bas). *Distance max* : fixe D à la main, en mètres |
| Résolution imposée | Pas horizontal de la base pour ce levé (sondes et surface interpolée). Décoché : donné par l'analyse du levé, à conseiller en général. Une résolution plus grossière que l'espacement des sondes regroupe plusieurs sondes par pixel et donne un aspect en blocs |

**Sections repliables**

| Section | Contenu |
|---|---|
| Coordonnées | Système de coordonnées des X, Y (catalogue, fuseau UTM, code EPSG ou chaîne PROJ), fichier `.prj` voisin prioritaire (voir plus bas) |
| Référence verticale | Référence des Z du fichier : zéro des cartes, niveau moyen, LAT, ellipsoïde, IGN69… (voir plus bas) |
| Hauteurs d'eau observées | Corrige chaque sonde horodatée de la hauteur d'eau d'une échelle à son heure (voir plus bas) ; s'ouvre d'office si la correction est active |
| Avancé | *Décalage* (constante ajoutée aux profondeurs, dans l'unité de Z) ; *NODATA* (valeurs à ignorer, ex. `-9999 9999`, en plus du NODATA de l'entête des grilles) ; *Bornes de Z* (ne garder que les profondeurs entre Z1 et Z2, ex. −200 à 200 m écarte les remplissages) ; *Cache binaire* (`.pdpc` à côté de la source pour un réimport rapide) |

En bas : *Date du levé imposée* et *Classe*.

**Grille ou nuage de points** — chaque fichier est analysé à l'import (le
résultat s'affiche dans *Gestion des données*, ligne *Analyse*, avec la
distance D utilisée et le nombre de pixels interpolés) :
- une **grille** (nœuds réguliers, donnée déjà traitée : Litto3D, NONNA,
  EMODnet, `.asc`…) est reconnue même en coordonnées projetées avec un bruit
  d'arrondi ou écrite en degrés ; elle est stockée à son pas, **sans
  interpolation** ;
- un **nuage de points** (lignes de sonde, sondes éparses, sondes de carte,
  points multifaisceaux ou lidar) n'a pas de pas défini : l'analyse mesure
  l'espacement entre voisins et, pour un **levé en lignes**, l'écart entre
  les lignes.

**Interpolation** — pour un nuage, une surface est triangulée (TIN) entre
les sondes et remplit les pixels sans sonde, mais **sans jamais franchir un
vide plus large que la distance maximale D** : pour un levé en lignes, D
couvre les grands écarts entre lignes (1,25 × l'écart que dépassent seulement
5 % des intervalles entre lignes) ; sinon deux fois l'espacement des sondes
(trois fois en multifaisceaux et lidar ; pour les sondes de carte et au
plomb, au moins les grands écarts courants entre sondes, plafond 1 000 m /
500 m). Les pixels interpolés sont marqués comme tels dans la base : un
pixel **mesuré** l'emporte toujours, quelles que soient la source et la
règle de priorité ; le panneau *Affichage* peut les masquer ou les
éclaircir (§ 7) ; les sondes affichées n'en viennent jamais et le curseur
indique *(interpolé)*. Choisir le *Type de données* réel si le résultat
automatique ne convient pas (ex. ancien levé au plomb), ou fixer la
*Distance max* : une valeur plus grande comble plus de vides, jamais moins.

La surface est calculée une seule fois, au pas des sondes (au plus D / 128),
et s'affiche **à l'identique à toutes les échelles** : pas de trou ni de
strie qui apparaît ou disparaît en zoomant.

**Méthode d'interpolation** — la zone remplie est la même pour toutes les
méthodes (les triangles dont aucun côté ne dépasse D) ; seules les valeurs
changent :
- **TIN (linéaire)** : un plan dans chaque triangle. Le plus rapide ; entre
  des lignes parallèles, les longs triangles étroits peuvent laisser des
  stries le long des lignes.
- **Voisin naturel (Sibson)** : mélange pondéré des sondes voisines (méthode
  de Sibson discrète), plus doux, sans arêtes de triangles.
- **IDW (inverse de la distance)** : moyenne des 3 sondes les plus proches
  dans chaque quart autour du point (12 au plus), à moins de D, pondérée par l'inverse du carré de la distance ; doux, mais
  forme des « cuvettes » autour des sondes isolées ou aberrantes.

La *méthode automatique* prend le voisin naturel pour un levé en lignes (pas
de traînées de triangles entre les lignes) et le TIN sinon. La méthode utilisée s'affiche avec l'analyse dans *Gestion des données*.
Pour en changer, réimporter le levé.

<img src="images/fr/14-interpolation_LignesSeules.png" alt="Levé en lignes sans interpolation" width="49%"> <img src="images/fr/14-interpolation_LignesInterpoles.png" alt="Même levé interpolé" width="49%">

*Lac Okeechobee (NOAA) : lignes seules, puis interpolées entre les lignes.*

> 🧪 **Testeurs — à vérifier :** un levé monofaisceau en lignes donne une
> surface continue entre les lignes mais pas au travers des grands vides ;
> un fichier grille n'est pas interpolé (l'analyse indique « grille ») ;
> temps d'import et taille de la base.

**Format personnalisé** (*Colonnes* › *Format personnalisé*, bouton
**Format…**) — pour les fichiers texte qui ne sont pas de simples X Y Z :
exports GNSS / RTK, journaux de sondeur, CSV avec entête… La fenêtre s'ouvre
d'elle-même à chaque ajout de fichiers de points texte (fichiers ou dossier),
avec l'aperçu du premier fichier ajouté, et montre les premières lignes du fichier en couleur :

- *Lignes d'entête à ignorer*, *Séparateur de colonnes* (automatique,
  espaces, virgule, point-virgule, tabulation), *Séparateur décimal* (point
  ou virgule) ;
- la colonne de **X** (longitude / Est), de **Y** (latitude / Nord), de
  **Z** (profondeur), et au besoin de la **date** (ou date et heure) et de
  l'**heure**. Sous l'aperçu, la position de la première sonde est écrite en
  clair (ex. *53,7532° N, 81,3522° E*) : quand latitude et longitude sont
  toutes deux inférieures à 90° (cas fréquent, ex. export Garmin Quickdraw en
  « latitude, longitude »), l'ordre ne peut pas être deviné ; vérifier cette
  position, et un avertissement signale une latitude polaire qui trahit des
  colonnes inversées ; *Ordre des dates* pour les dates comme 03/04/2021 ; sous la
  date, le **fuseau horaire** du fichier (décalage fixe sur UTC, ex.
  UTC+08:00, sans passage à l'heure d'été ; les dates sont ramenées en UTC) ;
- des **gabarits** facultatifs sous les colonnes, comme dans les logiciels
  d'hydrographie : date / heure avec `y M d h m s z AP` (ex. `yyyy/M/d`,
  `d/M/y h:m:s.s`, `MMM d, y`, `yyyyMMddhhmmss`), coordonnées X et Y
  (chacune son gabarit) en degrés / minutes / secondes avec `D M S X` (ex.
  `D M S.S X`, `DDMM.MX` pour le NMEA). Vide = reconnaissance automatique :
  nombre décimal, ou degrés-minutes-secondes avec symboles et lettre
  d'hémisphère (`54° 00' 28.44" N`, la colonne N/S allant en Y et la colonne
  E/W en X). *Aide sur les formats…* détaille les champs avec des
  exemples ;
- sous **Z** : le sens des valeurs (profondeurs positives vers le bas,
  altitudes positives vers le haut, ou automatique) et leur unité (mètres ou
  pieds) — les mêmes réglages que dans la fenêtre d'import ;
- *Détection automatique* devine tout d'après le fichier (les noms de
  colonnes de l'entête comme `latitude`, `lon`, `depth` sont reconnus) ; les
  cases rouges sont des valeurs illisibles pour leur rôle ;
- *Enregistrer le format… / Charger un format…* gardent un format dans un
  fichier `.pdfmt` pour les levés suivants du même type.

Avec une colonne de date, la **date du levé** de la source est la première
date du fichier (sauf date du levé imposée).

**Hauteurs d'eau observées** — pour un levé dont les sondes sont mesurées
depuis la surface de l'eau (sondeur monofaisceau sur un lac, une rivière…),
chaque sonde peut être corrigée de la hauteur d'eau lue sur une échelle
limnimétrique ou un marégraphe à l'heure de la sonde. Les fichiers de
hauteurs sont des fichiers texte, une hauteur par ligne, dans l'unité de Z :

```
[TIME],[DEPTH]
2026-11-01 05:00:00,0.35
2026-11-01 06:00:00,0.41
```

(une date seule, `2026-11-01,0.35`, convient pour des valeurs journalières).
Choisir un **fichier** ou un **dossier** : tous les fichiers `.txt`, `.csv`,
`.dat` du dossier forment une seule série (une échelle, périodes
successives). La fenêtre **Format…** (la même que pour les sondes) s'ouvre
sur le premier fichier : lignes d'entête, séparateur, colonnes et gabarits
de date / heure / hauteur, **unité** des hauteurs (mètres ou pieds),
**fuseau horaire** et convention. La hauteur à l'heure de chaque sonde est interpolée entre les
deux hauteurs qui l'encadrent ; hors de la série, la valeur extrême est
gardée pendant un pas de temps (1 heure à 1 jour), au-delà la sonde est
écartée et comptée dans le résumé d'import. Par défaut **profondeur = sonde −
hauteur** (hauteur au-dessus du zéro) ; *profondeur = sonde + hauteur* est
l'autre convention. **Courbe…** affiche la série des hauteurs en UTC
(molette : zoom sur le temps, double-clic : toute la période).

**Marégraphe…** — les hauteurs d'eau d'un marégraphe en ligne se
téléchargent sans quitter l'import ; en France, celles des marégraphes du Shom
(réseau REFMAR, Licence Ouverte). Choisir le
marégraphe (classés par distance au centre de la carte, case de recherche) et
la période des sondes (dates incluses, UTC), puis **Télécharger**. Les
fichiers (un par mois) sont rangés dans `REFMAR` du dossier des références et
le chemin est réglé tout seul : hauteurs en mètres au zéro hydrographique,
*profondeur = sonde − hauteur*, meilleure source de chaque jour (validée
10 min, sinon brute). Les fichiers REFMAR téléchargés à la main sur
data.shom.fr sont aussi reconnus tels quels. Voir
[external-data.md](external-data.md#6-hauteurs-deau-observées-des-marégraphes-en-ligne-refmar-noaa).

Les sondes portent de préférence leur date et heure : **format
personnalisé** avec une colonne date (et heure). Sondes et hauteurs sont
comparées en UTC : régler le **fuseau horaire** de chaque format sur celui
de son fichier. **Sondes sans heure** (simple fichier `lon lat profondeur`) :
la hauteur du **jour du levé** est appliquée à tout le fichier, prise à midi
dans le fuseau des hauteurs d'eau ; le jour vient de *Date du levé* ou, à
défaut, d'une date `AAAAMMJJ` dans le nom du fichier.

![Format du fichier de hauteurs d'eau](images/fr/12-water-level-format.png)

![Courbe des hauteurs d'eau observées](images/fr/13-water-level-curve.png)

> 🧪 **Testeurs — à vérifier :** un levé avec hauteurs d'eau donne les
> profondeurs corrigées attendues ; la courbe correspond à votre échelle.

![Format du fichier texte](images/fr/10-text-format.png)

**Système de coordonnées (X, Y)** — choisir dans la liste : *Automatique*
(fichier `.prj` à côté des données, sinon longitude / latitude en degrés),
WGS84, UTM, Lambert-93, CC42–CC50, nombreux systèmes nationaux, **NAD83 State
Plane** (toutes les zones des États-Unis, en mètres, pieds US ou pieds — ex.
levés de l'USACE), ou *Autre* avec un code EPSG / une chaîne PROJ. *Utiliser
le fichier .prj voisin* est prioritaire quand le fichier en a un (les `.prj`
ESRI State Plane sont reconnus ; sans code EPSG connu, la projection est lue
dans le `.prj` lui-même : Mercator, Mercator transverse — dont Gauss-Krüger —,
Lambert conique conforme, stéréographiques, avec leur ellipsoïde). Des coordonnées projetées (UTM, Mercator…)
ne se reconnaissent pas à leurs seules valeurs : sans fichier `.prj`, choisir
le système.

**Référence verticale des Z** — indiquer à quelle référence les profondeurs
du fichier sont rapportées. La base les range ensuite sous le **niveau moyen**
(voir [Référence verticale de la base](#référence-verticale-de-la-base)) :

| Choix | Pour | Fichiers nécessaires |
|---|---|---|
| *Zéro des cartes local* | Cartes, levés Shom, sondeur corrigé de la marée (ZH en France, *Chart Datum* ailleurs) | Aucun (BathyElli en France, FES2022 ailleurs, pour relier au niveau moyen) |
| *Niveau moyen (MSL)* | GEBCO, modèles océaniques | Aucun |
| *Plus basse mer astronomique (LAT)* | EMODnet | Atlas FES2022 (onglet *Marée*) |
| *Hauteurs ellipsoïdales* | Levé GNSS / RTK / PPK sans géoïde | BathyElli NM en France, sinon la MSS (`.pdgrid`) |
| *IGN69 / IGN78C → ZH* | Altitudes NGF (ex. Litto3D) | Dossier BathyElli + RAF20 / RAC23 |
| *Autre référence terrestre* ou *grille d'écart* | Vos propres grilles | Vos fichiers |
| *Non rattachée* | Lac, retenue, plan d'eau sans marée | Aucun : profondeurs gardées telles quelles |

Pour obtenir ces fichiers : onglet **Données**, **Données externes…** (§ 5) ;
détails dans [external-data.md](external-data.md#français).

**Date du levé imposée** — sinon la date est lue dans le nom du fichier
(`AAAAMMJJ`), à défaut la date du fichier. Elle sert à la règle de priorité
« plus récent ». **Classe** — étiquette libre pour regrouper les sources (ex.
`LITTO3D`, `Mes levés`) ; vide = déduite du nom du fichier.

Cliquer sur **Importer**. L'avancement s'affiche en bas de la fenêtre ;
*Arrêter* annule le fichier en cours (les fichiers terminés restent dans la
base). Les fichiers déjà présents sont détectés : importer seulement les
nouveaux, ou tout réimporter (remplacement).

> 🧪 **Testeurs — à vérifier :**
> - import d'un de vos fichiers (format, taille, système de coordonnées) ;
> - durée et mémoire pour les gros fichiers (notez la taille du fichier et le
>   nombre de sondes) ;
> - un fichier en **pieds** donne les bonnes profondeurs après import.

## 5. Gestion des données

![Fenêtre Gestion des données](images/fr/05-data-management.png)

La liste montre les sources par classe : date du levé, résolution, nombre de
sondes, rang, Z min / max, référence verticale, système de coordonnées, unité
de Z et date d'import. La case d'une source (ou d'une classe) l'inclut ou non
dans la fusion. Le cadre du bas détaille la sélection, dont la **surface
couverte** (surface des cellules de la base contenant des sondes, en km² et
NM² ; pour plusieurs sources, la somme).

| Action | Effet |
|---|---|
| **Priorité** | Règle dans les recouvrements : *Meilleure résolution, puis plus récente* (défaut), *Sonde la plus faible*, *Levé le plus récent*, *Ordre de la liste (rang manuel)*. Pas de moyenne : chaque pixel prend la valeur d'une seule source |
| ▲ ▼ | Ordre des rangs, pour la règle *rang manuel* |
| **Modifier…** (ou double-clic) | Date du levé et classe (immédiat) ; unité de Z, système de coordonnées, référence verticale (relecture des fichiers d'origine) |
| **Fiche…** | Auteur, licence, instrument, méthode et accord de partage des levés sélectionnés (voir ci-dessous) |
| **Retirer** | Retire les sources de la base (fichiers d'origine non touchés) |
| **Exporter…** | Écrit les levés sélectionnés (un fichier par levé), ou la surface que montre la carte, en GeoTIFF ou en XYZ (voir ci-dessous) |
| **Nettoyer…** | Supprime les sondes hors des bornes Z1 – Z2 (ex. remplissages) |
| **Centrer** | Centre la carte sur la sélection |
| **Classer la sélection** | Donne une classe aux sources sélectionnées |
| **Redécouper…** | Change la taille des cellules des fichiers `.pdb` (cellules plus petites = fichiers plus petits) |

> 🧪 **Testeurs — à vérifier :** changer la règle de priorité modifie
> l'affichage là où deux levés se recouvrent ; *Modifier…* de la date ou de la
> classe est immédiat.

### Fiche du levé

**Fiche…** note qui a fait un levé, avec quoi, comment, sous quelle licence, et si son auteur accepte qu'il soit partagé. Tous les
champs sont facultatifs ; un champ vide reste « inconnu », BathyView ne devine rien. **Rien n'est envoyé** : ce n'est qu'une note dans la
base. Changer une fiche ne recalcule rien.

| Champ | À savoir |
|---|---|
| **Licence** | *Autre…* ouvre un texte libre, écrit dans les fichiers exportés |
| **Instrument** | S'il est donné par HydroBridge ou par le format du fichier, il est proposé dessous ; **Reprendre** le copie dans le champ. Les journaux `.sl2` et `.sl3` ne disent pas s'ils viennent de Lowrance, Simrad ou B&G |
| **Partage** | *Non précisé* vaut refus. L'accord n'est jamais déduit de la licence ; sa date est gardée, et il peut être retiré |

Avec plusieurs levés sélectionnés, seuls les champs modifiés sont changés ; mettre le partage à *Oui* demande une confirmation.

La fiche suit le levé quand il est réimporté, quand les fichiers sont redécoupés et quand une source « Direct » est convertie.
*Retirer* un levé efface sa fiche. Les fiches sont dans `BathyView_surveys.json`, dans le dossier de la base. Un fichier `.pdb` copié
seul emporte la licence, l'instrument, la méthode et l'accord, mais ni l'auteur ni la remarque ; il contient en revanche le chemin
d'origine des fichiers importés.

> 🧪 **Testeurs — à vérifier :** remplir une fiche, réimporter le levé, fermer et rouvrir OpenCPN : la fiche est toujours là.

### Exporter un levé en GeoTIFF ou en XYZ

Sélectionner **un seul** levé, puis **Exporter…** : le fichier s'ouvre dans QGIS et les autres logiciels de cartographie.

| Réglage | Effet |
|---|---|
| **Format** | *GeoTIFF* : image, le plus compact. *XYZ* : texte, un point par pixel (et non les sondes d'origine), bien plus gros : environ 350 Mo pour 10 millions de points |
| **Coordonnées** | XYZ : WGS84 en degrés (longitude, latitude), Web Mercator ou UTM en mètres. Le fuseau UTM est celui du milieu du levé ; il n'est pas proposé pour un levé trop étendu. GeoTIFF : toujours Web Mercator |
| **Zone** | Levé entier, ou zone affichée sur la carte ; toujours à la résolution du levé |
| **Référence verticale** | Celle du levé (valeurs d'origine, à 1 ou 2 mm près sur de petits pixels), ou une autre : l'export est alors refusé si le lien manque sur une partie de la zone. Un lac n'a que la sienne. Un levé converti à l'import (IGN69…) est au zéro des cartes |
| **Valeurs** | Altitudes (fond négatif, comme GEBCO) ou profondeurs positives vers le bas ; toujours en mètres |
| **Inclure les pixels interpolés** | Décoché : seuls les pixels mesurés sont écrits. Coché : une deuxième bande (GeoTIFF) ou une quatrième colonne (XYZ) marque chaque pixel (0 mesuré, 1 interpolé) |

Chaque pixel contient la plus faible sonde (la moyenne pour une source du direct), placée au centre du pixel. Le GeoTIFF est en
Web Mercator (EPSG:3857), sans recalcul ; QGIS y affiche des pixels plus grands qu'au sol (1,5 fois à 48° de latitude).
Le fichier donne le nom et la date du levé, le sens des valeurs et la référence, jamais le chemin des fichiers d'origine : dans
QGIS, *Propriétés de la couche › Information*. La date peut être celle du fichier importé, si rien d'autre n'était connu.
Un XYZ commence par des lignes `#` qui donnent les mêmes renseignements ; leur nombre est écrit sur la première, pour les
logiciels qui demandent combien de lignes sauter. BathyView les saute seul ; à la relecture d'un XYZ en mètres, choisir à l'import le
système de coordonnées écrit dans ces lignes.
La licence, l'instrument, la méthode et l'accord de partage de la *Fiche du levé* y sont écrits, ou `unknown` s'ils ne sont pas remplis.
L'auteur et la remarque ne le sont que si la case **Écrire l'auteur et la remarque** est cochée : ils peuvent contenir des données
personnelles. **Avant de partager**, lire le rappel au bas de la fenêtre : il donne la licence et l'accord connus, sans rien bloquer.

Pour relire dans BathyView un fichier exporté en altitudes, choisir *Altitudes (positives vers le haut)* à l'import si le levé découvre beaucoup : le sens
automatique se fie à la majorité des valeurs.

> 🧪 **Testeurs — à vérifier :** dans QGIS, le levé est au bon endroit, avec les valeurs lues au curseur dans BathyView
> (même référence, signe inversé pour les altitudes).

### Exporter plusieurs levés

Avec plusieurs levés sélectionnés (Maj ou Ctrl + clic, ou une classe entière), **Levés sélectionnés** écrit un fichier par levé dans le
dossier choisi, au nom du levé ; deux levés de même nom donnent « nom » et « nom (2) ». Les réglages valent pour tous ; en UTM, chaque
fichier a son propre fuseau. Un levé hors de la zone affichée est laissé de côté. Un levé sans lien avec la référence choisie n'est pas
exporté ; les autres le sont, et la raison est donnée à la fin. Si l'export est arrêté, les fichiers déjà écrits sont gardés.

### Exporter la surface fusionnée

Dans la même fenêtre, **Surface fusionnée (carte)** écrit ce que montre la carte : dans chaque pixel, la valeur du levé prioritaire parmi
les levés visibles, selon la règle de priorité. C'est le seul choix possible si aucun levé n'est sélectionné. Un levé ou un
fichier masqué n'est pas exporté.

| Réglage | Effet |
|---|---|
| **Levés de la zone** | Ceux qui peuvent entrer dans le fichier, avec leur licence et leur accord de partage. **Avant de partager**, vérifier la licence de chacun : le fichier n'a pas de licence unique |
| **Zone** | Zone affichée, ou base entière ; un avertissement est donné si le fichier peut dépasser 1 Go |
| **Taille des pixels** | Par défaut, celle du levé le plus fin de la zone. Un levé plus grossier est répété sur ces petits pixels : le fichier grossit sans gagner en précision |
| **Référence verticale** | La même pour tout le fichier : zéro des cartes par défaut. Un pixel sans lien avec elle reste vide, et leur nombre est donné à la fin. Les lacs ne sont pas exportés |
| **Écrire de quel levé vient chaque pixel** | Ajoute le numéro du levé, dans la dernière bande (GeoTIFF) ou la dernière colonne (XYZ), et la liste des levés avec leur nom, leur date et leur nombre de pixels. Décoché : ni numéro, ni noms, seulement le nombre de levés par licence |

> 🧪 **Testeurs — à vérifier :** dans QGIS, le fichier montre la même surface que la carte, sans trou à la limite entre deux levés.

### Référence verticale de la base

Chaque source garde sa référence d'origine, mais la base range toutes les
profondeurs **sous le niveau moyen** (NM). Elle les relie aux autres
références par des surfaces calculées une fois et gardées dans le dossier de
la base (`PersonalDepth_datum.sqlite`) :

| Référence | Surface utilisée |
|---|---|
| Zéro des cartes officiel | France : ZH du Shom (BathyElli v2.1 NM − ZH) ; autres pays : fichier officiel déposé dans le dossier *Pays* (MLLW NOAA VDatum aux États-Unis…) ; ailleurs : plus basse mer astronomique FES2022 (LAT) ; sans ces fichiers : « non défini », écart nul |
| LAT | Plus basse mer astronomique FES2022, sur 19 ans |
| Ellipsoïde WGS84 | France : BathyElli v2.1 NM ; ailleurs : surface moyenne océanique (MSS CNES_CLS 2025) |

Chaque fichier `.pdb` garde aussi une copie des surfaces de son emprise : un
`.pdb` copié seul dans un autre dossier (ou partagé sans
`PersonalDepth_datum.sqlite`) apporte ses surfaces, reprises à l'ouverture de
la base, et s'affiche au même zéro des cartes.

Le rattachement des profondeurs affichées se choisit dans l'onglet
**Affichage**, cadre *Référence verticale des profondeurs* ; la référence
des données d'origine reste définie à l'import (§ 4). Les surfaces utilisées
se règlent dans l'onglet **Données**, cadre *Surfaces de référence verticale*.

- **Profondeurs** (onglet *Affichage*) : référence des profondeurs affichées (couleurs, sondes,
  isobathes, curseur). Par défaut le *zéro des cartes officiel du pays* : les valeurs
  sont celles des cartes (ENC, RNC) et une source importée au zéro des cartes
  s'affiche exactement avec ses valeurs d'origine. Avec la marée, l'affichage
  est toujours la hauteur d'eau réelle (zéro des cartes + marée).
- **MSS** (onglet *Données*, comme les réglages suivants) : fichier de la surface moyenne océanique (`.pdgrid`), pour les
  hauteurs GNSS et l'affichage à l'ellipsoïde hors de France.
- **Pays** : dossier des fichiers officiels des autres pays (grilles NOAA
  VDatum des États-Unis…), reconnus tout seuls ; changer de dossier
  recalcule les surfaces. Voir
  [external-data.md](external-data.md#5-zéro-des-cartes-officiel-des-autres-pays).
- La ligne d'information indique la référence affichée, la surface utilisée
  (ex. *ZH BathyElli v2.1*, *MLLW NOAA VDatum*, *LAT FES2022b*, *non défini*),
  dit en clair si le zéro est **officiel** (✓) ou **approché** (≈ LAT FES,
  écart possible de quelques décimètres), et liste les fichiers de référence
  trouvés.
- **Données externes…** : liste des fichiers de référence, avec leur
  producteur, leur licence et leur état (✓ installé). Les fichiers libres
  (BathyElli ZH et NM, RAF20, RAC23) se téléchargent d'un clic, ou tous à la
  fois avec *Tout ce qui manque (France)* : le plugin affiche la licence,
  télécharge sur le site du producteur, contrôle l'empreinte SHA-256,
  décompresse dans le dossier des références et propose de mettre à jour les
  surfaces ; *Vérifier les fichiers* recontrôle les empreintes des fichiers
  installés. Pour l'atlas FES2022 et la MSS (compte AVISO), *Ouvrir la page*
  explique comment les télécharger, puis *Convertir…* transforme les fichiers
  netCDF d'AVISO au format du plugin et les règle (quelques minutes pour
  FES2022, moins d'une minute pour la MSS, sans Python ; une conversion
  annulée reprend où elle s'était arrêtée) ; un fichier déjà converti se
  règle par *Choisir le fichier…*. Pour NOAA
  VDatum, *Choisir le dossier…* règle le dossier *Pays* ; la grille officielle
  du zéro des cartes d'un autre pays (VORF, HyVSEPs… en GeoTIFF, netCDF,
  `.gtx` ou `.asc`) se convertit par *Convertir…* et se range dans ce dossier. *Mettre à jour la
  liste* récupère le catalogue à jour sur le dépôt du plugin.
- **Mettre à jour les surfaces** : après avoir ajouté ou changé BathyElli,
  l'atlas FES2022 ou la MSS, recalcule les surfaces et corrige les sources
  concernées. L'affichage au zéro des cartes d'une source importée au zéro
  des cartes ne change pas.
- **Migrer la base…** (bases créées par PersonalDepth avant la version 0.1.0-beta.10, au ZH) :
  à l'ouverture, BathyView propose de ramener ces bases au niveau moyen.
  Les fichiers `.pdb` sont d'abord copiés dans `backup_before_MSL` (dans le
  dossier de la base). Sans migration, la base reste affichée telle quelle,
  mais l'import est bloqué. Une base migrée ne doit plus être ouverte avec
  une version antérieure du plugin.

![Fenêtre Données externes](images/fr/16-external-data.png)

![Conversion d'un fichier AVISO en cours](images/fr/17-conversion.png)

Le **Nettoyage** (bornes Z1 – Z2) compare les profondeurs au zéro des cartes
local, comme les cartes.

> 🧪 **Testeurs — à vérifier :** après migration, les profondeurs au zéro des
> cartes sont identiques à celles d'avant ; *Niveau moyen* les augmente de la
> hauteur du NM au-dessus du ZH (environ 4 m à Brest) ; un fichier GEBCO
> importé au *niveau moyen* s'affiche au zéro des cartes.

### Trait de côte

Entre deux lignes de sondes, la surface interpolée peut enjamber une île ou
une pointe. Le cadre *Trait de côte* de l'onglet **Données** l'évite :

- **Dossier** : dossier des fonds de carte téléchargés par le gestionnaire de
  cartes d'OpenCPN, **OSMSHP** (polygones de terre d'OpenStreetMap,
  `basemap_*.shp`, conseillé : précis à quelques mètres) ou **GSHHG**
  (`poly-*-1.dat`, plus grossier : trait parfois décalé d'une centaine de
  mètres, petites îles absentes). Le dossier qui contient les deux convient :
  OSMSHP est préféré, dans sa meilleure qualité présente (`full`, puis `high`…).
- **Pas de surface interpolée sur la terre** : à l'import, les pixels
  interpolés situés sur la terre sont retirés. Les sondes mesurées sont
  toujours gardées (levés d'estran, Litto3D).
- **Personnels** : traits de côte de l'utilisateur, en plus du fond (ou
  seuls) : KML / KMZ dessinés dans Google Earth, shapefiles (polygones ou
  polylignes, système lu dans le `.prj`, y compris un Mercator ou un
  Lambert personnalisé exporté par QGIS ; une polyligne refermée — premier
  point = dernier — compte comme un polygone) et GeoPackage (`.gpkg`). Plusieurs
  fichiers : les séparer par `;` ou les ajouter avec *…*. Le **côté eau** des
  polygones est celui des sondes : un polygone qui entoure les sondes trace
  l'eau (contour d'un lac, ses îles dessinées à l'intérieur), un polygone
  sans sondes trace la terre (îles, côte). Les lignes servent de rivage pour
  l'isobathe 0 ci-dessous.
- **Plans d'eau non rattachés : rivage = isobathe 0 de l'interpolation** :
  pour les sources importées en référence *non rattachée* (lac, retenue), la
  surface interpolée descend vers 0 m au rivage au lieu de s'arrêter à la
  dernière ligne de sondes. Aucune sonde n'est ajoutée à la base : le rivage
  ne sert qu'au calcul, et seulement jusqu'à la distance D des sondes.
- **Appliquer aux sources** : retire l'interpolation sur la terre des sources
  déjà importées. Pour la retrouver, réimporter la source. L'isobathe 0 ne
  s'applique qu'à l'import (réimporter la source pour en profiter).

**Plans d'eau absents du fond** : les petits lacs, retenues et rivières sont
rangés en terre par OSMSHP et GSHHG. Quand la plupart des sondes mesurées
d'un levé tombent sur la « terre », le fond n'est pas appliqué à ce levé
(mention dans les informations de la source) : dessiner alors le contour du
plan d'eau en KML pour retrouver un masque.

Voir [external-data.md](external-data.md#français) pour télécharger ces fonds
et préparer un trait de côte depuis OpenStreetMap.

> 🧪 **Testeurs — à vérifier :** un levé en lignes autour d'une île ne la
> couvre plus ; les sondes mesurées sur l'estran restent affichées ; un levé
> de petit lac garde son interpolation ; avec un contour KML du lac, la
> surface descend vers 0 au bord.

## 6. Palette et seuils de profondeur

Onglet **Affichage**, cadre *Palette et seuils de profondeur* (à gauche).

![Onglet Affichage](images/fr/06-palette.png)

![Palette modifiée en direct](images/gif/g2-palette-live.gif)

- **Préréglages** : *TimeZero PBG (bleus)*, *Carte marine (paliers)*,
  *ENC OpenCPN (S-52)* (les couleurs de profondeur des cartes vectorielles
  d'OpenCPN, avec les isobathes peu profonde / de sécurité / profonde réglées
  dans *Options › Cartes › Cartes vectorielles*), *Arc-en-ciel*, *Sécurité
  tirant d'eau*, *Niveaux de gris*. Toute modification passe en
  *(personnalisée)*.
- **Dégradé continu** ou **Paliers**.
- **Tableau** : une ligne par seuil (profondeur, couleur). Modifier une
  profondeur directement, double-cliquer sur une couleur pour la changer ;
  *+ seuil* / *− seuil*.
- **Importer .cpt… / Exporter .cpt…** : palettes GMT.
- **Dossier de palettes** : toutes les palettes sont des fichiers `.cpt`
  d'un même dossier (*Dossier de palettes…* pour le choisir), palettes
  d'origine comprises : elles y sont écrites la première fois, puis se
  modifient, se renomment ou se suppriment comme les autres. Seule *ENC
  OpenCPN (S-52)* reste à part, car elle suit les isobathes réglées dans
  OpenCPN. *Enregistrer la palette…* range la palette affichée (seuils,
  couleurs, paliers ou dégradé, zone dangereuse) dans le dossier ; les
  palettes GMT `.cpt` qui y sont copiées sont aussi proposées. *Restaurer les
  palettes d'origine* réécrit les palettes livrées (les fichiers du même nom
  sont remplacés). La liste est la même dans le panneau et dans le menu de la
  rampe du bandeau.
- **Automatique** : N seuils répartis entre la profondeur minimale et maximale
  de *toutes les données* ou de la *zone affichée* (recalculé quand la carte
  bouge), *valeurs rondes*, *min imposé* / *max imposé* facultatifs (ex. min
  imposé 0 m : la palette couvre seulement les fonds). Modifier un seuil à la
  main désactive le mode automatique.
- **Zone dangereuse si prof. < X** : surcouche des zones moins profondes que
  votre tirant d'eau plus une marge ; l'isobathe de sécurité rouge la suit.

Les profondeurs sont positives vers le bas ; les valeurs négatives sont
au-dessus de la référence affichée (estran, terre).

> 🧪 **Testeurs — à vérifier :** chaque changement de palette est immédiat
> sur la carte (sans rechargement) ; la zone dangereuse correspond à la
> profondeur choisie.

## 7. Isobathes, sondes et affichage

![Isobathes et sondes](images/fr/07-contours-soundings.png)

Onglet **Affichage**, cadre *Isobathes et sondes* (sous la palette).
Les libellés sont courts ; chaque réglage a sa bulle d'aide.

**Isobathes** — *Isobathes* (afficher) et leur couleur ; niveaux à
*Intervalle régulier* ou sur les *Seuils de la palette* ; *Valeurs* sur les
lignes (chiffres pleins, à la couleur des lignes) ; *Intervalle* ;
*Maîtresse* tous les N unités (trait épais) ; *Lissage des lignes*
(purement graphique). Aucune ligne n'est tracée dans les trous du levé.
L'isobathe de sécurité (rouge) suit la zone dangereuse de la palette.

**Sondes chiffrées** — *Sondes* (afficher) : sondes exactes (la plus
faible par case d'écran), jamais prises dans les zones interpolées ;
*Espacement* (écart minimal entre deux sondes à l'écran) ; *Décimales* ;
*Taille du texte* (sondes et valeurs des isobathes).

**Relief, bandeau et curseur** (colonne de droite de l'onglet *Affichage*,
voir la capture du § 6)

![Zones interpolées : masquer, éclaircir, curseur](images/gif/g3-interpolation.gif)

| Réglage | Effet |
|---|---|
| Opacité | Transparence de la surface colorée sur la carte |
| Ombrage | Ombrage du relief et son intensité |
| Exagération | Exagération verticale : accentue le relief de l'ombrage |
| Adoucir | Lisse l'ombrage seul (couleurs, isobathes et sondes gardent les vraies profondeurs) |
| Lissage | Interpolation : couleurs fondues entre les mailles |
| Zones interpolées de la base | Affiche la surface interpolée à l'import entre les sondes ; *plus claires* éclaircit ses couleurs |
| Bandeau | Bandeau de palette sur la carte et sa position ; *Verrouiller* sa position |
| Lecture au curseur | Profondeur et source à côté du curseur |
| Icône | Icône de la barre d'outils : *ouvre ce panneau* (défaut) ou *affiche / masque BathyView* (bathymétrie, imagerie et bandeau d'un clic ; le panneau s'ouvre alors par le clic droit sur la carte, *BathyView…*, la roue du bandeau ou *Options › Plugins › Préférences*) |

**Jour, crépuscule, nuit** — BathyView suit le mode de couleurs d'OpenCPN
(touche *F5*), sans réglage. Couches et légendes sont assombries ensemble :
une couleur du bandeau est toujours celle de la carte. Sondes et isobathes
deviennent claires à bord sombre ; SIMULATION reste rouge. Seul l'affichage
change : le tableau de la palette est assombri comme la carte, mais la couleur
de jour paraît quand on la modifie, et c'est elle qui est enregistrée. Les
messages et les choix de fichier ou de couleur gardent les couleurs du système.
Sous macOS et quand le système est déjà en couleurs sombres, OpenCPN ne change
pas le fond des fenêtres, BathyView non plus.

> 🧪 **Testeurs — à vérifier :** isobathes et sondes lisibles, sans trop de
> chevauchements, de jour comme de nuit ; la lecture au curseur donne la même valeur que la sonde
> sous le curseur.

## 8. Marée

![Onglet Marée](images/fr/08-tide.png)

![Curseur de marée ±12 h](images/gif/g4-tide.gif)

Sans marée, les profondeurs sont affichées dans la référence choisie (onglet
*Affichage*, par défaut le zéro des cartes local). Le cadre *Marée* ajoute la
hauteur d'eau d'un moment donné au zéro des cartes, pixel par pixel :

- **Source** : *Stations de marée OpenCPN* (hauteur unique de la station la
  plus proche ; les données de marée d'OpenCPN doivent être activées) ou
  *FES2022 maillé* (hauteur variable sur la zone ; nécessite l'atlas converti,
  voir **Données externes…** et [external-data.md](external-data.md#français)), ou
  *Marégraphe ou port en ligne* (voir plus bas), ou *Sans marée (lac, rivière)* : aucune marée, ni à
  l'affichage ni pour le direct de HydroBridge.
- **Moment** : *Aucune — profondeurs au zéro hydrographique*, *Hauteur d'eau
  actuelle (heure du PC)*, ou *Date et heure choisies* avec le curseur ±12 h
  par pas de 15 min.
- La ligne d'information donne la hauteur utilisée, la station ou l'étendue
  FES2022 sur la zone.

**Marégraphe en ligne** (France : réseau REFMAR du Shom ; États-Unis : NOAA
CO-OPS) — la hauteur d'eau
**mesurée** par un marégraphe, surcote comprise, au lieu d'une prédiction :
- *le plus proche* : le marégraphe le plus proche du centre de la zone
  affichée, tous réseaux confondus ; décoché, celui choisi avec **Choisir…**
  (réseau, liste classée par distance, case de recherche) ;
- *Hauteur d'eau actuelle* : la dernière mesure, reprise toutes les 5 minutes
  en tâche de fond (la ligne d'information donne l'heure de la mesure ; elle
  est gardée 30 minutes au plus ; pendant un téléchargement, la courbe de
  marée affiche « Téléchargement des mesures… ») ;
- *Date et heure choisies* : la mesure de ce moment, dans le passé seulement
  (aucune mesure dans le futur : prendre FES2022 ou les stations OpenCPN) ;
- comme une station, une seule hauteur pour toute la zone : valable près du
  marégraphe (au-delà de 30 km, la ligne d'information le signale) ;
- les mesures récentes sont brutes, pas encore validées par le Shom ; une
  connexion Internet est nécessaire, les mesures téléchargées restent dans le
  dossier des références (`REFMAR`) et servent aussi à l'import.
- Nouvelle-Zélande : réseau *GeoNet* (mesures, zéro du marégraphe estimé) et
  réseau *LINZ* (marée prédite des ports principaux, dates à venir
  possibles) ; voir [external-data.md](external-data.md).

![Choix d'un marégraphe en ligne](images/fr/18-tide-gauge-choice.png)

**Courbe de marée…** ouvre une fenêtre indépendante : hauteur d'eau en fonction
du temps pour chaque point de marée utilisé (la station OpenCPN, ou jusqu'à
9 points FES2022 — NO, N, NE, O, Centre, E, SO, S, SE — répartis sur vos
données ; avec un marégraphe, ses mesures et la prédiction de la station
OpenCPN voisine, nommée avec son fichier de marées, par exemple
*Prédiction OpenCPN (HARMONIC)*, pour voir la surcote).

![Courbe de marée : mesures du marégraphe et prédiction de la station OpenCPN](images/fr/19-tide-curve-gauge.png)

La prédiction est la seule marée astronomique, alors que le marégraphe
mesure le niveau réel (surcote ou décote dues au vent et à la pression,
variations saisonnières, montée du niveau de la mer depuis la période de
calcul du zéro de la station) : un écart entre les deux courbes est normal.
**Problème connu (en cours d'analyse) :** sur les côtes des États-Unis, Est
comme Ouest, les prédictions des stations `harmonics-dwf` d'OpenCPN sont
partout environ 0,3 m (1 ft) sous les mesures de la NOAA, avec la même forme
et les mêmes heures. Un écart aussi uniforme désigne le zéro de ces stations
dans le fichier de marées plutôt que la météo ; en attendant, préférer le
marégraphe en ligne pour la hauteur réelle aux États-Unis.

**Zéro des stations OpenCPN** — chaque station des fichiers de marées
d'OpenCPN (`HARMONIC`, `.tcd`, ou un jeu ajouté comme HARMONIC V10) a son
propre zéro et son niveau moyen, qui peuvent différer du zéro des cartes de
quelques décimètres. Exemple : à Le Conquet, la station TICON livrée avec
OpenCPN est rapportée au « LAT » de TICON, environ 0,34 m au-dessus du ZH du
Shom : ses hauteurs sont trop faibles d'autant (profondeurs affichées trop
faibles). En France, préférer *FES2022 maillé* (rapporté au ZH du Shom par
BathyElli) pour une prédiction, et le *marégraphe en ligne* pour la hauteur
réelle.

![Fenêtre Courbe de marée](images/fr/09-tide-curve.png)

- Cliquer sur un point de la légende pour afficher ou masquer sa courbe.
- *Bornes automatiques* : un cycle de marée (24 h 50) autour du moment
  choisi ; modifier une borne (dates, hauteurs) passe en bornes manuelles.
- Le trait rouge marque le moment choisi (en direct en mode *Hauteur d'eau
  actuelle*).

> 🧪 **Testeurs — à vérifier :** la hauteur de la station correspond à la
> fenêtre de marée d'OpenCPN ; le trait rouge de la courbe suit le moment
> choisi dans le panneau.

## 9. Imagerie du fond

BathyView affiche l'**imagerie du fond** : réflectivité,
rétrodiffusion ou mosaïques de sonar latéral, par exemple les mosaïques
diffusées gratuitement par l'Ifremer, Infomar ou EMODnet. Les images sont
importées une fois dans une base d'imagerie (fichiers `PD_*.pdi`, dans le
même dossier que les fichiers `.pdb` de la bathymétrie). Les valeurs
d'origine (dB, niveaux de gris) sont conservées, comme les profondeurs pour
la bathymétrie.

**Import.** Cliquer sur *Importer…* et choisir un ou plusieurs fichiers
GeoTIFF (`.tif`, `.tiff` : dB en réels, niveaux de gris 8 ou 16 bits,
palette). Le système de coordonnées est lu dans le fichier. Les mosaïques ont
souvent un fond uniforme blanc (255) ou noir (0) autour du levé. Ce fond est
détecté automatiquement et écarté. Au besoin, choisir *aucun* ou *valeur :*
dans *Fond hors levé à l'import*. Une mosaïque de 50 millions de pixels
s'importe en 20 s environ.

**Sonar latéral des sondeurs de plaisance.** *Importer…* accepte aussi les
journaux Lowrance / Simrad / B&G (`.sl2`, `.sl3`) enregistrés avec une sonde
de sonar latéral (StructureScan, SideImaging). Les lignes du sonar sont
assemblées en mosaïque :

- la hauteur au-dessus du fond est lue sur l'image même (premier écho du
  fond), à défaut prise dans la profondeur du journal ;
- la distance oblique est ramenée à la distance au sol et chaque ping est
  rééchantillonné au sol ; la colonne d'eau est écartée ;
- les positions sont interpolées entre les points GPS et la route est
  lissée ; le cap vient de la route (le journal a rarement un compas) ;
- les rayures (un ping plus clair ou plus sombre que ses voisins) sont
  corrigées ;
- les traits brefs sur un seul ping (parasites des autres sondeurs) sont
  retirés ;
- *Égaliser* (coché par défaut) donne la même luminosité moyenne du centre
  au bord de la fauchée, malgré les changements de gain ou de portée pendant
  le levé, et coupe le bruit au-delà de la portée acoustique ;
- là où les lignes se recouvrent, la partie au signal fort de chaque ligne
  l'emporte sur les bords faibles de ses voisines.

**Décalage sonde / GPS.** Le journal donne la position de l'antenne GPS,
souvent intégrée à l'écran au poste de barre, alors que la sonde est en
général au tableau arrière : les deux sens d'une ligne sont alors décalés
l'un de l'autre et la mosaïque est floue là où les lignes se recouvrent.
*Décalage sonde / GPS estimé* le calcule sur les lignes parcourues en sens
opposés (comme le « patch test » des hydrographes : une même tache du fond
vue des deux sens est décalée de deux fois l'écart). Il faut des
allers-retours sur un fond reconnaissable (roches, rides, herbiers). Case
cochée, les champs *avant* et *tribord* sont grisés et montrent le décalage
obtenu sur le dernier journal importé. Case décochée, on y saisit le
décalage mesuré : sonde *vers l'avant* de l'antenne (négatif si elle est en
arrière) et *vers tribord* (négatif vers bâbord) ; ces valeurs s'appliquent
aussi quand l'estimation échoue. Une mesure au demi-mètre près sur le bateau suffit.
Le décalage utilisé est indiqué dans les informations de l'image.

**Réglages d'import.** Le fond hors levé, le pixel, l'égalisation et le
décalage sonde / GPS ne s'appliquent qu'à l'import. Pour les appliquer à une
image déjà dans la base, la sélectionner et cliquer sur **Réimporter la
sélection** : le fichier d'origine est relu et la nouvelle image remplace
l'ancienne (même date, même classe). Palette, contraste et gamma se règlent
dans l'onglet *Affichage* et s'appliquent tout de suite.

*Sonar : pixel (m)* règle le pas de la mosaïque ; 0 = automatique
(portée / 400, entre 0,1 et 1 m). Pour un levé très étendu, le pas est
élargi pour limiter la mémoire (indiqué dans les informations de l'image).
Les journaux sans canal de sonar latéral (sonar 2D et DownScan seulement)
sont refusés avec un message. Les profondeurs de ces mêmes journaux
s'importent en bathymétrie depuis *Gestion des données*.

![Mosaïque de sonar latéral d'un sondeur de plaisance (palette cuivre)](images/fr/15-sidescan-mosaic.png)

*Mosaïque assemblée depuis un journal `.sl3` (palette cuivre, contraste
automatique sur la zone affichée) ; bathymétrie masquée, le bandeau ne garde
que la rampe de l'imagerie.*

Les images importées et les réglages d'import sont dans l'onglet *Données*,
cadre *Imagerie* ; les réglages d'affichage des deux couches sont réunis
dans l'onglet *Affichage*.

**Couches** (onglet *Affichage*). Les interrupteurs *Bathymétrie* et *Imagerie* affichent ou
masquent chaque couche. *Imagerie sous / au-dessus de la bathymétrie* choisit
la couche du dessus. Son opacité règle ce qui transparaît de la couche du
dessous. Isobathes, sondes, bandeau de palette et lecture au curseur restent
toujours au-dessus ; isobathes et sondes restent affichées (si elles sont
cochées) quand les couleurs *Bathymétrie* sont masquées, par exemple pour
lire les profondeurs sur une mosaïque.

**Rendu** (onglet *Affichage*, cadre *Imagerie*). Chaque image est étirée pour l'affichage entre ses valeurs à 2 %
et 98 %, mesurées à l'import : des images d'unités différentes s'affichent
ainsi ensemble. Les réglages suivants agissent sur cet étirement et
s'appliquent aussitôt, sans rien relire :

- *Palette* : niveaux de gris, cuivre ou sépia ; *Inverser* affiche la
  réflectivité forte en sombre.
- *Noir à (%)* et *Blanc à (%)* : contraste, en pourcentage de
  l'étirement.
- *Gamma* : plus de 1 éclaircit les tons moyens, moins de 1 les assombrit.
- *Opacité* et *Lissage* (interpolation entre pixels).

*Contraste automatique* (comme la palette automatique de la bathymétrie)
place le noir et le blanc aux valeurs à 2 % et 98 % de la *zone affichée*,
ou à l'étirement d'import de chaque image (*toutes les images*) ; déplacer
une borne repasse en manuel.

**Bandeau.** Quand l'imagerie est affichée, le bandeau de palette reçoit une
seconde rampe, grise, sous les couleurs de profondeur (ou seule si la
bathymétrie est masquée) : bornes noir et blanc en % de l'étirement (clic
pour les saisir), **A** / **M** contraste automatique ou manuel, **Vue** /
**Tout**, et un clic sur la rampe grise ouvre la palette (niveaux de gris,
cuivre, sépia) et *Inverser*.

La lecture au curseur donne la valeur d'origine et l'image, par exemple
`Imagerie -18.4 dB [mosaique_BS.tif]`, après la profondeur quand les deux
couches sont affichées.

La liste montre les images importées : affichage, plage de valeurs, taille du
pixel et date. *Afficher / masquer*, *Zoom* (ou double-clic) et *Retirer*
agissent sur la sélection. Retirer une image ne touche jamais au fichier
d'origine.

> 🧪 **Testeurs — à vérifier :** un journal `.sl2` / `.sl3` avec sonar
> latéral donne une mosaïque calée sur la carte (pontons, corps-morts,
> bancs) ; merci d'indiquer le modèle du sondeur et une capture.

> 🧪 **Testeurs — à vérifier :** importer une mosaïque de réflectivité ; son
> fond blanc ou noir disparaît ; le curseur indique des dB ou des niveaux ;
> l'ordre et l'opacité des deux couches modifient aussitôt la superposition.

## 9 bis. Direct de HydroBridge

[HydroBridge](../../../apps/hydrobridge/README.md) acquiert les sondes à bord ; BathyView les reçoit en direct
par le réseau du bord (onglet **Direct**) et les range dans sa base.

**Onglet Direct**

| Réglage | Rôle |
|---|---|
| *Recevoir le direct de HydroBridge* | coché par défaut ; sans HydroBridge joignable, rien ne change |
| *Adresse de HydroBridge*, *Port* | `localhost` et `10120` par défaut (HydroBridge sur le même ordinateur) |
| *Afficher les sondes du direct* | points de la session en cours, colorés par la palette (douteuses cerclées, rejetées grises), profondeurs **sous la surface**, sans marée |
| *Inclure les sondes douteuses* | décoché par défaut : seules les sondes valides vont dans la base ; les rejetées jamais |
| *Pas de la grille du direct* | 2, 5 ou 10 m (5 m par défaut) ; vaut pour les sessions suivantes |
| *Effacer les sondes du direct* | retire les points de la carte (la source de la base reste) |

La ligne *Source* résume la session en cours, par exemple :
« Source : Direct 2026-12-01 09:12 — 12 345 sondes, grille il y a 12 s, marée : FES2022 ».
Elle est écrite en **orange** quand la source est « sans marée » ou qu'une mise en grille a échoué.

**Une source par session.** Chaque session de HydroBridge devient une source de la base courante, nommée
« Direct AAAA-MM-JJ hh:mm » (heure UTC du début), de classe « Direct ». Elle se gère dans *Gestion des
données* comme toute source (masquer, supprimer, priorités) et reste après la fermeture d'OpenCPN. Une base
doit être ouverte (onglet *Données*) ; sinon la ligne *Source* le signale et les sondes ne sont que dessinées.

**Marée.** HydroBridge envoie des profondeurs sous la surface. Chaque sonde est ramenée au zéro des cartes par la
marée de l'onglet *Marée* (§ 8 : stations OpenCPN, FES2022 ou marégraphe), **à l'heure de la sonde** (hauteur
calculée à chaque minute et interpolée), même si la marée n'est pas appliquée à l'affichage. Si aucune marée
n'est disponible au début de la session (*Sans marée (lac, rivière)* choisi, station d'OpenCPN la plus proche à plus de 30 km,
stations d'OpenCPN éteintes, pas d'atlas FES2022, pas de marégraphe),
la source est rangée **non rattachée, sans marée** (comme un lac) : son nom finit par « (sans marée) ». Avec un
marégraphe, les sondes plus récentes que la dernière mesure diffusée attendent la suivante (« sondes en attente
de marée »).

**Mise en grille.** Toutes les 30 s et à la fin de la session, les nouvelles sondes sont ajoutées à la source :
moyenne des sondes de chaque pixel, **sans interpolation** (seuls les pixels mesurés). La carte montre les
sessions précédentes par leur surface (palette, ombrage, isobathes) et la session en cours par ses points
par-dessus sa surface. Une nouvelle session n'efface rien.

**Simulation.** Une session de HydroSim est rangée aussi, nommée « Direct … SIMULATION » ; le bandeau
**SIMULATION** reste sur la carte tant qu'une source simulée est affichée.

**OpenCPN relancé pendant une session** : BathyView redemande toute la session à HydroBridge et refait la source à
l'identique.

**Convertir en source normale.** Une session terminée se convertit, quand on le décide, en source ordinaire de la
base : bouton **Convertir en source normale…** de l'onglet *Direct* (dernière session) ou de *Gestion des données*
(une source « Direct » sélectionnée). Il est grisé pendant la session en cours ; rien ne s'ouvre tout seul en fin de
session. La fenêtre d'import s'ouvre, réduite aux réglages utiles : type de données (sondeur monofaisceau par
défaut), interpolation, méthode, distance max, résolution, bornes, classe (« HydroBridge » par défaut), date (jour
UTC du début de la session). Toutes les sondes de la session sont alors redemandées à HydroBridge s'il la sert
encore (c'est sa dernière session) ; sinon BathyView demande son journal `.hbj` (dossier de la session, ou sortie
de `hydrobridge rejeu`). Les sondes reçues sont gardées dans `<dossier de la base>/HydroBridge/` : la source se
modifie ensuite comme tout import (*Modifier…*). La marée est celle de l'onglet *Marée* à l'heure de chaque sonde,
comme pendant la session ; si elle se prépare encore, la conversion l'attend ; s'il n'y en a aucune, BathyView
propose d'importer sans marée ; les sondes sans hauteur (après la dernière mesure d'un marégraphe) sont écartées et
leur nombre s'affiche à la fin. La nouvelle source « HydroBridge AAAA-MM-JJ hh:mm » prend la place de la source
« Direct » dans les priorités, et la source « Direct » est retirée — seulement si la conversion a réussi. Une
session simulée demande une confirmation et reste marquée SIMULATION.

**Importer un journal `.hbj`** (session d'une autre machine, `hydrobridge rejeu`) : *Gestion des données ›
Importer…*, type « Journal HydroBridge (*.hbj) » ; mêmes réglages que la conversion. Les journaux suivants d'une
session (`…_2.hbj`, `…_3.hbj`) sont lus avec le premier. Les `.hbj` s'importent seuls (pas mêlés à d'autres
fichiers). Le journal d'une session qui a déjà sa source « Direct » dans la base la remplace, comme une conversion.
Sondes rejetées toujours écartées, douteuses selon la case *Inclure les sondes douteuses*.

> 🧪 **Testeurs — à vérifier :** une session (HydroSim) crée sa source dans *Gestion des données* ; la ligne
> *Source* avance toutes les 30 s ; avec la marée FES2022 ou une station, les profondeurs de la source sont au
> zéro des cartes (comparer avec une sonde de la carte) ; marée coupée : source « (sans marée) » en orange ;
> une deuxième session laisse la première sur la carte.

**Curseur de l'échogramme** (journaux d'écran relus par `hydrobridge sonar`, onglet « Échogramme » de la page de
HydroBridge). Le curseur posé dans l'échogramme apparaît sur la carte : cercle et croix magenta au ping, avec
l'heure (GNSS, recalée) et la profondeur ; « SIMULATION » pour un journal simulé. La carte ne se déplace pas.
Dans l'autre sens : clic droit sur la carte, **Échogramme : ping le plus proche** (entrée visible quand BathyView
est connecté à HydroBridge) ; HydroBridge cherche le ping le plus proche dans les journaux relus de la session (à
moins de 24 pixels de la carte), y pose le curseur, et la page de l'échogramme le suit. Sans ping assez proche, un
bandeau le dit pendant 5 s. Le curseur se retire depuis la page (« Retirer le curseur »).

**Contact depuis la carte** (sonar latéral). Clic droit sur la carte, **Contact ici dans HydroBridge…** : la page de
HydroBridge ouvre sa fenêtre « Contact ici » sur le passage du sonar latéral le plus proche du point (« Autre passage »
pour en changer) ; on y mesure et on enregistre, et le contact revient sur la carte. Sans page ouverte, BathyView ouvre
le navigateur ; ce navigateur doit être appairé à HydroBridge pour enregistrer.

**Chercher des objets** (page de HydroBridge, onglet « Échogramme ») propose des endroits où un écho fort est suivi
d'une ombre. ⚠️ C'est une aide au repérage : **l'absence de suggestion ne veut pas dire absence de danger**, des objets
peuvent manquer (petits, sans ombre, vus sur un seul ping).

**Nature du fond** (page de HydroBridge, onglet « Échogramme », « Classer les fonds… »). HydroBridge range les fonds en 2 à
6 classes d'après la force de l'écho et, au sonar latéral, la texture (rides, blocs) ; vous les nommez dans la page. BathyView montre la couche, sa légende et, sous le
curseur, la classe. La légende est réduite aux couleurs et aux noms ; passez la souris dessus pour voir l'appareil, la part
indéterminée et la mise en garde entière, et faites-la glisser pour la déplacer. Un nouveau classement remplace le précédent ; cocher un journal sans classer ne change pas la carte.

⚠️ **Ce sont des classes d'écho, pas une nature de fond vérifiée** : à confirmer par un prélèvement ou une image avant de
mouiller ou de draguer. Rien n'a été essayé sur de vrais fonds, seulement sur des données simulées. Les classes sont peu
sûres si la profondeur varie beaucoup, et un fond uniforme est découpé quand même : regardez la colonne « Écho (dB) » de la
page ; quelques dixièmes de dB d'écart ne veulent rien dire. HydroBridge avertit dans ces deux cas, d'après des seuils
réglés sur des données simulées : l'absence d'avertissement ne garantit rien.

## 10. Unités et langue

- Les **unités** suivent OpenCPN : *Options › Affichage › Unités* (mètres ou
  pieds ; les brasses sont affichées en pieds). Sondes, isobathes, légende,
  seuils, zone dangereuse et hauteurs de marée changent ensemble.
- La **langue** suit OpenCPN : *Options › Utilisateur › Options générales ›
  Langue*. Français → français ; russe → russe ; toute autre langue →
  anglais, sauf si un fichier de traduction existe pour elle (ci-dessous).
  Les noms de classe et libellés enregistrés dans la base restent dans la
  langue où ils ont été créés.
- **Fichiers de traduction** — les traductions autres que l'anglais sont des
  fichiers texte `BathyView_<code>.po` (format gettext, modifiable dans un
  éditeur de texte ou dans Poedit) : `msgid` = texte anglais, `msgstr` =
  traduction, et en commentaire le texte français d'origine. Le plugin livre
  `BathyView_ru.po` dans `data/lang` de son dossier. Pour corriger une
  traduction ou en ajouter une (ex. `BathyView_de.po` pour l'allemand),
  placer le fichier dans le sous-dossier `lang` du dossier utilisateur du
  plugin (celui qui contient le dossier `palettes`, sous Windows
  `%LOCALAPPDATA%\opencpn\plugins\BathyView_pi\lang`) : il est lu après le
  fichier livré, ses entrées l'emportent, et les mises à jour du plugin ne le
  touchent pas. Il suffit d'y mettre les entrées modifiées. Relancer OpenCPN
  pour l'appliquer. Une traduction dont les `%d`, `%s`, `%.2f`… diffèrent de
  l'anglais est ignorée (signalée dans le journal d'OpenCPN).

> 🧪 **Testeurs — à vérifier :** passer OpenCPN de mètres en pieds met à jour
> tout l'affichage ; textes anglais ou russes erronés ou restés en français
> (merci de les citer).

## 11. Signaler un problème

[Ouvrir une issue](https://github.com/margouilla/OpenBathy/issues/new) dans le dépôt OpenBathy (compte GitHub gratuit nécessaire ; les issues
sont publiques) ou utiliser le
[fil Cruisers Forum](https://www.cruisersforum.com/forums/f134/plugin-dev-dynamic-bathymetry-and-topography-grid-overlay-302721.html).
Indiquer :

1. votre **système** et la **version d'OpenCPN** (fenêtre *À propos*, bouton ?
   de la barre d'outils), et le **nom du fichier** installé ;
2. ce que vous avez fait, ce que vous attendiez, ce qui s'est passé ;
3. une **capture d'écran** pour un problème d'affichage ;
4. la fin du **journal d'OpenCPN** (lignes contenant `BathyView` et
   dernières lignes avant un plantage). Il contient des noms de dossiers : le relire avant de l'envoyer :

   | Système | Journal |
   |---|---|
   | Windows | `C:\ProgramData\opencpn\opencpn.log` |
   | Linux, Raspberry Pi | `~/.opencpn/opencpn.log` |
   | macOS | `~/Library/Logs/opencpn.log` |

## 12. Questions fréquentes et limites connues

**Toute la surface est d'une seule couleur.** Les données contiennent
probablement des valeurs de remplissage (ex. −9999 ou 999). Utiliser *Gestion
des données › Nettoyer…* avec des bornes comme −200 / 200 m, ou réimporter
avec *NODATA* et *Bornes de Z*.

**Rien ne s'affiche.** Vérifier qu'OpenGL est activé, que les fichiers `.pdb`
sont cochés, et que la carte est sur la zone des données (*Centrer*).

**L'import est long.** Les grosses grilles (centaines de millions de sondes)
prennent plusieurs minutes ; l'import peut être arrêté puis repris
(*seulement les nouveaux fichiers*). Sur Raspberry Pi, mieux vaut importer sur
un PC puis copier les fichiers `.pdb`.

**Limites connues**
- Paquets Linux, Raspberry Pi et macOS nouveaux, en cours de test.
- Pas compatible Android (OpenGL ES).
- Projection de carte supposée Mercator ; antiméridien non géré.
- Datums anciens (NTF, ED50, OSGB36…) : paramètres de Helmert moyens (~1–2 m).
- États-Unis : les stations de marée `harmonics-dwf` d'OpenCPN prédisent
  environ 0,3 m (1 ft) plus bas que les marégraphes de la NOAA, sur toutes les
  côtes (zéro des stations en cours d'analyse, voir § 8).
- L'interpolation est faite à l'import : réimporter un levé pour appliquer
  un autre type de levé, une autre nature ou une autre distance max. Les
  levés en lignes importés par PersonalDepth avant la beta.9 sont à réimporter (surface
  interpolée calculée autrement).
- Les fichiers texte de plus de 200 Mo (XYZ, CSV, colonnes personnalisées,
  grilles ESRI ASCII) sont importés par blocs : mémoire limitée à quelques
  centaines de Mo quelle que soit leur taille (essayé au-delà de 4 Go). Les
  autres formats (GeoTIFF, TIN LandXML, traces) sont lus d'un bloc : si leur
  lecture dépasse la mémoire disponible (estimée avant de lire : environ
  600 Mo sous la version 32 bits d'OpenCPN pour Windows), BathyView prévient
  tout de suite et propose de les laisser de côté ; les découper, ou les
  enregistrer en XYZ texte. Un manque de mémoire en cours d'import arrête
  l'import avec un message, sans fermer OpenCPN ni modifier la base. Un levé
  très dense donne une grosse base : une *Résolution imposée* (ex. 0,5 m) la
  réduit fortement.
