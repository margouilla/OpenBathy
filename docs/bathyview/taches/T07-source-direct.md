# T07 — BathyView : source « Direct » (sessions de HydroBridge rangées dans la base)

Date : 2026-12-01. Applique : architecture OpenBathy v0.1 (§ 3 « BathyView seul écrivain de la base », § 5 simulé
marqué jusqu'au bout, § 6.2), contrat C2 v0.7 (§ 7 « côté BathyView » : réduction au ZH par le module de marée,
mise en grille périodique dans une source « Direct », conversion en source normale en fin de session, refus pour
une session simulée sauf demande explicite). S'appuie sur la session 4 (client du direct, onglet « Direct »,
A-VALIDER Q14, Q15, Q19) et sur T06 (journal `.hbj` rejoué, CSV). Suite promise par Q15 et Q27 (plusieurs sessions
affichées). Questions à l'auteur : `A-VALIDER.md` Q29 (T07a), Q30 (T07b).

**Commence par un plan** et attends les réponses avant d'écrire du code (fenêtres, textes, réglages, valeurs par
défaut, compromis visibles : § 6.2 points 1 et 4).

## État de départ

Le direct n'existe qu'en mémoire (`m_livePts`, 1 million de sondes) : profondeurs **sous la surface, sans marée**,
points dessinés sur la carte ; une nouvelle session efface la précédente ; rien dans la base. La base range des
surfaces (`.pdb`) sous le niveau moyen, avec la référence d'origine de chaque source (`Datum`) ; la marée de
l'onglet *Marée* (stations OpenCPN, FES2022, marégraphe) sait donner une hauteur d'eau à une heure donnée.

## Découpage

| Session | Contenu | Questions |
|---|---|---|
| **T07a** | source « Direct » par session dans la base, réduction des sondes par la marée à leur heure, mise en grille périodique, sessions précédentes gardées et affichées, simulé marqué ; textes FR / EN / RU ; guide utilisateur (onglet *Direct*, absent du guide aujourd'hui) | Q29 |
| **T07b** | fin de session : conversion en source normale (interpolation, analyse du levé, priorités), suppression ; import d'un journal `.hbj` (rejeu de T06, session d'une autre machine) | Q30 |

## T07a — à faire

1. **Source « Direct »** (Q29 a) : créée à la première sonde d'une session (`status.session`), une par session ;
   classe « Direct » ; nom, date (jour UTC de la session), marque simulée (Q29 e) ; rangée dans la base courante par
   le même code que les imports (`BathyDb`), sans interpolation ; visible dans *Gestion des données*.
2. **Réduction** (Q29 b) : chaque sonde `zref = surface` corrigée de la hauteur d'eau à son heure, par la source de
   marée de l'onglet *Marée* (hauteur calculée par pas de temps, interpolée) ; référence d'origine de la source :
   zéro des cartes ; sans marée disponible : comme Q29 b le dira. Information de la source : marée employée.
3. **Mise en grille** (Q29 c) : toutes les N secondes et à la fin de la session, nouvelles sondes ajoutées aux
   tuiles de la source (moyenne par case au pas choisi), pyramide et fusion des seules tuiles touchées ; dans un fil
   de travail (jamais sur le fil de l'affichage) ; reprise après une coupure (rattrapage par `fetch`, déjà fait).
4. **Affichage** (Q29 d) : sessions précédentes affichées par leur surface ; session en cours : points (comme
   aujourd'hui) par-dessus sa surface ; plus d'effacement à la nouvelle session (Q27).
5. **Essais** (`tests/bathyview/`, jamais `DATAtest`) : réduction par une marée connue (série fabriquée), mise en
   grille incrémentale = mise en grille en une fois, deux sessions → deux sources, session simulée marquée, reprise
   après fermeture de la base ; client C2 sur le service de HydroBridge (capture HydroSim) si le banc le permet.
6. Fin : Windows x86 (`build.ps1 -Cible bathyview`), WSL GCC puis Clang (0 avertissement), CI verte ;
   `plugins/bathyview/CHANGELOG.md`, `docs/DECISIONS.md`, guides FR / EN ; essai de l'auteur avec OpenCPN.

## T07b — à faire

Interface : A-VALIDER Q30 (validé) et Q32. Plan technique :

1. **Session entière redemandée à HydroBridge** (`libs/c2`, sans wxWidgets) : `FetchSession(options, session,
   sink, progress, cancel)` — connexion à part (le client du direct continue), `hello`, `status` (session servie ?
   flux), un `fetch` `from_t:0` par flux, sondes remises par lots jusqu'aux `fetch_end` ; contrôle : `seq` sans trou
   par flux et nombre = `journal.records` (sinon « incomplète »). Écrites au fil de l'eau dans un `.hbj` par
   `HbjWriter` (Q32 c) : la suite ne lit plus que des `.hbj` (une seule implémentation, et pas de session entière
   en mémoire sur Windows 32 bits).
2. **Lecture `.hbj` dans BathyView** (`core/`) : lecteur du nuage (WGS84, m) par `HbjReader` de `libs/model`, en
   blocs (import en flux au-delà de 7 millions de sondes, comme les gros XYZ) ; rejetées écartées, douteuses selon
   la case ; `zref = datum` du journal gardé tel quel ; sinon réduction par `LiveTideSteps` (minutes rondes,
   interpolées) — les hauteurs des minutes utiles sont calculées avant, sur le fil principal (même code que
   `LiveTide` de T07a, une position par minute lue dans le journal), puis remises au travail d'import.
3. **Import** par `DbImport` (analyse du levé, interpolation, résolution, priorités : même code que les autres
   fichiers), `LayerParams` étendu (marée par minute, douteuses) ; source : nom, classe, date, info, `simulated=1`,
   `session=` dans `params` ; remplacement de la source « Direct » à sa place dans les priorités (Q32 f, g) par le
   mécanisme de réimport (`replace`) et un rang repris.
4. **Interface** (Q32) : bouton dans l'onglet *Direct* et *Gestion des données* ; fenêtre d'import en mode
   conversion / `.hbj` (sections cachées) ; filtre « Journal HydroBridge (*.hbj) » ; confirmations ; textes FR /
   EN / RU ; guides FR / EN.
5. **Essais** (`tests/`, jamais `DATAtest`) : `FetchSession` contre le faux service (`test_c2` : session entière,
   lot perdu ⇒ incomplète, autre session ⇒ refus) et contre le vrai service (`hydrobridge_ws`, capture HydroSim :
   `.hbj` reçu = `.hbj` du service sonde pour sonde) ; `bathyview_core` : lecture `.hbj` (rejetées, douteuses,
   marée fabriquée), conversion d'une source « Direct » (remplacée, rang gardé, simulé marqué), import d'un rejeu
   de T06.
6. Fin : Windows x86, WSL GCC puis Clang (0 avertissement), CI verte ; `CHANGELOG.md`, `DECISIONS.md`, guides ;
   essai de l'auteur dans OpenCPN (session HydroSim terminée → conversion ; import d'un `.hbj`).

## Hors champ

Tuiles d'imagerie et contacts reçus du direct (HydroBridge ne les produit pas encore) ; attributs de fond ;
édition des sondes ; marée calculée par HydroBridge.
