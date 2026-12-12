# Données d'essai de T19d (sonars ouverts en direct) — SIMULATION

Données **SIMULÉES** par HydroSim 0.9.5 (non modifié), refaites octet pour octet par
`tools/make_t19d_data.py` (détail des réductions dans l'outil). Aucune donnée réelle.

- Set : copie réduite de `sets/essai_ping_cibles.json` (`set_t19d.json`), session HydroSim `T19D`.
- Fenêtre : 160 à 315 s du levé (heure simulée ; 0 s = 2026-11-26 10:00:00 UTC), plus les trames de démarrage de chaque sortie (t = 0).
- Ping 1D : 115 kHz, distance 1212 et profil 1300 (200 points), 10 pings/s, voie UDP 9090 de HydroSim.
- Omniscan 450 SS : os_ping_params 2197 et os_mono_profile 2198 (bâbord voie 0, tribord voie 1), portée 40 m, 400 points par bord, 5 pings/s, voie TCP 51200.
- NMEA 0183 du HS75 : GGA et HDT à 5 Hz, RMC et ZDA à 1 Hz, $PHBSIM.
- `index_t19d.tsv` : heure de chaque écriture, pour rejouer les flux à leur rythme.
- Vérité réduite à la fenêtre : `truth_nav` (5 Hz, ± 1 s), `truth_depth` (Ping 1D), `truth_sidescan` (Omniscan : cible vue, bord, portée oblique, ombre), `truth_targets`.
- Essai de contrôle sans HydroSim : `sonar_data_t19d` (`tests/libs/test_sonar_data.cpp`).

Refaire (PowerShell, avec HydroSim) :

```powershell
D:\Bathymetry\Projets\HydroSim\.venv\Scripts\python.exe -I -B tools\make_t19d_data.py --hydrosim D:\Bathymetry\Projets\HydroSim
```

| Fichier | Octets | SHA-256 |
|---|---|---|
| `index_t19d.tsv` | 105296 | `83f2962ec408087e259987196fd236ed79d59d3156b2076667abcfa134b78ebc` |
| `set_t19d.json` | 7134 | `00959e3bab7ba24fa28b40cb088922bb7dfd886ec20023a55190b6418f895040` |
| `simule_nmea_t19d.nmea` | 101671 | `7cffe660b9fbfb097830e958fb6cd52224edb95dad73574f236a3873c4b2766a` |
| `simule_omniscan450_t19d.bin` | 1371835 | `818db8386414332e6a6e8a353cd96eb88515ad5011bcaaeaa1149438db510678` |
| `simule_ping1d_t19d.bin` | 418594 | `0b099d330476b676f095c869dc41083902f4d21c156cb7b59da802b52ba01389` |
| `truth_depth_t19d.csv` | 270061 | `b48165750fd299ba0cd56bd2f96c6bc035f3cbc1e49ee3e2cd087ed157a668b4` |
| `truth_nav_t19d.csv` | 153955 | `68ce9777879891d9a00321d54ba57fda3f170dd82ae3cbf32a136edad37f5633` |
| `truth_sidescan_t19d.csv` | 15320 | `512e4a8b139f987d2c67bf82b3bcc1d74d6f95609d8fa0b6e39751bb9c4ef1dd` |
| `truth_targets_t19d.csv` | 437 | `7092e096e01d0239c313fb3912a716cfa8ca909e7f5705eb46661fd38759e55e` |
