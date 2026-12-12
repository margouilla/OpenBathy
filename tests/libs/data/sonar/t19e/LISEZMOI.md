# Données d'essai de T19e (contacts) — SIMULATION

Données **SIMULÉES** par HydroSim 0.9.5 (non modifié), refaites octet pour octet par
`tools/make_t19e_data.py` (détail dans l'outil). Aucune donnée réelle.

- Set : copie réduite de `sets/essai_cibles_sl.json` comme T14d (`set_t19e.json`), session HydroSim `T19E`.
- Journal `.sl2` du HDS PRO, voie latérale seule (400 échantillons, portée 40 m), de 160 à 235 s du levé (0 s = 2026-11-26 10:00:00 UTC) ; heure vraie du premier ping : `journal_t19e.tsv`.
- Cibles vues avec leur ombre : roche_B (tribord), bloc_C (bâbord), épave_A (bâbord) — `truth_sidescan_t19e.csv` ; position, dimensions, cap et sommet : `truth_targets_t19e.csv`.
- Essai de contrôle sans HydroSim : `sonar_data_t19e` (`tests/libs/test_sonar_data.cpp`).

Refaire (PowerShell, avec HydroSim) :

```powershell
D:\Bathymetry\Projets\HydroSim\.venv\Scripts\python.exe -I -B tools\make_t19e_data.py --hydrosim D:\Bathymetry\Projets\HydroSim
```

| Fichier | Octets | SHA-256 |
|---|---|---|
| `journal_t19e.tsv` | 156 | `077211d6b358ea044f4592dcd2fdef28e033ac06ac213e80830e8c1a45f0ca32` |
| `set_t19e.json` | 5527 | `9dedadbffce3884db71f5bbe3a0c7a54382d0b27329833af5ae3affc438f02cd` |
| `simule_hds_t19e.sl2` | 204008 | `a223b8951e79e543a1a11e5fba722d979e107dab7d9350d74114441607b0d159` |
| `truth_sidescan_t19e.csv` | 5975 | `3d1f83ae3d0f9cbeab4f5187a8d0360918e976e86b90a08779670aa6e24e1417` |
| `truth_targets_t19e.csv` | 437 | `7092e096e01d0239c313fb3912a716cfa8ca909e7f5705eb46661fd38759e55e` |
