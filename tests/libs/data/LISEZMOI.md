# Données de référence des essais de `bathycore`

**Données simulées** (HydroSim), publiables. Aucune donnée réelle (`DATAtest`) dans ce dossier.

## `truth_depth.csv` : vérité terrain HydroSim

Les 300 premières lignes de données (et l'entête, toutes colonnes) du `truth_depth.csv` d'une exécution courte
de HydroSim 0.1.0 (session `bd3215a8`), lancée le 2026-11-27 sans rien écrire dans le dossier de HydroSim :

```powershell
cd D:\Bathymetry\Projets\HydroSim
python -B -m hydrosim run sets\reference_dst810_hs75_hds.json --fast --duration 60 `
  --start 2026-11-27T12:00:00Z --out <dossier temporaire> --quiet
```

(Python 3.13 avec `numpy` et `pyproj`, demandés par le set de référence.) Contenu : 200 mesures du sondeur
`dst810`, 100 du `hds`, dont 5 marquées `outlier` (aération, double écho).

## Fichiers `.hbj` et CSV attendus

Produits par `tools/make_refdata.py`, qui n'utilise que `tools/hbj.py` (implémentation Python écrite d'après le
contrat, sans le code C++) ; `make_refdata.py --check` vérifie qu'ils sont reproduits octet pour octet.

| Fichier | Contenu | Lecture attendue |
|---|---|---|
| `ref_36.hbj` / `.csv` | les 300 mesures : `z` = `seabed_below_surface_m` (`zref = surface`), `outlier` non vide → « douteux », drapeau **simulé** ; flux 0 = `hds`, 1 = `dst810` (ordre d'apparition) ; ni `tvu` ni `fix` (masque 0), enregistrements de 36 octets | 300 sondes |
| `ref_52.hbj` / `.csv` | mêmes sondes, masque complet (0x7F), 52 octets ; valeurs **inventées** (index *i* de la sonde) : `tvu = 0,05 + 0,01·z`, `fix = 8` (simulateur), `bi = −20 − 0,5·z`, `e1 = 100 + (i mod 50)`, `e2 = 0,25·e1`, `f_khz` = 200 (`dst810`) ou 83 (`hds`), `chan` = 0 | 300 sondes |
| `ref_tronque.hbj` / `.csv` | 40 premières sondes de `ref_36`, 17 octets coupés (arrêt brutal au milieu d'un enregistrement) | 39 sondes |
| `ref_60.hbj` / `.csv` | 40 premières sondes de `ref_52`, enregistrements de **60** octets (extension future : 8 octets `0xA5` à sauter) | 40 sondes, comme `ref_52` |
| `ref_56.hbj` / `.csv` | mêmes sondes que `ref_52`, masque complet (0xFF : bit 7 `thu`, contrat C2 v0.13), **56** octets ; `thu = 0,05 + 0,01·(i mod 200)` (inventée) | 300 sondes |
| `ref_masque.hbj` / `.csv` | 40 premières sondes de `ref_52`, bit `tvu` du masque mis à 0 alors que les octets portent une valeur | 40 sondes, `tvu` absent |
| `ref_32.hbj` | entête de `ref_36` avec une taille d'enregistrement de 32 | refusé (< 36) |
| `ref_v2.hbj` | entête de `ref_36` avec la version de format 2 | refusé (G3) |

Identifiant de session de tous les fichiers : `3f2a0000-0000-4000-8000-0000000000b1`.

CSV : colonnes `t_us,lat,lon,z,tvu,state,simulated,dr,replay,edited,stream,fix,bi,e1,e2,f_khz,chan`, plus `thu` pour
`ref_56.csv` seulement (les autres CSV sont ceux d'avant la v0.13, inchangés) ; champ vide =
valeur absente ; flottants écrits exactement (`repr` de Python), comparés au bit près.

## Archives de `bathycore::util` (`archives/`)

**Contenu simulé** (texte de sondes inventées, octets pseudo-aléatoires), produit par `tools/make_archives.py` :
`.zip` par Python (`zipfile`), `.7z` par l'outil `7zr` de 7-Zip 26.06 (même version que `deps/lzma-26.06`),
passé par `--7zr`. `attendu.txt` : nom, taille et SHA-256 de chaque fichier extrait ; `make_archives.py --check`
vérifie qu'il est à jour.

| Fichier | Contenu |
|---|---|
| `simule_deflate.zip`, `simule_stocke.zip` | 5 fichiers (dont `sous/dossier/données été.txt` et un fichier vide) et un dossier vide ; deflate / stockés |
| `simule_lzma2.7z`, `simule_lzma_bcj.7z`, `simule_copie.7z`, `simule_delta.7z` | mêmes fichiers ; LZMA2 solide, LZMA + BCJ, copie, Delta non solide |
| `simule_noms_dangereux.zip` | les mêmes, plus `../dehors.txt`, `/absolu.txt`, `C:/lecteur.txt`, `a/../../b.txt` (jamais écrits) |

## `sonar/` : journaux sonar HydroSim (`.sl2`, SIMULÉS)

`simule_hds_pro.sl2` (profil HDS : voies 0, 1, 2 et 5, 30 trames chacune) et `simule_elite.sl2` (profil Elite 4
CHIRP : voies 0 et 2, 30 trames chacune) : les deux journaux d'une exécution de 6 s du set `essai_sl2.json` de
HydroSim 0.1.0 (session `24da3451`), lancée le 2026-12-07 sans rien modifier ni écrire dans le dossier de HydroSim :

```powershell
cd D:\Bathymetry\Projets\HydroSim
.venv\Scripts\python.exe -B -m hydrosim run sets\essai_sl2.json --fast --duration 6 `
  --start 2026-11-26T10:00:00Z --quiet --out <dossier temporaire>
.venv\Scripts\python.exe -B -m hydrosim sonarlog <dossier>\20261126_100000_Essai_sl2\hds_pro.sl2
```

Renommés seulement (`hds_pro.sl2` → `simule_hds_pro.sl2`, `elite.sl2` → `simule_elite.sl2`). Position de départ
48,3801 N, 4,4923 W (rade de Brest, trajet d'essai de HydroSim) ; rien de personnel. Lus par l'essai `sonar` :
nombre de trames et de pings comparé au résumé de `hydrosim sonarlog`, empreintes des sondes et de la mosaïque.
SHA-256 : `simule_hds_pro.sl2` `0977ff1c…71b2df`, `simule_elite.sl2` `6df711b7…6a53`.

## `sonar/` : journaux Humminbird et Garmin de contrôle (T19f, SIMULÉS)

`simule_gen_9xx.DAT`, `simule_gen_helix.DAT`, `simule_gen_solix.DAT`, `simule_gen_onix.DAT` (et les dossiers du
même nom : `B000.SON` à `B004.SON` et leurs `.IDX`) et `simule_gen.RSD` : écrits directement par les encodeurs
`HumminbirdLog` et `RsdLog` de HydroSim 0.9.5 (non modifié) avec les pings synthétiques de
`tools/sonarlog_check.py` (`gen_meta` : heure 100 k + 3 ms, position partant de 48,3801 N, 4,4923 W, profondeur
absente tous les 13 pings, cap aux pings impairs) : voies primaire (200 kHz), secondaire (83 kHz), DownScan
(455 kHz) et latérale (±4 m) ; 14 pings par voie (Humminbird, chaque variante) ou 40 (Garmin). Rien de personnel.
808 Kio en tout avec les `.sl2`. Lus par l'essai `sonar` (champ par champ, copies abîmées) et `hydrobridge_echogram`
(service de l'échogramme) ; comparés aux lecteurs de HydroSim par `sonar_sllib`.

```powershell
$py = "..\HydroSim\.venv\Scripts\python.exe"
& $py tools\make_t19f_data.py --hydrosim ..\HydroSim            # écrit aussi les journaux du set aux cibles
```
