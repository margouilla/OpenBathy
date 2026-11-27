# T02b — `bathycore` v0.1.1 : champ absent et ordre des sondes (G4, G5)

Date : 2026-11-27. Applique : architecture v0.9 (§ 3.2, G4 et G5), contrat v0.4 § 4 et § 6.5 (précisions du
2026-11-27, déjà écrites dans `docs/`). Petite tâche, à faire **avant T03**.

**Commence par un plan** (court) et attends sa validation.

## À faire dans `D:\Bathymetry\Projets\bathycore\`

1. **G4 — champ absent** : vérifier, et compléter si besoin, que l'API rend **255** pour `fix` **et** pour `chan`
   dès que leur bit de masque est à 0, **quels que soient les octets du fichier**, et NaN / 0 pour les autres champs
   absents. Essai : fichier dont le masque met `fix` et `chan` à 0 alors que les octets portent 7 et 3 → 255 et 255.
2. **G5 — ordre par flux dans `HbjWriter`** :
   - `append` contrôle, pour chaque flux, que `t` est **croissant ou égal** dans le lot et par rapport à la dernière
     sonde déjà écrite de ce flux ; les flux différents peuvent s'entremêler ;
   - en cas de violation : **rien n'est écrit** (comme pour les autres refus), `false`, et `err` dit le flux, l'indice
     dans le lot et les deux temps ; jamais d'abandon silencieux ;
   - `lastTime(stream)` (ou équivalent) pour que l'appelant puisse filtrer **avant** d'écrire et compter ses refus
     (HydroBridge en direct : `STATUS.streams[].order_refused`) ;
   - le lecteur ne contrôle pas l'ordre (un lecteur trie lui-même s'il en a besoin).
3. **`tools/hbj.py`** : même refus à l'écriture (`ValueError` avec le même détail) ; commande `check` qui signale les
   violations d'ordre d'un fichier existant (sans le refuser à la lecture). Écrit **d'après le contrat**, comme le
   reste du fichier.
4. **Essais** : égalité de `t` acceptée ; recul refusé dans un lot et d'un lot au suivant ; flux entremêlés acceptés ;
   fichier inchangé après un refus ; `lastTime` ; `hbj.py` refuse les mêmes cas (essai croisé) ; les fichiers de
   référence de `tests/data/` passent `hbj.py check` (sinon les régénérer et le dire).
5. **Version** : `CHANGELOG.md` ; étiquette **`v0.1.1`** posée **après relecture** par l'utilisateur ; CI verte sur les
   6 plateformes avant l'étiquette.

## Puis dans `HydroBridge_pi`

6. Sous-module `extern/bathycore` passé à **`v0.1.1`**, dans **un commit à part** (architecture § 8.1) ; essais T01
   inchangés et réussis ; CI verte.
7. Commit séparé pour les documents déjà modifiés dans `docs/` (contrat v0.4 précisé pour G3–G5, architecture v0.9,
   `LISEZMOI.md`) et les consignes `taches/T02b`, `taches/T03`. Relire le diff des documents avec l'utilisateur.

## Critères de fin

0 erreur, 0 avertissement dans `bathycore` ; tous les essais et la lecture croisée réussis ; CI verte des deux
dépôts ; aucun changement de format du `.hbj` (les fichiers `v0.1.0` restent lus à l'identique) ; compte rendu
habituel.
