# T04 — Connexions NMEA 0183 directes (V0, étape 5)

Date : 2026-11-29. Applique : architecture OpenBathy v0.1 (§ 3 C1, § 5, § 6.2), conception HydroBridge v0.3
(§ 4.3 liaison directe, § 6 entrées, § 12 V0 étape 5), note fichiers v0.2 (§ 2.1, § 2.2 `nmea0183`, § 2.3, § 2.7,
§ 3 base de temps ; précisions de T04 au § 2.8). S'appuie sur T03 (`RawRecorder`, `RawReader`). Questions à
l'auteur : `A-VALIDER.md` Q11 à Q13 (Q11, Q12 et Q13 b validées le 2026-11-29 avec le plan ; Q13 a laissée au choix de Claude Code : comme proposé, README de HydroBridge).

**Commence par un plan** et attends sa validation avant d'écrire du code.

## But

HydroBridge ouvre lui-même ses connexions NMEA 0183 (série, UDP, TCP) et devient le multiplexeur du bord
(conception § 4.3) : **une connexion = un fil = un canal `/raw/<connexion>`** de `RawRecorder`. Chaque phrase est
enregistrée telle que reçue (somme fausse comprise), horodatée à la réception. Les heures GNSS lues dans `ZDA` et
`RMC` donnent les repères `/hb/clock` `{mono_ns, gnss_utc_ns, source}` (note § 3) ; la perte et le retour de chaque
source sont notés dans `/hb/events` (`source_lost`, `source_back`).

## À faire

1. **Transports** (`apps/hydrobridge/src/io/`, `hb_io`, sans wxWidgets) :
   - série : Windows (`CreateFileW` `\\.\COMn`, `SetCommState`, délais de lecture) ; Linux / macOS (`termios` brut,
     `O_NOCTTY`, accès exclusif `TIOCEXCL` : un port ne s'ouvre qu'une fois) ; débit, 8N1, sans contrôle de flux ;
   - UDP : écoute d'un port (adresse d'écoute réglable, diffusion reçue), plusieurs phrases par datagramme ;
   - TCP : client vers `hôte:port` (multiplexeurs, passerelles Wi-Fi), reconnexion automatique ;
   - attente bornée (≈ 200 ms) pour que chaque fil s'arrête vite ; port 0 accepté (essais : port tiré par le
     système, relu ensuite).
2. **Découpage NMEA 0183** (`NmeaFramer`) : message = de `$` / `!` jusqu'au `\n` compris (octets gardés tels quels,
   `\r` compris s'il est là ; somme fausse gardée) ; phrase coupée entre deux lectures recollée ; phrase
   interrompue (nouveau `$`, fin de datagramme, transport fermé) ou trop longue (1024 octets) **gardée telle quelle**
   et comptée ; octets hors phrase écartés et comptés ; un datagramme UDP peut porter plusieurs phrases.
3. **Décodage minimal** (`apps/hydrobridge/src/decode/`, `hb_decode`) : somme de contrôle, champs, heure UTC de
   `ZDA` (date complète) et de `RMC` (statut `A` seulement, année sur deux chiffres : 1980–2079), toute
   origine (`GP`, `GN`, `GL`, `II`…). Phrase à somme fausse : enregistrée, jamais utilisée pour un repère.
4. **Connexion** (`Connection`, un fil chacune) : ouverture, lecture, découpage, `RawRecorder::write`, repère GNSS ;
   états **en attente → active → perdue → active** ; `source_lost` avec motif (`silence`, `port absent`,
   `connexion refusée`, `connexion fermée`, `erreur de lecture`…) quand rien n'arrive pendant le délai de silence
   ou que le transport tombe ; réouverture / reconnexion périodique ; `source_back` à la première phrase reçue
   ensuite. Compteurs par connexion (phrases, octets, sommes fausses, octets écartés, pertes) lisibles par
   l'appelant (état des sources pour T05).
5. **`RawRecorder`** (sans changer le format) : `write` rend le `mono_ns` du message ; `gnssClock(mono_ns,
   gnss_utc_ns, source)` écrit le repère `/hb/clock` (`source` = nom de la connexion, plus le champ `sentence` :
   adresse de la phrase, ex. `GPZDA`).
6. **`Acquisition`** : ouvre la session `RawRecorder`, démarre et arrête les connexions décrites par l'appelant
   (structure C++ ; la configuration par fichier et par la page web viennent avec T05). Aucun réglage visible dans
   cette tâche.
7. **Essais** (`tests/hydrobridge/test_nmea.cpp`, ctest `hydrobridge_nmea`), **HydroSim rejoué, jamais `DATAtest`** :
   - capture de référence `tests/hydrobridge/data/hydrosim_nmea0183.tsv` (données **simulées**) : temps simulé,
     sortie, phrase ; produite par `tools/make_nmea_capture.py` à partir de HydroSim (moteur `--fast`, appel
     `monitor` du moteur, sans modifier HydroSim) et du set `tests/hydrobridge/data/set_t04.json` (GNSS en 0183 :
     `RMC`, `GGA`, `ZDA` ; sondeur : `DPT`, `DBT` ; `$PHBSIM` ; sommes fausses ; appareil coupé 20 s ; horloge
     décalée) ; `--check` vérifie que la capture rangée est reproduite ;
   - rejeu accéléré par l'essai lui-même vers une connexion UDP, une TCP (l'essai joue le serveur, puis le coupe
     et le relance) et une série (paire pty sous Linux / macOS ; sous Windows paire com0com donnée par
     `HB_TEST_COM=COM21,COM22`, sinon sauté et signalé) ;
   - contrôles : chaque phrase rejouée retrouvée octet pour octet et dans l'ordre dans son canal ; `sequence` sans
     trou ; un repère GNSS par `ZDA` / `RMC` valide, `gnss_utc_ns` exact, aucun pour une somme fausse ou un
     `RMC` `V` ; `source_lost` (`silence`) pendant la coupure de l'appareil et (`connexion fermée`) à la coupure du
     serveur TCP, `source_back` ensuite ; session et canaux marqués simulés ; `mcap doctor` si l'outil est là ;
   - essais unitaires du découpage (coupures, `\n` seul, déchets, phrase trop longue) et du décodage `ZDA` / `RMC`.
8. **Documentation** : note fichiers § 2.8 (repère GNSS, motifs de `source_lost`, règles de découpage) ;
   conception § 12 (étape 5 faite, renvoi vers OpenCPN à part) ; journaux.

## Critères de fin

- `build.ps1 -Cible hydrobridge` et `-Cible bathyview` : 0 erreur, 0 avertissement dans notre code, essais réussis ;
  WSL Debian GCC puis Clang (`-Wall -Wextra`) : 0 avertissement, essais réussis.
- CI verte (HydroBridge : Windows x64, Debian 12 x86_64 et arm64, macOS ; `libs/` partout).
- `apps/hydrobridge/CHANGELOG.md` (« Non publié »), `docs/DECISIONS.md` à jour ; commit et push.

## Hors champ

Renvoi du flux vers OpenCPN (tâche à part, A-VALIDER Q13) ; NMEA 2000, Signal K (V1) ; décodage des sondes et
recette « direct » (conception § 13 B.9 : un chemin par sondeur, appliqué avec la première production de sondes) ;
configuration par fichier, page web, service (T05) ; ligne de commande (T06) ; PPS.
