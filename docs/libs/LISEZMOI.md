# Documents

Bibliothèques communes (`libs/`, ex-`bathycore`). Pas de document de conception propre : la référence est
[`../architecture.md`](../architecture.md) (§ 3 formats, § 4 code) ; le contrat C2 est [`../contrat-C2.md`](../contrat-C2.md).

| Partie | Document qui la définit | Où |
|---|---|---|
| toutes | Architecture générale v0.13, § 7 (conventions), § 8.1 (code partagé, propriétaires, règles d'amorçage, code tiers), décisions D9, D10, D12, D13, G1–G5 | [`../archives/OpenCPN-architecture-generale.md`](../archives/OpenCPN-architecture-generale.md) (v0.9) ; résumé dans [`../DECISIONS.md`](../DECISIONS.md) |
| `util` | Convention D9 : ouverture des fichiers (chemins UTF-8, positions 64 bits) ; JSON, SHA-256 (FIPS 180-4), lecture des nombres, zlib et archives zip / 7z, repris de PersonalDepth ; heures UTC ISO 8601 (`Time.h`), nom `_SIMULATION` des exports (T19h) ; code tiers (D13) : [`../../deps/README.md`](../../deps/README.md) ; comparaison avec l'ancien code : [`bathycore-util-comparaison-decompression.md`](bathycore-util-comparaison-decompression.md) | architecture § 7 et § 8.1 |
| `model` | Contrat C2 v0.5, § 2 (sonde) et § 6 (journal `.hbj`, version G3) | [`../contrat-C2.md`](../contrat-C2.md) |
| `sonar` | Conception de HydroBridge v0.3, § 7 ; tâche T14 (plan de la V2) | [`sonar.md`](sonar.md) |
| `geo` | Tuiles Web Mercator (reprises de BathyView), GeoTIFF 8 bits WGS84 (contrat C2 § 4 bis point 4) ; tâche T14d ; relecture et découpage en tuiles : tâche T14e | [`geo.md`](geo.md) |
| `c2` | Contrat C2 § 4 (messages, client du direct) ; tuiles d'imagerie : tâche T14e | [`c2.md`](c2.md) |

Données de référence des essais : [`../../tests/libs/data/LISEZMOI.md`](../../tests/libs/data/LISEZMOI.md).
