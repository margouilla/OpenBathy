# Documents de conception de HydroBridge

Repris de `HydroBridge_pi` le 2026-11-28. La référence commune est désormais
[`../architecture.md`](../architecture.md) (OpenBathy v0.2) ; ces documents restent valables pour le détail de
HydroBridge sauf là où l'architecture les remplace (application autonome et non plugin, transport réseau des
sondes, BathyView seul écrivain de la base). L'ancienne architecture générale est dans
[`../archives/`](../archives/OpenCPN-architecture-generale.md).

| Document | Rôle | Version | Origine |
|---|---|---|---|
| [`HydroBridge_pi-conception-v0.3.md`](HydroBridge_pi-conception-v0.3.md) | Conception du module, étapes V0–V3 | v0.3 (2026-11-27, révisée pour l'architecture v0.6) | discussion « OpenCPN/HydroBridge » |
| [`../contrat-C2.md`](../contrat-C2.md) | Contrat C2 (sondes, échanges HydroBridge → BathyView par WebSocket, journal `.hbj`) | v0.5 (2026-11-28 : transport réseau, BathyView seul écrivain) | OpenBathy ; v0.4 dans l'historique git |
| [`HydroBridge_pi-fichiers-acquisition-traitement-v0.2.md`](HydroBridge_pi-fichiers-acquisition-traitement-v0.2.md) | Brut C1 (MCAP), base de temps, projet de traitement | v0.2 (2026-11-27) | discussion « OpenCPN/HydroBridge » |
| [`HydroBridge_pi-essai-mcap.md`](HydroBridge_pi-essai-mcap.md) | Compte rendu de l'essai MCAP (V0, étape 1) : résultats par plateforme, règles MCAP | version 2 (2026-11-27) | essai `..\essais\mcap\` (sources et script restent là-bas) |
| [`ligne-de-commande.md`](ligne-de-commande.md) ([EN](command-line.md)) | Ligne de commande : `info`, `rejeu` (`--servir`), `export` CSV | 2026-12-01 (T06) | OpenBathy |
| [`taches/`](taches/) | Consignes des tâches confiées à Claude Code (`Tnn-*.md`) | — | discussion « OpenCPN/HydroBridge » |
| [`archives/`](archives/) | Versions remplacées, gardées pour l'historique : conception v0.2, fichiers v0.1, contrat v0, v0.2, v0.3 | — | anciennes copies de `..\docs\` et `..\`, à l'identique |
