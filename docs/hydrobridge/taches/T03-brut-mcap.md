# T03 — Enregistreur du brut MCAP (V0, étape 4)

Date : 2026-11-27, mise à jour le 2026-11-28 (architecture v0.14 : JSON et SHA-256 disponibles dans
`bathycore/util`, symboles cachés partout, D13–D14). Applique : architecture v0.14 (§ 3 C1, § 7, § 8.1), note fichiers v0.2 (§ 2 et § 3),
contrat v0.4. Précède T04 (NMEA 0183 direct), qui branchera de vraies connexions sur cet enregistreur.

**Préalable** : `bathycore` **`v0.2.0`** étiqueté (JSON, SHA-256, décompression, symboles cachés). Premier commit de
la tâche, à part : sous-module passé à `v0.2.0`, essais T01 / T02 inchangés et réussis. Si `v0.2.0` n'est pas encore
étiqueté, faire le reste sur `v0.1.1` et garder pour la fin ce qui utilise JSON et SHA-256 (points marqués ★).
Messages de `bathycore` : en français ; HydroBridge n'a pas encore de table de traduction (`util::SetTranslator`
viendra avec l'interface, T05).

**Commence par un plan** (mode plan) et attends sa validation avant d'écrire.

## But

Dans `hb_io`, un **enregistreur de session** qui écrit le brut C1 exactement comme le décrit la note fichiers v0.2
(§ 2.0 à § 2.5, § 3), et un **lecteur** qui le relit, même tronqué. Sans connexion réelle, sans décodage : les
octets viennent des essais (ou de HydroSim rejoué en T04).

## À faire

1. **`RawRecorder`** (`src/io/RawRecorder.h/.cpp`) :
   - ouverture d'une session : identifiant (UUID), dossier, version de HydroBridge, drapeau **simulé**, session
     HydroSim facultative ; métadonnée MCAP `session` ; pièce jointe `registry.json` (texte fourni par l'appelant) ;
   - `addConnection(...)` → canal `/raw/<connexion>`, `message_encoding` parmi ceux de la note § 2.2, métadonnées
     `transport`, `via` (`direct` / `opencpn`), `simulated` ;
   - `write(canal, octets)` : **horodatage pris par l'enregistreur** sur l'horloge monotone (`steady_clock`)
     + décalage fixé à l'ouverture (`log_time` en ns UTC, ne recule jamais) ; `publish_time = log_time` ;
     `sequence` par canal ; octets gardés tels quels ;
   - **plusieurs fils** peuvent écrire en même temps (une connexion par fil en T04) : écritures sérialisées, ordre
     des `log_time` croissant dans le fichier (contrôlé par `mcap doctor`) ;
   - bloc fermé et vidé sur disque **chaque seconde** (fil de service ou à l'écriture), sans compression ;
   - **canal `/hb/clock`** : repère `{mono_ns, system_utc_ns}` à l'ouverture puis toutes les 10 s (la saisie des
     repères GNSS arrivera en T04) ;
   - **canal `/hb/events`** : début / fin de session, début / fin de ligne (numéro), perte / retour d'une source,
     changement de configuration (avec nouvelle pièce jointe `registry.json`), **note de l'opérateur** (texte libre).
     ★ Événements et repères mis en forme **avec le JSON de `bathycore/util`** (une seule implémentation, G2) :
     aucune fonction JSON locale ;
   - **découpage** : nouveau fichier au-delà de 60 min ou 500 Mo (seuils réglables, essais avec de petits seuils),
     même session, numéro croissant, nom `<AAAAMMJJ_hhmmss>_<session8>_<n°>.hbr.mcap` ; chaque fichier a ses
     métadonnées, sa pièce jointe et ses canaux ; événement de passage au fichier suivant ;
   - fermeture : résumé MCAP écrit. ★ **Empreinte SHA-256** de chaque fichier fermé (SHA-256 de `bathycore/util`,
     fichier relu par la couche de fichiers) : rendue à l'appelant (nom, taille, empreinte), et notée dans le fichier
     **suivant** de la session par un événement `previous_file` (un fichier ne peut pas porter sa propre empreinte) ;
     celle du dernier fichier est seulement rendue à l'appelant (le projet de session la gardera, note fichiers § 4).
     Essai : empreinte recalculée à la relecture identique à celle annoncée.
2. **`RawReader`** (`src/io/RawReader.h/.cpp`) : ouverture par `HbFileReader`, lecture du résumé avec repli par
   balayage (fichier sans pied), canaux et métadonnées, pièce jointe, itération des messages par temps ou par
   canal, lecture d'une **suite de fichiers** d'une même session.
3. **Essais** (`tests/test_raw.cpp`) :
   - session simulée de quelques minutes : 3 connexions (`nmea0183`, `n2k-ydraw`, `bytes`), 3 fils qui écrivent
     en même temps, contenu vérifié octet pour octet à la relecture, `log_time` croissant, `sequence` sans trou,
     repères `/hb/clock` présents ;
   - découpage forcé (petits seuils) et relecture de la suite ;
   - arrêt brutal (comme T01) : relecture sans résumé, perte au plus le dernier bloc ;
   - chemin accentué ; métadonnée « simulé » relue ;
   - essai `mcap doctor` / `mcap info` **si l'outil est présent** (sinon sauté et signalé) ;
   - verrous : les essais multi-fils tournent aussi avec la `msvcp140.dll` d'OpenCPN (D10).
4. **Documentation** : décrire dans la note fichiers v0.2 ce que l'implémentation précise **sans changer le format**
   (nom des fichiers, contenu exact des événements et des repères). Tout ce qui changerait le format C1 (nouveau
   canal, nouvel encodage, autre extension) : **s'arrêter** et le signaler (C1 = contrat, architecture § 8 règle 3).

## Critères de fin

- `build.ps1` : 0 erreur, avertissements limités aux C4244 de MCAP ; tous les essais réussis.
- CI verte sur les 6 plateformes.
- Un fichier de session d'essai ouvert avec l'outil `mcap` (sur le poste ou dans la CI) : `doctor` sans erreur.
- Commits relus avant d'être faits ; compte rendu habituel (fait, écarts, questions).

## Hors champ

Connexions réelles et décodage (T04), qualité GNSS et repères GNSS (T04), plugin (T05), ligne de commande (T06),
décompression (inutile au brut, pas de compression en v0).
