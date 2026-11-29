# Données des essais de HydroBridge

**Données simulées** (HydroSim), publiables. Aucune donnée réelle (`DATAtest`) dans ce dossier. Fichiers gardés
octet pour octet (`.gitattributes`).

## `set_t04.json` : set HydroSim de T04

Tiré de `HydroSim\sets\essai_pilote_gnss.json` (même navire, trajectoire et environnement), réduit à deux
appareils et deux sorties en mémoire :

| Sortie | Appareil | Phrases |
|---|---|---|
| `gnss0183` | compas satellitaire HS75 (RTK) | `GPRMC`, `GPGGA`, `GPZDA` à 1 Hz, `$PHBSIM` |
| `sonde0183` | sondeur DST810 | `SDDPT`, `SDDBT` à 2 Hz, `$PHBSIM` |

Défauts programmés : trames abîmées sur `sonde0183` (probabilité 5 % : somme fausse, caractère changé, ligne
tronquée), sortie `sonde0183` coupée de 60 à 100 s, GNSS à l'estime de 120 à 150 s (`RMC` de statut `V`),
horloge du GNSS décalée de +2 s à 200 s. Départ 2026-11-26 10:00:00 UTC, graine 2026.

## `hydrosim_nmea0183.tsv` : capture rejouée par l'essai `hydrobridge_nmea`

240 s simulées de ce set, 1962 phrases (961 `gnss0183`, 1001 `sonde0183` dont 36 à somme fausse ; 450 heures
GNSS attendues : 240 `ZDA`, 210 `RMC` de statut `A`). Format décrit en tête de `tools/make_nmea_capture.py`.
Fabriquée sans rien modifier ni écrire dans le dossier de HydroSim :

```powershell
cd D:\Bathymetry\Projets\OpenBathy
..\HydroSim\.venv\Scripts\python.exe tools\make_nmea_capture.py --hydrosim ..\HydroSim          # écrit
..\HydroSim\.venv\Scripts\python.exe tools\make_nmea_capture.py --hydrosim ..\HydroSim --check  # vérifie
```

Session HydroSim figée (`t04ref00`) : la capture est reproduite à l'identique.

## `hydrosim_c2_attendu.tsv` : sondes attendues de la recette « direct » (essai `hydrobridge_ws`)

379 sondes (données simulées) calculées à partir de la capture ci-dessus par `tools/c2_expected.py`,
indépendamment du code C++ (chemin `DPT`, `z` = profondeur + décalage, position interpolée, états et estime du
contrat C2 § 2 bis). Temps en secondes simulées ; colonne `v` : vitesse de l'interpolation, qui fixe la
tolérance de position de l'essai. Reproduite à l'identique (essai `hydrobridge_c2_attendu`) :

```powershell
python tools\c2_expected.py           # écrit
python tools\c2_expected.py --check   # vérifie
```
