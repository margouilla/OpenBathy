# T05 — Service autonome, configuration et page web (V0 → V1 « service autonome »)

Date : 2026-11-30. Applique : architecture OpenBathy v0.1 (§ 2 « interface de HydroBridge (décidée) » : une seule
interface de commande réseau, JSON par WebSocket, toute interface en est un client, d'abord une page web locale
servie par le service ; § 5 ; § 6.2), conception HydroBridge v0.3 (§ 4.2 enveloppes : service autonome ; § 10
publics), contrat C2 v0.6 (§ 4.2 accès : lecture libre, commandes avec code d'appairage ; § 8 point 19).
S'appuie sur T03 (brut, seuils Q7, `host_id` Q8), T04 (connexions, Q11 et Q12), T04b (renvoi, Q20) et la
session 4 (service du direct, `test_ws --serve`, Q16, Q17). Questions à l'auteur : `A-VALIDER.md` Q21 à Q25
(T05a), Q26 (T05b).

**Commence par un plan** et attends sa validation avant d'écrire du code. Toute fenêtre, texte, réglage visible,
valeur par défaut et l'appairage passent par l'auteur (§ 6.2, points 1, 4 et 5).

## Découpage

Trop gros pour une session : deux sessions, chacune avec sa CI verte, ses journaux et son commit.

| Session | Contenu | Questions |
|---|---|---|
| **T05a** (**faite** le 2026-11-30 ; Q21 à Q25 validées ; textes : Q27) | exécutable `hydrobridge`, fichier de configuration, identifiant d'installation, enregistrement démarré / arrêté, commandes et appairage dans le protocole, pages servies en HTTP sur le port du WebSocket (mécanisme seulement), table de traduction FR / EN | Q21 à Q25 |
| **T05b** (**faite** le 2026-11-30 ; Q26 validée) | page web (état, réglages, appairage), ses textes et leur traduction, essai par l'auteur dans un navigateur (PC, téléphone) | Q26 (maquette et liste des textes, proposées au début de T05b) |

## T05a — à faire

1. **Exécutable** `apps/hydrobridge/src/app/` (cible `hydrobridge`, 64 bits) : `main` mince sur une classe `App`
   (essayable sans processus) ; options de ligne de commande (Q21) ; arrêt propre sur Ctrl+C, `SIGTERM`, fermeture
   de la console (`session_end`, fichiers fermés, empreintes) ; messages de la console en français, traduits
   (point 7). Le banc `test_ws --serve` reste pour les essais à la main (rejeu de capture) ; le service réel ne
   rejoue rien.
2. **Configuration** (`Config`, Q22) : fichier JSON versionné (`hydrobridge-config/1`) lu et écrit par `libs/util`
   (écriture dans un fichier temporaire puis remplacement : jamais de fichier à moitié écrit) ; créé avec les
   valeurs par défaut au premier lancement ; réglages vérifiés par les fonctions existantes (`CheckConnectionConfig`,
   `CheckForwardConfig`…), un message par erreur, clé inconnue refusée ; contenu : langue, dossier des données,
   enregistrement au démarrage, session simulée, réseau (adresse, port du WebSocket), connexions (T04), sondeurs
   (immersion du transducteur, Q16 b), renvoi (T04b), seuils du brut (Q7), durée des lots. Aucun secret dans ce
   fichier (il peut être partagé pour une aide).
3. **Identifiant d'installation** (Q8, Q16 a) : UUID v4 tiré au premier lancement, rangé à part
   (`installation.json`), relu ensuite ; `host_id` du brut et `status.host`. Jamais le nom de la machine.
4. **Enregistrement** (Q23) : le service tourne sans session (`status.state` = `idle`, déjà prévu au contrat) ;
   début et fin d'enregistrement par commande ; démarrage automatique au lancement selon la configuration ; un
   dossier par session (Q21) ; réglages changés pendant un enregistrement : appliqués comme Q23 le dira.
5. **Commandes et appairage** (Q24, Q17 reportée ici) : messages ajoutés au protocole (2.0 → **2.1** : types
   nouveaux, BathyView les ignore), décrits dans `docs/hydrobridge/interface-commande.md` (le contrat C2 ne décrit
   que ce dont BathyView a besoin, § 4 canal 1) :
   - lecture libre : `state` (état détaillé pour la page : sources et compteurs T04, brut, renvoi T04b, direct,
     derniers messages du service), `config` (configuration courante, sans secret) ;
   - avec appareil appairé : `pair` (code → jeton), `auth` (jeton, une fois par connexion), `set_config`,
     `record_start`, `record_stop`, `devices`, `unpair`, `new_code` ;
   - sans appairage : `error` `refused` (comme aujourd'hui) ; trop d'essais de code : `error` `busy` ;
   - BathyView n'envoie toujours que `hello` et `fetch` (contrat § 4.2 inchangé).
6. **HTTP sur le port du WebSocket** (`libs/net`, `WsServer`) : gestionnaires de pages (CivetWeb
   `mg_set_request_handler`), contenus en mémoire (compilés dans l'exécutable : aucun fichier ouvert par
   CivetWeb, `NO_FILES` gardé) ; en T05a, une page minimale (« HydroBridge <version> — page en préparation »,
   texte à valider avec Q26) pour l'essai du mécanisme.
7. **Traduction** (Q25) : table française → anglaise propre à HydroBridge (`apps/hydrobridge/src/lang/`), `Tr` de
   HydroBridge donné à `bathycore::util::SetTranslator` au démarrage (messages de `libs/` traduits aussi) ; la même
   table servira à la page (T05b) ; essai : toute chaîne passée à `Tr` a sa traduction (`tools/check_lang.py`).
8. **Essais** (`tests/hydrobridge/test_app.cpp`, ctest `hydrobridge_app`, HydroSim rejoué, jamais `DATAtest`) :
   - configuration : défaut créé, relu identique, écriture interrompue sans effet, erreurs (port, connexion,
     boucle de renvoi, clé inconnue) avec leur message ;
   - identifiant d'installation stable d'un lancement à l'autre, absent du fichier de configuration, jamais le nom
     de la machine ;
   - capture HydroSim (`tests/hydrobridge/data/hydrosim_nmea0183.tsv`, simulée) rejouée en UDP vers l'`App` :
     `state` (sources actives, compteurs, renvoi), sondes reçues par un client C2 sans code ;
   - appairage : commande sans jeton refusée, code faux refusé puis `busy` après N essais, code juste → jeton,
     jeton accepté après reconnexion et après redémarrage, `unpair` le révoque, `new_code` ;
   - `record_stop` → `session_end`, `idle`, fichiers fermés ; `record_start` → nouvelle session et nouveau dossier ;
     `set_config` appliqué et écrit ; `set_config` invalide refusé sans rien changer ;
   - HTTP : `GET /` sert la page, chemin inconnu → 404, `/v2` reste la WebSocket ;
   - exécutable lancé par l'essai (fichier de configuration temporaire, port libre) : page servie, `hello`, arrêt
     propre (Ctrl+Break sous Windows, `SIGTERM` ailleurs) avec `session_end` et brut lisible (`RawReader`).
9. **Documentation** : `apps/hydrobridge/README.md` (lancer le service, fichier de configuration, appairage),
   `docs/hydrobridge/interface-commande.md`, conception § 12, contrat C2 (renvoi vers le nouveau document,
   point 19), journaux.

## T05b — à faire (précisé au début de T05b)

1. Page web (`apps/hydrobridge/web/` : HTML, CSS, JavaScript sans bibliothèque ni ressource extérieure : elle
   marche en mer sans Internet), compilée dans l'exécutable ; lisible sur téléphone.
2. Vues (maquette Q26) : **État** (sources : état, transport, phrases, sommes fausses, pertes ; brut : session,
   simulé, fichiers, taille ; renvoi : destination, phrases, abandons, erreurs ; direct : clients, flux, sondes,
   journal), **Réglages** (connexions, sondeurs, renvoi, brut, réseau, langue), **Appareil** (saisie du code,
   appareils appairés, révocation), boutons début / fin d'enregistrement ; bandeau « SIMULATION ».
3. Textes FR / EN par la table de T05a ; essai : toute clé de la page a sa traduction.
4. Essais : pages servies et complètes ; JavaScript vérifié (`node --check` en CI) ; essai à la main par l'auteur.

## Critères de fin (chaque session)

- `build.ps1 -Cible hydrobridge` et `-Cible bathyview` : 0 erreur, 0 avertissement dans notre code, essais réussis ;
  WSL Debian GCC puis Clang (`-Wall -Wextra`) : 0 avertissement, essais réussis (`libs/net` touché : BathyView
  recompilé).
- CI verte ; `apps/hydrobridge/CHANGELOG.md` (« Non publié »), `libs/CHANGELOG.md` si `libs/` change,
  `docs/DECISIONS.md` à jour ; commit et push.

## Hors champ

Installation comme service du système (unité systemd, service Windows, image Raspberry Pi) et paquets : tâche de
distribution, après accord (§ 6.2 point 3) ; HTTPS ; ligne de commande de post-traitement (T06) ; NMEA 2000,
Signal K ; panneau dans OpenCPN.
