# Documents

`bathycore` n'a pas de document de conception propre : chaque partie applique les documents de son
propriétaire, qui font foi dans le dépôt de ce module (architecture générale, § 8 règle 2).

| Partie | Document qui la définit | Où |
|---|---|---|
| toutes | Architecture générale v0.13, § 7 (conventions), § 8.1 (code partagé, propriétaires, règles d'amorçage, code tiers), décisions D9, D10, D12, D13, G1–G5 | dépôt `HydroBridge_pi` : `docs/OpenCPN-architecture-generale.md` (copie de la discussion « OpenCPN/Général ») |
| `util` | Convention D9 : ouverture des fichiers (chemins UTF-8, positions 64 bits) ; JSON, SHA-256 (FIPS 180-4), lecture des nombres, zlib et archives zip / 7z, repris de PersonalDepth ; code tiers (D13) : [`../deps/README.md`](../deps/README.md) ; comparaison avec l'ancien code : [`bathycore-util-comparaison-decompression.md`](bathycore-util-comparaison-decompression.md) | architecture § 7 et § 8.1 |
| `model` | Contrat C2 v0.4, § 2 (sonde) et § 6 (journal `.hbj`, version G3) | dépôt `HydroBridge_pi` : `docs/HydroBridge_pi-modele-donnees-contrat-v0.4.md` |

Données de référence des essais : [`../tests/data/LISEZMOI.md`](../tests/data/LISEZMOI.md).
