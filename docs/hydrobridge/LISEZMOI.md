# Documents de conception

Ce dossier **fait foi** (décision D11, architecture générale v0.6, § 8 règle 2) ; la copie du Projet claude.ai
« OPENcpn » en est le miroir. Les anciennes copies hors dépôt (`..\docs\`, `..\essais\mcap\LISEZMOI.md`) sont
remplacées par des renvois.

| Document | Rôle | Version | Origine |
|---|---|---|---|
| [`OpenCPN-architecture-generale.md`](OpenCPN-architecture-generale.md) | Architecture commune à tous les modules (contrats C1–C3, niveaux L0–L4, conventions, `bathycore`, décisions D1…) — **référence, ne jamais modifier ici** | **copie v0.5** (2026-11-27) ; la v0.6 (D10, D11) est parue, **à recopier** depuis le Projet | discussion « OpenCPN/Général » (Projet claude.ai « OPENcpn ») |
| [`HydroBridge_pi-conception-v0.3.md`](HydroBridge_pi-conception-v0.3.md) | Conception du module, étapes V0–V3 | v0.3 (2026-11-27, révisée pour l'architecture v0.6) | discussion « OpenCPN/HydroBridge » |
| [`HydroBridge_pi-modele-donnees-contrat-v0.4.md`](HydroBridge_pi-modele-donnees-contrat-v0.4.md) | Contrat C2 (sondes, messages `HYDROBRIDGE_*_V1`, journal `.hbj`), dont HydroBridge est propriétaire | v0.4 (2026-11-27, brouillon) | discussion « OpenCPN/HydroBridge » |
| [`HydroBridge_pi-fichiers-acquisition-traitement-v0.2.md`](HydroBridge_pi-fichiers-acquisition-traitement-v0.2.md) | Brut C1 (MCAP), base de temps, projet de traitement | v0.2 (2026-11-27) | discussion « OpenCPN/HydroBridge » |
| [`HydroBridge_pi-essai-mcap.md`](HydroBridge_pi-essai-mcap.md) | Compte rendu de l'essai MCAP (V0, étape 1) : résultats par plateforme, règles MCAP | version 2 (2026-11-27) | essai `..\essais\mcap\` (sources et script restent là-bas) |
| [`taches/`](taches/) | Consignes des tâches confiées à Claude Code (`Tnn-*.md`) | — | discussion « OpenCPN/HydroBridge » |
| [`archives/`](archives/) | Versions remplacées, gardées pour l'historique : conception v0.2, fichiers v0.1, contrat v0, v0.2, v0.3 | — | anciennes copies de `..\docs\` et `..\`, à l'identique |
