# T06 — Ligne de commande : inspection, rejeu, export CSV (V0, étape 7)

Date : 2026-12-01. Applique : architecture OpenBathy v0.1 (§ 2 « post-traitement d'abord en ligne de commande,
résultat vu dans BathyView » ; § 3 « brut immuable + recette + éditions = résultat reproductible » ; § 5 simulé
marqué jusqu'au bout ; § 6.2), conception HydroBridge v0.3 (§ 4 « ligne de commande : rejeu, conversion,
inspection, export » ; § 12 V0 point 7), contrat C2 v0.7 (§ 6.4 bit 4 « rejeu », § 6.5 « un export de
post-traitement trie chaque flux », « la ligne de commande exporte en CSV, lisible par l'import format
personnalisé de BathyView »), note fichiers v0.2 (§ 7 exports). S'appuie sur T03 (`RawReader`,
`RawSessionReader`, `registry.json`), session 4 (`DirectRecipe`, `.hbj` de session), T05a (exécutable, langue,
`LangEn.inc`). Question à l'auteur : `A-VALIDER.md` Q28.

**Commence par un plan** et attends la réponse à Q28 avant d'écrire du code. Noms des commandes, options,
textes, colonnes du CSV et traitement des données simulées passent par l'auteur (§ 6.2, points 1, 4 et 5).

## À faire (une session)

1. **Commandes dans l'exécutable `hydrobridge`** (Q28 a) : sans commande, le service comme aujourd'hui ;
   `main` mince, chaque commande dans `apps/hydrobridge/src/cli/` (essayable sans processus, sortie et erreurs
   par des flux donnés) ; code de sortie 0 / 1 / 2 (réussi / échec / usage) ; aide par `--aide` / `--help` et par
   commande ; messages traduits par `LangEn.inc` (langue du système, `--langue fr|en`).
2. **`info`** : un brut `.hbr.mcap`, un `.hbj` ou un dossier de session. Brut : session, fichiers et index,
   complet ou non (arrêt brutal), profil, version de HydroBridge, simulé, `host_id`, canaux (connexion, transport,
   nombre de messages, première / dernière heure), événements (`/hb/events` : pertes et retours de source,
   changements de configuration), repères d'horloge, anomalies tolérées. `.hbj` : entête (version, taille
   d'enregistrement, masque, flux), nombre de sondes par flux et par état, emprise, intervalle de temps, simulé /
   estime. Sortie texte lisible ; `--json` pour les outils (clés en anglais).
3. **`rejeu`** (Q28 b) : relit tous les fichiers bruts d'une session (`RawSessionReader`, ordre de réception) et
   les passe dans la recette « direct » (`DirectRecipe`) à l'heure de réception enregistrée, réglages des sondeurs
   pris dans `registry.json` du brut (dernière version avant chaque phrase) ; écrit un **nouveau** `.hbj` (bit 4
   « rejeu » mis, simulé gardé), flux triés ; jamais le brut modifié ; dossier de sortie choisi, fichier existant
   jamais remplacé sans `--remplacer`. Résultat attendu sur une capture HydroSim : mêmes sondes que le `.hbj`
   écrit en direct, au bit « rejeu » près (essai).
4. **`export`** (Q28 c, d) : `.hbj` (ou session) → CSV comme Q28 le dira ; tri par temps ; écrit par `libs/util`
   (fichier temporaire puis remplacement) ; rejetées exclues sauf option ; données simulées comme Q28 d.
   Lisible par l'import « format personnalisé » de BathyView (essai : le CSV produit relu par `PointCloud` de
   BathyView avec le format documenté, positions et profondeurs identiques).
5. **Option e de Q28** (si acceptée) : `rejeu --servir` sert la session rejouée sur le WebSocket comme le direct
   (au rythme ×1 à ×N) et renvoie la navigation vers OpenCPN, pour revoir une sortie dans BathyView sans bateau ;
   reprend le banc `test_ws --serve` (une seule implémentation : le banc devient un client de cette commande).
6. **Code commun** : lecture d'une session (brut ou `.hbj`) et écriture CSV dans `apps/hydrobridge/src/` (seul
   HydroBridge s'en sert) ; ce qui servirait à BathyView (lecture `.hbj`) est déjà dans `libs/model`.
7. **Essais** (`tests/hydrobridge/test_cli.cpp`, ctest `hydrobridge_cli`, captures HydroSim, jamais `DATAtest`) :
   `info` d'un brut complet, d'un brut coupé (arrêt brutal), d'un brut abîmé (somme fausse : refusé), d'un
   `.hbj` ; `rejeu` = direct (au bit 4 près), sortie existante refusée ; `export` relu par `tools/` (Python,
   calcul indépendant à partir du `.hbj` par `tools/hbj.py`) et par le lecteur de BathyView ; simulé marqué ;
   codes de sortie ; `tools/check_lang.py` (nouveaux textes traduits).
8. **Documentation** : `docs/hydrobridge/ligne-de-commande.md` (FR) et sa version anglaise ; exemples en
   PowerShell et en shell Unix ; renvoi depuis la conception (§ 12, V0 point 7).

## Fin de tâche

- Windows x64 (`build.ps1 -Cible hydrobridge`) ; essais réussis ; 0 avertissement.
- Si BathyView est touché (lecture du CSV dans l'essai, rien d'autre) : WSL Debian GCC puis Clang, 0 avertissement.
- CI verte ; `apps/hydrobridge/CHANGELOG.md` (« Non publié »), `docs/DECISIONS.md` à jour ; conception § 12 :
  V0 point 7 marqué fait ; commit et push.

## Hors champ

Recettes de post-traitement autres que « direct » (horloge, latence, attitude, marée, réduction au zéro : V1 et
suivantes) ; éditions de sondes ; exports GeoTIFF, GPX, Parquet, CSB ; conversion d'autres formats (`.sl2`,
`.sl3` : V2) ; source « Direct » de BathyView (plusieurs sessions affichées, Q27 : tâche BathyView à part).
