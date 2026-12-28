# T21 — sondes 3D des journaux `.sl3` (StructureScan 3D)

Date : 2026-12-28. État : **T21a à T21c codées**, T21d en partie ; `A-VALIDER.md` **Q80** : a 1, b 1, c 1, d 1 (2026-12-28).
Origine : décision de l'auteur du 2026-12-27 (« oui, OpenBathy doit lire les sondes 3D des `.sl3` »). Étude, disposition
des octets et contrôles : [`../../references/halmai-2020-sonar-interferometrique-drave.md`](../../references/halmai-2020-sonar-interferometrique-drave.md), piste 1.

## But

Un `.sl3` de StructureScan 3D contient, voie 9, des sondes sur toute la largeur de la fauchée, calculées par l'appareil.
Aujourd'hui l'import n'en tire qu'une ligne sous le bateau. T21 les lit et les donne à BathyView comme un nuage de sondes.

Ce n'est pas un levé multifaisceau : sur les deux journaux étudiés, les sondes remontent vers les bords (environ 3 m pour
15 m d'eau face à un lidar) et sont 0,4 à 0,6 m trop hautes au centre. Causes inconnues. L'import doit donc être **demandé,
borné en angle, et annoncé comme approché**.

## Limites du début

- **SL3 version 1 seulement** : les seuls exemples connus. Voie 9 dans une version 2 ou 3 : refusée avec un message.
- Import de journaux dans BathyView. Ni direct, ni `.hbj`, ni échogramme.
- Bloc 3 de la trame (sens inconnu) : ignoré.

## Étapes

| Étape | Contenu | Où |
|---|---|---|
| **T21a** lecture | trame de voie 9 → couples (`x`, `z`) en mètres, par bord ; tailles des blocs contrôlées contre la taille de la trame ; le champ « taille des échantillons » n'est pas utilisé (faux pour cette voie) | `libs/sonar`, nouveau `Swath3D`, sur `SonarLog` |
| **T21b** placement | position et cap de la trame ; route lissée et cap par le code de `SideScan` (pas de seconde version) ; bord 1 = tribord, inversion possible ; coupure d'angle ; calage au centre ; angle de montage | `libs/sonar` |
| **T21c** import | nuage de sondes dans BathyView ; choix de la fenêtre d'import selon Q80 ; marée et référence verticale comme les autres journaux | BathyView |
| **T21d** qualité | incertitude croissante avec l'angle ; filtre des sondes isolées revu : `SpikeFilter` suppose des routes, les voisines d'une fauchée sont en travers | `libs`, BathyView |

T21a et T21b d'abord, sans interface : elles donnent les chiffres qui confirment ou corrigent les recommandations de Q80.

## Points à surveiller

- Les mètres de la grille Lowrance ne sont pas des mètres réels : décaler une sonde de `x` en travers se fait en mètres au
  sol, puis en degrés, jamais dans la grille.
- La première trame peut porter une heure fausse (269 s au lieu de 0).
- Position au mètre et cap déduit de la route : à 45° par 15 m d'eau, 5° d'erreur de cap déplacent la sonde du bord
  d'environ 1,3 m.
- Calage au centre : écart **médian du journal** entre la voie 9 et la profondeur de l'entête, pas trame par trame (le bruit
  de l'entête passerait dans toute la fauchée). Valeur écrite dans le compte rendu d'import.
- Trames et tailles venues du fichier : bornes vérifiées avant toute lecture (essais ASan + UBSan).

## Essais

- Trames fabriquées par l'essai (données inventées) : deux bords, bords inégaux, trous, blocs incohérents, trame coupée,
  version refusée, inversion, coupure d'angle, calage.
- Journaux réels, hors du dépôt, essai sauté s'ils sont absents : 2 498 trames et 346 358 sondes dans l'un, 111 trames dans
  l'autre ; accord entre passages croisés ; écart au lidar par tranche de 10°, avant et après calage.
- **Critère proposé** : à ± 45°, écart médian au lidar de chaque tranche sous 5 % de la profondeur. S'il n'est pas tenu, le dire à
  l'auteur avant T21c, plutôt que d'ajouter une correction réglée sur un seul fichier.

## Ce qui manque

- Un journal avec un aller et un retour sur la même ligne et une ligne croisée, sur un fond déjà levé : seul moyen de séparer
  montage, célérité et traitement de l'appareil.
- Un export de référence du même journal (ReefMaster, SonarWiz…), et un exemple en version 2 ou 3.
- HydroSim n'est pas nécessaire pour T21a à T21c.

## Résultats (2026-12-28)

- **T21a, T21b** : `libs/sonar` `Swath3D` ; route et cap par `LogNavigation`. Journaux réels : 2 498 et 111 trames, toutes
  cohérentes, une à l'heure fausse retirée ; calage au centre de + 0,41 m et + 0,59 m.
- **Critère tenu** face au lidar (prototype de même calcul, un seul journal ; marée prise comme l'écart médian entre l'entête
  et le lidar) : après calage, écart médian de 0 à − 1,4 % de la profondeur de 0 à 50°, puis − 14 % et − 17 % au-delà. Les deux
  bords s'écartent en sens opposés, jusqu'à − 1,5 m et + 0,8 m : pente que l'angle de montage doit corriger.
- **T21c** : import dans BathyView, case et réglages de Q80.
- **T21d** : le filtre des sondes aberrantes saute l'essai « le long de la route » sur une fauchée. Reste à faire :
  incertitude selon l'angle (la base de BathyView n'a pas d'incertitude par sonde).
