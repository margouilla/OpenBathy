# T11 — Qualité GNSS et estime : recette « direct » 0.6 (V1)

Date : 2026-12-04. Applique : architecture OpenBathy v0.1 (§ 3 qualité des sondes, S-44 ; § 6.2), conception
HydroBridge v0.3 (§ 8 « qualité GNSS et estime » ; § 12 V1), contrat C2 v0.11 (§ 2 sonde : `tvu` / `thu`, `fix`,
drapeau **estime** ; § 2 bis qualité GNSS ; § 6 `.hbj` ; § 8 point 9 « estime : `dr_max_s` = 10 s et `k` = 0,05 par
défaut (proposé) »). S'appuie sur T08 (corrections navire), T09 (NMEA 2000), T10 (horloge, temps des mesures). Choix
de la tâche : l'auteur, le 2026-12-04, après T10b. Question à l'auteur : `A-VALIDER.md` Q39.

**Une session Claude Code pour ce plan** ; le code se fait dans une session suivante, après la réponse à Q39
(estime de HydroBridge, réglages de l'estime, choix du récepteur, contrôles, incertitudes, page web).

## Pourquoi

La qualité d'une sonde dépend d'abord de sa position. Aujourd'hui :
- seule l'**estime annoncée par le récepteur** (code `fix` 6) est traitée : « douteux » pendant 10 s puis
  « rejeté » (recette 0.1, § 2 bis) ;
- quand le GNSS **se tait** (récepteur coupé, perte du fix sans estime, câble), une sonde prend la dernière position
  pendant 3 s (« douteux »), puis elle est écartée : à 3 m/s, 3 s font 9 m d'erreur non chiffrée, et une coupure
  de 6 s (essai T10) perd les sondes ;
- **plusieurs récepteurs** (GNSS du sondeur, centrale, RTK) : la recette prend le premier vu, remplacé s'il se
  tait, même si un autre a un meilleur fix ;
- une **position fausse annoncée valide** (saut de 50 m, position figée alors que le bateau avance) passe ;
- **aucune incertitude** : `tvu` existe dans le `.hbj` mais n'est jamais écrit, `thu` n'a pas de place dans le
  format ; BathyView ne peut ni pondérer, ni dire si un levé atteint une catégorie S-44.

## Ce qui existe

- Recette : code `fix` (GGA prime sur RMC ; 129029 ; 129025 au `fix` du dernier 129029 ; statut `V` ⇒ au moins
  douteux) ; `drStart`, `drMaxNs` = 10 s fixe ; sonde = état le plus mauvais des deux positions qui l'encadrent ;
  drapeau `estime` ; source GNSS remplacée après `gnssSilenceNs` (3 s) de silence ; satellites et HDOP lus mais
  inutilisés.
- `status.gnss` (`fix`, `valid`, `sats_used`, `hdop`, `dr_since`) ; BathyView : bandeau « GNSS À L'ESTIME », sondes
  douteuses et rejetées dessinées à part. Page web : rien sur la qualité GNSS.
- `.hbj` v1 : `tvu` (float32, bit 0 du masque) ; pas de `thu`. Message `soundings` : `tvu` facultatif, pas de `thu`.
- HydroSim v0.9.2 : défauts `gnss_loss` (perte du fix), `gnss_dr` (estime du récepteur, route et vitesse figées),
  `gnss_freeze` (position figée), `position_jump` (saut, en m), `device_off`, `output_off` ; `gnss_modes` (code
  `fix` et précision programmés, ex. RTK fixe → flottant) ; HDOP constant par appareil (`acc.hdop`) ; vérité de
  navigation à 10 Hz (`truth_nav.csv`), périodes des défauts (`faults.csv`).

## À faire (découpage de repli en fin de document)

1. **Estime de HydroBridge** (Q39 a) : GNSS muet ou sans fix ⇒ position prolongée depuis la dernière position
   valide avec la route et la vitesse fond (ou le cap et la vitesse surface, s'ils sont reçus : `VHW`, PGN 128259),
   causale (même résultat en direct et en rejeu) ; sondes marquées **estime**, règle de l'estime du récepteur
   (douteux puis rejeté) ; `status.gnss.dr_since` posé (bandeau de BathyView) ; retour du fix : fin de l'estime.
   Jamais d'estime sans dernière position valide récente ni vitesse connue.
2. **Réglages de l'estime** (Q39 b) : `dr_max_s` et `k` (contrat § 8 point 9) : valeurs et place (fichier, page).
3. **Choix du récepteur** (Q39 c) : plusieurs sources de position ⇒ celle du meilleur fix (classement RTK fixe >
   RTK flottant > précis > DGNSS > autonome > estime), changement seulement si le meilleur dure (pas de va-et-vient),
   changement noté ; un récepteur passé à l'estime ou muet cède la place à un autre valide sans estime de
   HydroBridge.
4. **Contrôles de cohérence** (Q39 d) : saut de position (déplacement incompatible avec la vitesse fond et la
   précision annoncée) ⇒ position écartée, comptée ; position figée alors que la vitesse fond dépasse 0,5 m/s ⇒
   traitée comme perdue ; HDOP élevé ou trop peu de satellites ⇒ au moins douteux.
5. **Incertitudes** (Q39 e) : `thu` (95 %, S-44) par sonde : précision du fix selon son code et le HDOP, estime
   (`thu` du dernier fix + `k` × distance parcourue), bras de levier × incertitude du cap ; `tvu` selon la réponse.
   Format : `thu` ajouté au `.hbj` (extension annoncée par la taille d'enregistrement et le masque, lecture des
   anciens fichiers inchangée) et au message `soundings` (colonne facultative, protocole 2.0 compatible) ;
   `libs/model`, `libs/c2` (une seule implémentation) ; BathyView lit et garde, sans changer son affichage.
6. **Recette « direct » 0.6** : la 0.5 avec les points 1, 3, 4 et 5 ; description JSON : règles de l'estime,
   classement des récepteurs, seuils, table des précisions ; identifiant `direct-0.6-<empreinte>`. Sans défaut
   GNSS ni second récepteur : mêmes positions et états qu'en 0.5 (essai), `thu` en plus.
7. **Page, état, ligne de commande** (Q39 f) : carte *Direct* : ligne GNSS (récepteur, code `fix`, satellites,
   HDOP, estime depuis…) ; état WebSocket (`live.gnss`) ; `info` et `rejeu` : temps passé par code `fix`, périodes
   d'estime (récepteur, HydroBridge), positions écartées par les contrôles, changements de récepteur. Textes
   traduits.
8. **Essais** (HydroSim rejoué, jamais `DATAtest`) : set `set_t11.json` (celui de T10b avec un **second
   récepteur** NMEA 0183 de moindre qualité, `gnss_modes` RTK fixe → flottant, `gnss_loss` 8 s, `gnss_dr` 30 s,
   `gnss_freeze` 10 s, `position_jump` 50 m) ; calcul indépendant Python de la recette 0.6 (`tools/`) comparé au
   C++ ; **comparaison à la vérité** : erreur horizontale des sondes par période (fix, estime du récepteur, estime
   de HydroBridge), part des sondes dont l'erreur dépasse `thu` (attendu : au plus 5 % à 95 %), sondes estime
   exactement sur les périodes de défaut de `faults.csv`, sauts et positions figées écartés ; rejeu = direct ;
   anciens `.hbj` relus (essai croisé `tools/hbj.py`).
9. **Documentation** : contrat C2 v0.12 (§ 2 bis, § 3 bis recette 0.6, § 4.3 `thu`, § 6 `.hbj`) ;
   `interface-commande.md`, `ligne-de-commande.md` FR / EN ; conception § 12.

## Fin de tâche

Windows x64, essais, 0 avertissement ; `libs/` change (`model`, `c2`) : BathyView (Windows x86) et WSL Debian GCC /
Clang ; CI verte ; `apps/hydrobridge/CHANGELOG.md`, `plugins/bathyview/CHANGELOG.md` si BathyView change,
`docs/DECISIONS.md` ; commit et push.

## Hors champ

Incertitude verticale complète (célérité, pilonnement, tirant d'eau dynamique : post-traitement) si Q39 e la
renvoie ; filtre de Kalman et fusion GNSS + centrale ; lissage de trace (post-traitement) ; hauteur ellipsoïdale
RTK et réduction au ZH par HydroBridge (contrat § 3, option) ; pilote automatique (lignes tenues) ; Signal K ;
SocketCAN ; affichage de `thu` dans BathyView et pondération de la mise en grille (tâche BathyView).

## Découpage de repli

**T11a** = points 1 à 4, 6 (sans `thu`), 8 et la documentation qui en dépend (estime, choix du récepteur,
contrôles, recette 0.6 ; réglages dans `hydrobridge.json`) ; **T11b** = points 5 et 7 (incertitudes et format,
page, état, `info`) — recette 0.7 si `thu` arrive après la 0.6. Chacune finit CI verte. Si HydroSim doit évoluer
(HDOP variable dans le temps, second récepteur absent du catalogue, champ manquant dans la vérité), la session
s'arrête et le demande à l'auteur, qui le fait faire dans une session parallèle.
