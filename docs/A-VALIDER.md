# À valider par l'auteur (§ 6.2)

Chaque question : date, point du § 6.2, options, recommandation de Claude Code, puis la réponse une fois donnée.

## Q1 — 2026-11-28 — Visibilité du dépôt GitHub `margouilla/OpenBathy` (§ 6.2, point 3)

- **Options** :
  1. **Public dès maintenant** : CI GitHub Actions gratuite et sans limite de minutes, testeurs et contributeurs
     peuvent suivre, cohérent avec la GPL v2+ ; tout l'historique repris (bathycore, HydroBridge_pi,
     PersonalDepth) devient visible.
  2. **Privé jusqu'à la première version** : CI limitée au quota de minutes du compte (Windows et macOS comptent
     double / décuple), passage en public plus tard.
- **Recommandation** : public dès maintenant (§ 9, point 1).
- **Réponse** (2026-11-28) : **public dès maintenant**.

## Q2 — 2026-11-28 — Rendre public l'historique de `HydroBridge_pi` (§ 6.2, point 3)

`margouilla/HydroBridge_pi` est aujourd'hui **privé** (bathycore et PersonalDepth_pi sont déjà publics). Le
reprendre avec son historique dans un OpenBathy public rend visibles ses 5 commits du 2026-11-27 : code
(`src/io`, MCAP), documents de conception et contrats v0.2 à v0.4, consignes de tâches T01 à T03. Vérifié :
aucun mot de passe, jeton ni donnée `DATAtest` dans l'historique ; seule l'adresse électronique de l'auteur
(déjà publique dans les deux autres dépôts).

- **Options** :
  1. Reprendre l'historique complet (public).
  2. Reprendre seulement l'état actuel en un commit (historique laissé dans le dépôt privé).
- **Recommandation** : option 1.
- **Réponse** (2026-11-28) : **historique complet**.

## Q3 — 2026-11-28 — Nom affiché de BathyView dans OpenCPN (§ 6.2, point 1 : interface et textes)

L'étape 4 donne au plugin un nouveau nom et de nouveaux identifiants pour qu'il s'installe à côté de
PersonalDepth. Textes visibles concernés : nom dans la liste des plugins d'OpenCPN, bouton de la barre
d'outils, entrée du menu contextuel, titres des fenêtres et des messages (« PersonalDepth — … »), nom du paquet
et sa description. Le reste de l'interface ne change pas.

- **Options** :
  1. **« BathyView »** partout où « PersonalDepth » apparaît (titres : « BathyView — bathymétrie personnelle ») ;
     description du paquet inchangée sauf le nom.
  2. « BathyView (essai) » dans la liste des plugins et le paquet, « BathyView » ailleurs, pour que les testeurs
     ne le confondent pas avec PersonalDepth.
- **Recommandation** : option 1 (le nom reste provisoire, § 9 point 2).
- **Réponse** (2026-11-28) : **« BathyView » partout**.

## Q4 — 2026-11-28 — Réglages et données de BathyView au premier lancement (§ 6.2, points 1 et 4)

Avec ses propres identifiants, BathyView a ses propres réglages (`/PlugIns/BathyView` dans la configuration
d'OpenCPN) et ses propres dossiers (`…\plugins\BathyView_pi\` : palettes, références verticales). Deux plugins
ne doivent jamais écrire dans la même base en même temps.

- **Options** :
  1. **Départ vierge** : aucun réglage repris ; l'utilisateur choisit un dossier de base (distinct de celui de
     PersonalDepth) comme à la première installation de PersonalDepth.
  2. Reprise des réglages de PersonalDepth au premier lancement (copie en lecture seule : palette, affichage,
     marée…), **sauf** le dossier de la base.
- **Recommandation** : option 1 (aucun changement de comportement ; PersonalDepth intact).
- **Réponse** (2026-11-28) : **départ vierge**.

## Q5 — 2026-11-28 — Accès réseau au service HydroBridge (§ 6.2, point 5 : partage des données, vie privée)

Contrat C2 v0.5 (`contrat-C2.md`, § 4.2) : HydroBridge offre une seule interface WebSocket (port 10120). Elle
porte la position du bateau, les sondes et l'imagerie, et elle reçoit aussi les commandes de la page web
(réglages, début / fin d'enregistrement). BathyView ne fait que lire. Sur un Raspberry Pi sans écran,
HydroBridge doit être joignable depuis le réseau du bord (Wi-Fi).

- **Options** :
  1. **Réseau du bord ; lecture libre, commandes avec code** : tout appareil du réseau du bord lit l'état, les
     sondes et l'imagerie (BathyView s'y branche sans rien saisir) ; changer les réglages ou lancer un
     enregistrement demande un code d'appairage, saisi une fois par appareil (code affiché par HydroBridge, ou
     écrit dans un fichier de la carte SD d'un Raspberry Pi sans écran).
  2. Réseau du bord ; tout avec code : même la lecture demande l'appairage (BathyView compris, une fois).
  3. Machine seule (`localhost`) par défaut ; réseau du bord à activer dans un fichier de réglage (le plus
     fermé ; un Raspberry Pi sans écran demande alors une manipulation de la carte SD).
