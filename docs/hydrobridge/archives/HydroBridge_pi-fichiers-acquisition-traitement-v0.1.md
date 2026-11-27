# HydroBridge_pi — Fichiers d'acquisition et de traitement (réflexion v0.1)

Statut : réflexion du 2026-11-27, à trancher. Complète le contrat de données v0.3
(`HydroBridge_pi-modele-donnees-contrat-v0.3.md`), dont elle précise les § 6 (journal `.hbj`, archive brute `.hbr`)
et la recette (§ 2).

## 0. Rôle de HydroBridge (rappel)

HydroBridge **enregistre d'abord les données des instruments** (sondeur, GNSS, centrale d'attitude, compas,
célérimètre…). Ces données sont ensuite **traitées** — synchronisation et latences, bras de levier, attitude et
pilonnement, célérité et réfraction, marée et réduction au ZH, filtrage — **en direct ou en post-traitement**,
pour alimenter l'affichage d'OpenCPN (aujourd'hui PersonalDepth).

Deux questions :
1. les données brutes de tous les instruments vont-elles dans **un même fichier** ou dans des fichiers séparés ?
2. les traitements sont-ils enregistrés **dans le fichier d'acquisition** ou dans un **fichier séparé** ?

Contrainte : pouvoir traiter, **et revenir sur un traitement** pour le modifier plus tard.

Les logiciels d'hydrographie ont tous répondu de la même façon : brut d'un côté, traitement de l'autre.
QINSy enregistre l'acquisition dans un fichier par ligne (`.db`) et Qimera garde le traitement dans un projet
séparé (`.qpd`) qui pointe vers les fichiers bruts. Hypack écrit un `.RAW` (tous les capteurs, un fichier par ligne)
et range les corrections ailleurs ; Kongsberg écrit tous ses datagrammes dans un `.kmall`, que les logiciels de
traitement ne modifient jamais.

## 1. Données brutes : un seul fichier — oui

**Recommandation : un fichier d'acquisition unique par session (ou par ligne / par tranche de temps), qui
contient tous les instruments.** C'est ton intuition, et elle tient pour quatre raisons :
- **unité** : une seule horloge de réception (temps PC en µs) pour tous les capteurs ; la synchronisation, qui est
  le cœur du traitement, se fait sur des données qui ne peuvent pas être dépareillées ;
- **configuration figée avec les données** : l'entête garde une copie du registre des capteurs tel qu'il était à
  l'acquisition (bras de levier, angles, latences déclarées, transport, drapeau simulé) ; un changement en cours de
  session est un **événement** dans le flux, pas une réécriture ;
- **rejeu exact** : relire le fichier reproduit l'acquisition octet pour octet (même logique que les sorties
  « fichier » de HydroSim, qui pourra produire ce format comme référence) ;
- **archivage et échange** simples : un fichier (ou une suite de fichiers numérotés) par session.

Ce qu'il contient (proposition, extension `.hbr`) :
- **entête** : signature, version, identifiant de session, version de HydroBridge, registre des capteurs, drapeau
  et identifiant de session HydroSim s'il y a lieu ;
- **enregistrements**, en ajout seul : temps de réception (µs UTC), source (capteur du registre), genre
  (phrase NMEA 0183, PGN NMEA 2000, delta Signal K, ping sondeur, événement), longueur, **octets tels que reçus** ;
- **événements** : début / fin de ligne, note de l'opérateur, changement de configuration, perte / retour d'une source ;
- **index de fin** facultatif (positions par temps et par source) pour relire vite ; s'il manque (arrêt brutal), il se
  reconstruit en relisant le fichier.

