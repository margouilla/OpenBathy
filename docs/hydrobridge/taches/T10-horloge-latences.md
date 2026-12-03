# T10 — Modèle d'horloge et latences : recette « direct » 0.4 (V1)

Date : 2026-12-03. Applique : architecture OpenBathy v0.1 (§ 3 brut immuable + recette ; § 6.2), conception
HydroBridge v0.3 (§ 8 « modèles d'horloge et latences » ; § 12 V1), note fichiers v0.2 (§ 3 base de temps : « le
traitement reconstruit l'UTC à partir des repères GNSS […] et en déduit les latences »), contrat C2 v0.9 (§ 3 bis :
« temps = heure de réception de la phrase […] ; latence de l'appareil : plus tard » ; « non corrigés en 0.2 :
latences des appareils (modèles d'horloge) »). S'appuie sur T04 (repères `/hb/clock`), T06 (rejeu), T08
(corrections navire), T09 (NMEA 2000). Question à l'auteur : `A-VALIDER.md` Q37.

**Une session Claude Code pour ce plan** ; le code se fait dans une session suivante, après la réponse à Q37
(heure des sondes, réglages de latence, direct et rejeu, page web).

## Pourquoi

Aujourd'hui une sonde est datée à l'**heure du PC à sa réception** et placée à la position interpolée à cette
heure. Deux erreurs s'y ajoutent :
- **latence** : un sondeur émet sa mesure après l'avoir faite (HydroSim, set T09 : DST810 0,2 s en 0183 et en
  N2K, HS75 0,05 s). À 3 m/s, 0,2 s ≈ 0,6 m le long de la route ; les positions GNSS ont aussi leur latence,
  aujourd'hui ignorée alors que GGA / RMC / 129029 portent l'heure du fix ;
- **heure du PC** : si l'horloge de l'ordinateur est fausse (pas d'Internet à bord, dérive), les sondes du
  `.hbj` sont datées faux, et la marée appliquée par BathyView aussi (contrat C2 § 3).

## Ce qui existe

- `/hb/clock` : repères `{mono_ns, system_utc_ns}` toutes les 10 s et `{mono_ns, gnss_utc_ns, source,
  sentence}` à chaque ZDA, RMC, PGN 126992 / 129029 (T04, T09) ; jamais utilisés par la recette.
- `RawRecorder::utcNs(mono)` = monotone + décalage pris à l'ouverture (heure système) : seule heure de la recette.
- Recette 0.3 : position interpolée au temps de **réception** de la sonde, cap / assiette / pilonnement
  interpolés au même temps ; aucune latence.
- HydroSim v0.9.2 : par message `lag_s` (mesure → émission) et `opts.lag_jitter_s` ; par appareil
  `clock_offset` / `clock_drift` (heure écrite dans GGA, RMC, ZDA, 129029, `$PASHR`) ; défauts « latence
  ajoutée » et « décaler une horloge » (`clock_shift`, déjà dans `set_t08.json`) ; vérité au temps de mesure.

## À faire (découpage de repli en fin de document)

1. **Modèle d'horloge** (`process/Clock.*`, une seule implémentation pour le direct et le rejeu) : UTC GNSS en
   fonction de l'heure monotone, ajusté sur les repères GNSS d'**une source** (choix comme le GNSS de la recette :
   la première vue, remplacée si elle se tait) ; ajustement causal (repères passés seulement, fenêtre glissante,
   **enveloppe basse** : une latence ne fait que retarder) ; saut de l'horloge GNSS (`clock_shift`) : repère hors
   du modèle écarté, nouveau segment après quelques repères concordants, événement noté ; sans repère GNSS :
   heure système (comme aujourd'hui), état « horloge système » visible (Q37 a). Écart PC − GNSS mesuré.
2. **Temps des mesures** : un message qui porte l'heure de sa mesure (GGA, RMC, GLL, GNS, 129029, 129025 par son
   129029, `$PASHR`) est placé à cette heure par le modèle ; un message sans heure (DPT, DBT, 128267, HDT, THS,
   HDG, XDR, 127250, 127257, 127252) est placé à **réception − latence réglée** (Q37 b, c). Sondes datées en
   UTC GNSS (Q37 a).
3. **Recette « direct » 0.4** : la 0.3 avec les points 1 et 2 ; interpolation au temps de mesure de la sonde ;
   latences nulles et horloge système ⇒ sondes de la 0.3 (essai) ; description JSON de la recette : source de
   l'horloge, écart PC − GNSS, latences appliquées. Identifiant `direct-0.4-<empreinte>`. Direct et rejeu : même
   modèle causal (Q37 d), donc rejeu = direct.
4. **Mesure de latence relative** (information seulement, Q37 b) : un même transducteur reçu par deux chemins
   (DST810 en 0183 et en N2K) ⇒ décalage temporel entre les deux séries de profondeurs (corrélation), affiché ;
   jamais appliqué sans réglage.
5. **Réglages et page** (Q37 b, c, e) : `sounders[].latency_s`, `connections[].latency_s` (0 par défaut, bornes
   0 à 5 s) dans `hydrobridge.json`, enregistrés dans le brut (le rejeu les relit, `rejeu --latence` à voir avec
   la réponse) ; colonne « Latence (s) » du tableau des sondeurs, champ de l'éditeur de connexion ; carte
   *Direct* : ligne d'horloge. Textes traduits.
6. **Rejeu, info** : `info` montre la source d'horloge, l'écart PC − GNSS, les sauts ; `rejeu` compte les sondes
   datées à l'heure système.
7. **Essais** (HydroSim rejoué, jamais `DATAtest`) : set `set_t10.json` (celui de T09 avec gigue de latence,
   décalage et dérive d'horloge du GNSS, un `clock_shift` en cours de route) ; horloge du PC décalée dans l'essai
   (décalage de `RawRecorder` imposé) ; calcul indépendant Python de la recette 0.4 (`tools/`) comparé au C++ ;
   **comparaison à la vérité** avant / après (erreur le long de la route, verticale sur fond en pente, heure des
   sondes) ; défauts (saut d'horloge, GNSS absent puis revenu, repères irréguliers) ; rejeu = direct.
8. **Documentation** : contrat C2 v0.10 (§ 3 bis recette 0.4, temps des sondes) ; note fichiers § 3 ; conception
   § 12 ; `interface-commande.md`, `ligne-de-commande.md` FR / EN.

## Fin de tâche

Windows x64, essais, 0 avertissement ; si `libs/` change : BathyView et WSL Debian GCC / Clang ; CI verte ;
`apps/hydrobridge/CHANGELOG.md`, `docs/DECISIONS.md` ; commit et push.

## Hors champ

PPS et horloge de précision ; latences estimées automatiquement et appliquées ; latences par adresse NMEA 2000 pour
les instruments de navigation (une par connexion d'abord) ; SID NMEA 2000 (lien entre mesures d'un même instant) ;
modèle non causal (lissage sur toute la session : module de post-traitement) ; incertitudes `thu` / `tvu`
(§ 2 bis, tâche suivante) ; Signal K ; SocketCAN.

## Découpage de repli

**T10a** = points 1 à 3, 6, 7 et la documentation qui en dépend (horloge, temps des messages horodatés, recette
0.4 avec latences réglées à la main dans `hydrobridge.json`) ; **T10b** = points 4 et 5 (mesure relative, page,
état WebSocket). Chacune finit CI verte. Si HydroSim doit évoluer (champ manquant dans la vérité, défaut absent),
la session s'arrête et le demande à l'auteur, qui le fait faire dans une session parallèle.