- Dans tous les cas : rien n'est envoyé hors du réseau local, aucun service extérieur.
- **Recommandation** : option 1.
- **Réponse** (2026-11-28) : **réseau du bord ; lecture libre, commandes avec code**.
- Étape 6 (archivage, 2026-11-28) : **accord de l'auteur pour tout**. Fait : `margouilla/bathycore` et
  `margouilla/HydroBridge_pi` archivés sur GitHub (README de renvoi, lecture seule ; HydroBridge_pi reste privé).
  Essai réel de BathyView par l'auteur : compilation, lecture des bases de PersonalDepth, import Litto3D 1 m : OK.

## Q6 — 2026-11-28 — Tri de `OpenCPN_HydroBridge\` avant archivage (§ 6.2, point 6)

Hors du dépôt `HydroBridge_pi` (déjà repris), le dossier contient :

| Élément | Contenu | Proposé |
|---|---|---|
| `essais\mcap\` | sources de l'essai MCAP du 2026-11-27 (D5) : `hb_mcap_essai.cpp`, `CMakeLists.txt`, `essai.ps1`, `resultats\resultat.txt` ; plus `build\`, une copie de MCAP et des `.mcap` d'essai | **utile** : sources et `resultat.txt` copiés dans `OpenBathy/tests/hydrobridge/essai-mcap/` (référence de D5, cité par `docs/hydrobridge/HydroBridge_pi-essai-mcap.md`) ; `build\`, la copie de MCAP et les `.mcap` non repris |
| `docs\`, `HydroBridge_pi-modele-donnees-contrat*.md` | renvois vers le dépôt, sans contenu | archivés tels quels |
| `Claude outputs\` | deux images d'aperçu (conception, schéma) | archivées (pas dans le dépôt public) |
| `Gemini\Emulateur\` | base SQLite d'équipements marins, scripts de collecte, interface de simulateur, photos d'appareils (23 fichiers, 3 Mo) | archivé, **pas** dans le dépôt public : photos et données collectées de sources tierces, licences inconnues ; la simulation est le rôle de HydroSim |

Archivage : le dossier entier (dépôt `HydroBridge_pi` compris) reste à sa place, passé en **lecture seule**
(attribut Windows), avec un `ARCHIVE-LISEZMOI.md` de renvoi vers OpenBathy. Rien n'est supprimé.

- **Recommandation** : comme proposé.
- **Réponse** (2026-11-28) : **comme proposé**.

## Q7 — 2026-11-29 — T03 : seuils du brut MCAP (§ 6.2, point 4 : taille des fichiers)

La note fichiers v0.2 (§ 8, points 3 et 4) laisse « à trancher » : durée d'un bloc MCAP, seuils de découpage,
fréquence des repères `/hb/clock`. Ils fixent ce qu'un arrêt brutal peut perdre et la taille des fichiers.

- **Options** :
  1. **Comme proposé** : bloc fermé et vidé chaque seconde (perte maximale ≈ 1 s), nouveau fichier toutes les
     60 min ou 500 Mo, repère d'horloge toutes les 10 s ; tous réglables par l'appelant (essais avec de petits
     seuils), sans réglage visible avant l'interface (T05).
  2. Blocs plus longs (5 s : un peu moins de place prise par les index, perte jusqu'à 5 s) ; fichiers de 30 min.
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1** (comme proposé).

## Q8 — 2026-11-29 — T03 : nom du poste dans le brut (§ 6.2, point 5 : vie privée)

La note fichiers v0.2 (§ 2.1) met le **poste** dans la métadonnée `session` de chaque fichier brut. Le nom de
l'ordinateur contient souvent le nom de son propriétaire (« PC-de-Marc ») ; un brut peut être donné à un
chercheur ou partagé (CSB).

- **Options** :
  1. **Jamais le nom de la machine** : l'enregistreur ne le lit pas ; le champ `host` est rempli par l'appelant
     avec un identifiant anonyme tiré au hasard une fois par installation (le service le fera en T05), ou absent.
  2. Nom de la machine tel quel (pratique pour trier les fichiers de plusieurs postes, mais personnel).
  3. Aucun champ poste.
- **Recommandation** : option 1.
- **Réponse** (2026-11-29) : **option 1**, identifiant anonyme tiré une fois par installation ; un
  identifiant anonyme lié à un compte sera peut-être étudié plus tard.
