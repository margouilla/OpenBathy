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
