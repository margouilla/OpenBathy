# BathyView — idées gardées (rien de développé)

Idées notées pour plus tard, sans engagement ni développement. Chacune dit ce que BathyView (code repris de
PersonalDepth) sait déjà faire. Une idée retenue devient une tâche, et ce qui touche l'interface passe par
`docs/A-VALIDER.md` (§ 6.2).

## Demandes du testeur macOS (T15, 2026-12-09)

| Demande | Ce que BathyView sait déjà faire | Ce qui manquerait |
|---|---|---|
| **Masquer les chiffres des sondes** | Oui : case *Sondes* (onglet *Affichage*, cadre *Isobathes et sondes*) ou menu des anneaux du bandeau (*Sondes*). Les couleurs et les isobathes restent. Les valeurs écrites sur les isobathes ont leur propre case (*Valeurs*). | Rien, sauf si la demande vise autre chose (case *Lecture au curseur*). À expliquer au testeur. |
| **Palette arc-en-ciel** | Oui : préréglage *Arc-en-ciel* (onglet *Affichage*, cadre *Palette et seuils de profondeur*), en dégradé ou par paliers ; toute palette GMT `.cpt` s'importe aussi. | Rien. |
| **Couleur limitée à une plage de profondeurs (ex. 200–500 m) avec isobathes tous les 20 m, façon TimeZero** | En partie : palette *Automatique* avec *min imposé* 200 et *max imposé* 500 (les seuils se répartissent dans la plage) ; isobathes à *Intervalle régulier* de 20 m (*Maîtresse* tous les N) ; palette manuelle par seuils sinon. | Hors de la plage, les profondeurs prennent la première ou la dernière couleur : il n'y a pas de réglage « rien en dehors de la plage » (surface transparente au-dessus de 200 m et au-delà de 500 m), ni d'isobathes limitées à la plage. À préciser avec le testeur (ce que fait TimeZero hors de la plage) avant d'en faire une tâche. |

## Idées tirées d'AnchorHold Web Viewer

Source : `github.com/maxschwartziv/anchorhold-web-viewer` (MIT d'après GitHub ; à confirmer dans son fichier
LICENSE avant toute reprise de code). Visionneuse web de bathymétrie et de sonar latéral pour sondeurs grand public ;
le décodage des journaux y est fait par PINGMapper.

| Idée | Chez AnchorHold | Chez nous aujourd'hui |
|---|---|---|
| **Note de qualité par pixel et meilleur passage dans les recouvrements de la mosaïque** | Chaque pixel reçoit une note selon sa distance à la route de son propre passage (faible sous le bateau, meilleure en milieu de fauchée, décroissante vers la portée maximale) ; là où des passages se recouvrent, le passage le mieux noté est gardé, par fenêtres. | Mosaïque du sonar latéral par moyenne pondérée des pings (libs/sonar, T14a / T14d, HydroBridge `sonar --mosaique`). À comparer sur de vrais journaux (netteté des cibles, raccords entre passages) avant de choisir ; la note par pixel pourrait aussi devenir une couche de qualité. |
| **Réparation des journaux coupés, signalements écrits à part du brut** | Outil qui reconstruit l'en-tête et l'index d'un journal Humminbird coupé par une coupure de courant ; signale sauts de position, positions figées, pics de profondeur et virages, dans un fichier à part. | Journaux `.sl2` / `.sl3` lus tels quels ; la recette « sonar » est écrite à côté du journal, qui n'est jamais modifié. Pas d'outil de réparation ni de liste de signalements. Le principe « brut immuable + signalements à part » est déjà le nôtre (architecture § 3). |
| **Empreinte du faisceau vertical** | Bande du fond couverte par le faisceau vertical tracée de part et d'autre de la route, large comme le cône du faisceau à la profondeur du point. | Rien : les sondes sont des points. Utile pour la couverture et pour la qualité (`thu`) ; demande l'ouverture du faisceau de chaque sondeur. |
| **Détection écho / ombre pour les contacts** | Détecteur classique qui apparie le retour fort d'une cible et son ombre portée sur l'image du sonar latéral. | Contacts prévus dans la base (`.pdi`, surcouche UUID, D8) ; aucune détection automatique. |
| **Formats `.DAT` (Humminbird) et `.RSD` (Garmin)** | Lus par PINGMapper (Humminbird `.DAT` en direct ; Lowrance `.sl2` / `.sl3`, Garmin `.RSD`, EdgeTech `.jsf`, Cerulean `.svlog`, `.xtf`). | `.sl2` / `.sl3` seulement (libs/sonar). PINGMapper et PINGVerter (convertisseur de journaux) sont sous licence MIT d'après GitHub, compatible GPL v2+ : à confirmer dans leurs fichiers LICENSE ; reprise du format (pas du code Python) à décider le moment venu. |
