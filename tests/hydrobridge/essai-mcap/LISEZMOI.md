# Essai MCAP du 2026-11-27 (décision D5)

Sources de l'essai qui a retenu MCAP pour le brut d'acquisition (contrat C1), repris de
`OpenCPN_HydroBridge\essais\mcap\` (archivé) le 2026-11-28. Compte rendu complet :
[`docs/hydrobridge/HydroBridge_pi-essai-mcap.md`](../../../docs/hydrobridge/HydroBridge_pi-essai-mcap.md).

- `hb_mcap_essai.cpp`, `CMakeLists.txt`, `essai.ps1` : programme et script de l'essai (Windows x86, comme
  OpenCPN) ; MCAP pris dans `deps/mcap-cpp-2.2.0/` du dépôt.
- `resultat-2026-11-27.txt` : sortie de l'essai sur le poste (sortie console en UTF-8 relue en page de code OEM :
  « à » et « é » apparaissent mal, le texte est celui d'origine).

Hors de la compilation d'OpenBathy : gardé comme référence. Les essais maintenus de la couche MCAP sont
`tests/hydrobridge/test_io.cpp` (essai `hydrobridge_io`).