Règles :
- **jamais réécrit** après coup : on ajoute, on ne modifie pas (sécurité en cas de plantage, traçabilité) ;
- **découpage** par ligne de levé ou par taille / durée (ex. 1 h ou 500 Mo), fichiers numérotés d'une même session ;
- les **journaux sonar d'un écran multifonction** (`.sl2`, `.sl3`, Humminbird, `.RSD`), enregistrés par l'appareil
  lui-même, ne sont pas recopiés : la session les **référence** (chemin, empreinte, décalage d'horloge mesuré) ;
- débit à prévoir : quelques ko/s pour la navigation et l'attitude, jusqu'à quelques centaines de ko/s si
  HydroBridge enregistre des échogrammes bruts ⇒ un format binaire simple suffit ; SQLite est possible mais
  n'apporte rien à un flux en ajout seul.

## 2. Traitements : fichier séparé — oui

**Recommandation : un fichier de traitement séparé (un « projet », extension proposée `.hbp`) qui pointe vers
un ou plusieurs fichiers d'acquisition, sans jamais les modifier.** C'est le modèle `.db` / `.qpd`, pour les
raisons suivantes :
- **revenir sur un traitement** : les données brutes restant intactes, on peut changer un paramètre (latence,
  bras de levier corrigé, autre profil de célérité, autre marée) et tout recalculer ;
- **plusieurs traitements du même brut** : le traitement « direct » fait pendant l'acquisition et un ou plusieurs
  post-traitements plus soignés coexistent, chacun avec sa recette ;
- **plusieurs sessions dans un projet** : un levé de plusieurs jours se traite ensemble (une seule grille finale) ;
- **sûreté** : le fichier d'acquisition reste en ajout seul ; les modifications fréquentes (nettoyage manuel,
  réglages) vont dans un fichier fait pour ça.

Ce qu'il contient (proposition, base SQLite : mises à jour, requêtes et annulations faciles, lisible par d'autres
outils) :

| Partie | Contenu |
|---|---|
| Sources | fichiers `.hbr` référencés (chemin relatif, empreinte, sessions, période), journaux sonar référencés |
| Configuration | registre des capteurs **utilisé pour le traitement** (copie de celui de l'acquisition, corrections éventuelles tracées) |
| Données externes | marée (stations, FES, hauteurs observées), profils de célérité, géoïde / ZH (BathyElli, RAF), chacune référencée avec son empreinte |
| Recettes | liste ordonnée des étapes (nom, version, paramètres) ; identifiant = empreinte du contenu ; une recette par traitement (direct, post-traitement 1, 2…) |
| Éditions | interventions manuelles **sans détruire** : sondes rejetées / rétablies, zones exclues, avec auteur et date ; annulables |
| Résultats | sondes calculées par recette (temps, position, profondeur, `zref`, incertitudes, qualité, code `fix`, drapeaux) ; ce sont des **caches** : ils peuvent être effacés et recalculés |
| Produits | grilles et exports pour PersonalDepth, eux aussi recalculables |

Principe : **brut immuable + recette + éditions = résultat reproductible**. Les résultats ne sont jamais la
référence ; la recette et les éditions le sont.

## 3. Direct et post-traitement

- **En direct**, HydroBridge écrit le brut (`.hbr`) et, en parallèle, applique la recette « direct » ; les sondes
  partent vers PersonalDepth par les messages du contrat (`SOUNDINGS`) et sont enregistrées comme résultats de la
  recette « direct » du projet.
- **En post-traitement**, on ouvre le projet, on choisit ou on modifie une recette, on rejoue les fichiers bruts ; les
  nouveaux résultats remplacent ou complètent les précédents, et PersonalDepth les reçoit par un export ou une
  relecture du projet.
- Le journal de sondes `.hbj` du contrat v0.3 devient soit la table des résultats du projet, soit un **export**
  compact de cette table pour PersonalDepth — à trancher (voir § 5).

## 4. Ce qui reste du côté de PersonalDepth

PersonalDepth reçoit des **sondes traitées** (`zref = surface` ou `datum`) et s'occupe de l'affichage, de la
mise en grille et, par défaut, de la réduction au ZH (contrat v0.3, § 3). Il ne lit pas les fichiers bruts.
Si la réduction au ZH est faite par PersonalDepth, la recette HydroBridge s'arrête à `zref = surface` ; si elle
est faite par HydroBridge, la marée devient une étape de la recette et ses données sont référencées dans le projet.

## 5. Points à trancher

1. Format du fichier brut : binaire maison en ajout seul (proposé) ou SQLite.
2. Découpage des fichiers bruts : par ligne de levé, par durée ou par taille (ou combinaison).
3. Enregistrer ou non les échogrammes bruts des sondeurs qui les fournissent en direct (débit, place disque).
4. Format du projet de traitement : SQLite (proposé) ou fichiers texte (JSON) + fichiers de résultats.
5. `.hbj` : table des résultats du projet, ou export séparé pour PersonalDepth.
6. Qui fait la réduction au ZH (déjà au contrat v0.3) : elle décide si la marée est une étape de la recette.
7. Corrections de configuration après coup (bras de levier mal mesuré) : dans le projet uniquement (proposé),
   jamais dans le fichier brut.
