# Données d'essai de T19d (sonars ouverts en direct) — SIMULATION

Données **SIMULÉES** par HydroSim 0.9.16 (non modifié), refaites octet pour octet par
`tools/make_t19d_data.py` (détail des réductions dans l'outil). Aucune donnée réelle.

- Set : copie réduite de `sets/essai_ping_cibles.json` (`set_t19d.json`), session HydroSim `T19D`.
- Fenêtre : 190 à 680 s du levé (heure simulée ; 0 s = 2026-11-26 10:00:00 UTC), plus les trames de démarrage de chaque sortie (t = 0).
- Navire à 3 nœuds (lignes du set inchangées).
- Ping 1D : 115 kHz, distance 1212 et profil 1300 (200 points), 10 pings/s, voie UDP 9090 de HydroSim ; aération du set (pings sans fond : distance 0, confiance 0). Portée manuelle de 35 m : le 2ᵉ écho est dans le profil.
- Omniscan 450 SS : os_ping_params 2197 et os_mono_profile 2198 (bâbord voie 0, tribord voie 1), portée 40 m, 400 points par bord, 10 pings/s, voie TCP 51200.
- NMEA 0183 du HS75 : GGA et HDT à 5 Hz, RMC et ZDA à 1 Hz, $PHBSIM.
- `index_t19d.tsv` : heure de chaque écriture, pour rejouer les flux à leur rythme.
- Vérité réduite à la fenêtre : `truth_nav` (5 Hz, ± 1 s), `truth_depth` (Ping 1D), `truth_bottom` (dureté du fond sous le Ping 1D), `truth_sidescan` (Omniscan : cible vue, bord, portée oblique, ombre), `truth_targets`.
- Essai de contrôle sans HydroSim : `sonar_data_t19d` (`tests/libs/test_sonar_data.cpp`).

Refaire (PowerShell, avec HydroSim) :

```powershell
D:\Bathymetry\Projets\HydroSim\.venv\Scripts\python.exe -I -B tools\make_t19d_data.py --hydrosim D:\Bathymetry\Projets\HydroSim
```

| Fichier | Octets | SHA-256 |
|---|---|---|
| `index_t19d.tsv` | 421185 | `ab9f2ff7022b06203ee130ad380f05d33a043fa3854f62e130ca525b2bde4015` |
| `set_t19d.json` | 7484 | `bea8cf323ee829110aebc68fe3173a7a77e2b1cc04b9e14e1e27c581219cd43e` |
| `simule_nmea_t19d.nmea` | 320856 | `d3122902dbf1a781fadd342ccd7bf6a93bb34cf88504f647ae3cd780ada9a79e` |
| `simule_omniscan450_t19d.bin` | 8673085 | `cf56fa8b84c75c7b28aaf3e26a846272020aeadaac3ef890d9b137daf952e391` |
| `simule_ping1d_t19d.bin` | 1323094 | `96cf196fd24e8bd0faf0fa911f772b8808256e4c502569b739d514671cd4f476` |
| `truth_bottom_t19d.csv` | 156820 | `8f459b8d0f534d4c27ba0306bfdc8403dc2fc015b67be97c59239d435edcc2bd` |
| `truth_depth_t19d.csv` | 854593 | `d71c00e2b3ec8ea883a22af4c681b82e3404864847591c5066dc4df49309f3a1` |
| `truth_nav_t19d.csv` | 480443 | `462446d89fa9667a2e4ebd364acc6e3c1868f14f99944dafd515bb805b4d02ab` |
| `truth_sidescan_t19d.csv` | 65311 | `a7e8a403081b0191e9d15f6babf2c50891acd8f4136525d710c87c9b198f3592` |
| `truth_targets_t19d.csv` | 437 | `7092e096e01d0239c313fb3912a716cfa8ca909e7f5705eb46661fd38759e55e` |
