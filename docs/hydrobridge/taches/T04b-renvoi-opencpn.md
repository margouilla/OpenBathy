# T04b — Renvoi de la navigation vers OpenCPN (V0, étape 5, suite)

Date : 2026-11-30. Applique : architecture OpenBathy v0.1 (§ 2 « renvoi de la navigation à OpenCPN (UDP) », § 6.2),
conception HydroBridge v0.3 (§ 4.3 liaison directe : HydroBridge est le multiplexeur du bord, « en évitant les
boucles » ; § 9 renvoi vers OpenCPN), contrat C2 v0.6 (§ 4, canal 3 : navigation vers OpenCPN, hors contrat).
S'appuie sur T04 (connexions directes, `Connection`, `Acquisition`) et sur la session 4 (service du direct,
`test_ws --serve`). Tâche séparée de T04 par l'auteur (A-VALIDER Q13 b, validé le 2026-11-29 ; renvoi accepté le
2026-11-30).

**Commence par un plan** et attends sa validation avant d'écrire du code. Les réglages visibles et leurs valeurs par
défaut passent par l'auteur (§ 6.2, points 1, 4 et 5 : questions dans `docs/A-VALIDER.md`).

## Pourquoi

HydroBridge ouvre seul les ports des instruments (un port série ne s'ouvre qu'une fois ; UDP exclusif). OpenCPN ne
reçoit donc plus la position du bateau, le cap, la vitesse… Essai de l'auteur (session 4) : les sondes du direct
s'affichent dans BathyView, mais le bateau n'est pas sur la carte. En attendant, les essais passent par la dorsale
NMEA 2000 de HydroSim (UDP 1457, lue directement par OpenCPN).

## À faire (à préciser dans le plan)

1. **Sortie de renvoi** (`apps/hydrobridge/src/io/`, `hb_io`) : NMEA 0183 en UDP vers OpenCPN (adresse et port
   réglables ; proposé : `127.0.0.1:10111` — à valider), phrases **telles que reçues** (octets du brut, somme
   comprise), au fil de l'eau, sans retard ajouté. Plus tard (hors champ) : TCP, série.
2. **Choix des phrases renvoyées** : toutes, ou par connexion et par type (RMC, GGA, VTG, HDT, ZDA…) ; phrases à
   somme fausse et `$PHBSIM` : renvoyées ou non (à proposer). Une source simulée reste simulée pour OpenCPN aussi
   (rien à cacher).
3. **Prévention des boucles** : jamais de renvoi vers une adresse et un port qu'écoute une connexion de HydroBridge ;
   réglage refusé avec un message clair ; essai d'une boucle volontaire.
4. **État** : compteurs (phrases renvoyées, erreurs d'envoi) lisibles par l'appelant (état pour la page web, T05) ;
   le renvoi ne doit jamais ralentir l'acquisition (envoi hors du verrou du brut, file bornée).
5. **Banc d'essai** : `test_ws --serve` renvoie la navigation (réglage par défaut), pour essayer avec OpenCPN.
6. **Essais** (`tests/hydrobridge/`, données HydroSim simulées, jamais `DATAtest`) : capture rejouée → phrases
   renvoyées reçues par un socket d'essai, octet pour octet et dans l'ordre ; filtre par type ; boucle refusée ;
   aucune perte du brut quand la destination est absente.
7. **Documentation** : conception § 12 (étape 5 terminée), journaux.

## Critères de fin

- `build.ps1 -Cible hydrobridge` et `-Cible bathyview` : 0 erreur, 0 avertissement dans notre code, essais réussis ;
  WSL Debian GCC puis Clang : 0 avertissement, essais réussis.
- CI verte ; `apps/hydrobridge/CHANGELOG.md` (« Non publié ») et `docs/DECISIONS.md` à jour ; commit et push.

## Hors champ

Phrases corrigées renvoyées (DPT réduit, conception § 9) ; NMEA 2000 et Signal K vers OpenCPN ; page web (T05).
