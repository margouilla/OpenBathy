# HydroBridge

*Nom provisoire / provisional name.*

## Français

**Application autonome** (service + page web locale + ligne de commande ; PC ou Raspberry Pi, 64 bits)
d'**acquisition** des instruments du bord (GNSS, compas, centrale d'attitude, sondeur, sonar…) et de
**traitement** en direct et en post-traitement. Elle envoie ses sondes à BathyView (plugin OpenCPN) par le
réseau local et la navigation à OpenCPN (UDP). Voir [`../../docs/architecture.md`](../../docs/architecture.md).

**État : développement (V0).** Le dossier contient le brut d'acquisition (MCAP), les connexions NMEA 0183
directes (série, UDP, TCP), le service du direct (sondes `DPT` / `DBT` positionnées par le GNSS, envoyées à
BathyView par WebSocket, port 10120, contrat C2), le renvoi de la navigation vers OpenCPN et l'exécutable du
service autonome (`hydrobridge` : configuration par fichier, page web locale, appairage, commandes) et sa ligne
de commande (`info`, `rejeu`, `export` CSV), avec leurs essais (`tests/hydrobridge/`). Repris de `HydroBridge_pi` (historique conservé).

### Lancer le service

```powershell
.\build-x64\bin\Release\hydrobridge.exe                      # configuration par défaut
.\build-x64\bin\Release\hydrobridge.exe --config D:\essai\hydrobridge.json
.\build-x64\bin\Release\hydrobridge.exe --nouveau-code        # nouveau code d'appairage, puis s'arrête
```

La **page web** (`http://localhost:10120/` sur la machine, `http://<adresse de la machine>:10120/` depuis une
tablette ou un téléphone du bord) montre l'état des sources, du brut, du renvoi et du direct, et permet de régler
HydroBridge, de commencer ou d'arrêter un enregistrement et de gérer les appareils appairés ; elle marche sans
Internet. Une connexion lit du NMEA 0183 ou, par une passerelle, du NMEA 2000 (réglage *Format* : Yacht Devices
RAW, Actisense ASCII, Actisense NGT-1) ; la page montre alors les appareils vus sur la dorsale (adresse, modèle, PGN
reçus) et un sondeur NMEA 2000 se règle par `<connexion>/<adresse>` (ex. `n2k/35`). Les connexions NMEA 2000 ne
sont pas renvoyées vers OpenCPN : il se connecte lui-même à la passerelle.

Le service tourne dans sa console jusqu'à **Ctrl+C** (ou la fermeture de la console, ou `SIGTERM` sous Linux) ;
l'enregistrement en cours est alors fermé proprement. Au lancement, il affiche l'adresse de la page
(`http://localhost:10120/`, et l'adresse de la machine sur le réseau du bord), le **code d'appairage** et le
dossier des données.

| Fichier | Windows | Linux / Raspberry Pi | macOS |
|---|---|---|---|
| Dossier de configuration | `%APPDATA%\OpenBathy\HydroBridge\` | `~/.config/hydrobridge/` | `~/Library/Application Support/HydroBridge/` |
| Données (un dossier par session : brut `.hbr.mcap` et journal `.hbj`) | `Documents\HydroBridge\` | `~/HydroBridge/` | `~/Documents/HydroBridge/` |

Dans le dossier de configuration (ou celui du fichier donné par `--config`) :
- `hydrobridge.json` : réglages, créés au premier lancement (une connexion UDP `nmea` sur le port 10110, renvoi
  vers `127.0.0.1:10111`, page sur le port 10120, enregistrement dès le lancement), modifiables à la main ou par la
  page web ; un fichier mal écrit empêche le démarrage, avec un message par erreur ; il ne contient aucun secret,
  mais le dossier de données et les noms des connexions peuvent révéler un nom d'utilisateur ou de bateau : le relire
  avant de l'envoyer pour une aide, jamais sur un forum public ;
- `installation.json` : identifiant anonyme de l'installation (tiré une fois ; jamais le nom de la machine) ;
- `appairage-code.txt` : code d'appairage (6 chiffres ; on peut y écrire le sien) ; `appairage.json` : appareils
  appairés (empreinte de leur jeton seulement).

Lecture libre depuis le réseau du bord (BathyView, état) ; les **commandes** (réglages, début / fin
d'enregistrement, appareils) demandent le code, saisi une fois par appareil ; depuis la machine elle-même, pas de
code. Protocole : [`../../docs/hydrobridge/interface-commande.md`](../../docs/hydrobridge/interface-commande.md).
Le banc d'essai `test_ws --serve` (rejeu d'une capture HydroSim) reste disponible pour les essais à la main.

### Ligne de commande

```powershell
hydrobridge info   <dossier de session>             # brut et journal : fichiers, sources, événements, sondes
hydrobridge rejeu  <dossier de session>             # sondes recalculées à partir du brut (<session>
ejeu\)
hydrobridge rejeu  <dossier de session> --servir    # session revue dans BathyView et OpenCPN, sans bateau
hydrobridge export <dossier de session>             # sondes en CSV (session simulée : …_SIMULATION.csv)
```

Détail, colonnes du CSV et réglages d'import dans BathyView :
[`../../docs/hydrobridge/ligne-de-commande.md`](../../docs/hydrobridge/ligne-de-commande.md).

### Matériel pour les connexions NMEA 0183

- **UDP / TCP** : rien à acheter si un multiplexeur Wi-Fi ou une passerelle est déjà à bord.
- **Série** : NMEA 0183 est en RS-422 (différentiel) et un PC n'a plus de port série. Adaptateur
  **USB – NMEA 0183 / RS-422 à isolation galvanique** recommandé (évite les boucles de masse avec le bord), sans
  marque imposée ; un adaptateur USB – RS-232 ordinaire marche souvent en écoute seule, sans garantie.
- **Raspberry Pi** : même adaptateur USB ; **jamais** de branchement direct sur les broches UART (3,3 V).
- Essais sans matériel : ports virtuels (com0com sous Windows, pty sous Linux / macOS).

### Renvoi de la navigation vers OpenCPN

HydroBridge ouvre seul les ports des instruments ; il renvoie à OpenCPN les phrases NMEA 0183 reçues, telles
quelles, en UDP vers **`127.0.0.1:10111`** par défaut (toutes les phrases, sauf celles à somme fausse ou absente ;
`$PHBSIM` des données simulées comprise). Dans OpenCPN, une fois : *Options → Connexions → Ajouter une
connexion* : **réseau, UDP, adresse `127.0.0.1`, port `10111`, entrée seulement** (ne pas cocher la sortie :
OpenCPN renverrait le flux à HydroBridge). HydroBridge refuse lui-même un renvoi vers un port qu'il écoute.

- Documents de conception : [`../../docs/hydrobridge/`](../../docs/hydrobridge/LISEZMOI.md)
- Compilation : `build.ps1 -Cible hydrobridge` à la racine (Windows x64), ou CMake à la racine (Linux, macOS)

## English

**Standalone application** (service + local web page + command line; PC or Raspberry Pi, 64-bit) that
**acquires** onboard instruments and **processes** them live and afterwards; it sends soundings to BathyView
over the local network. **Status: development (V0)** — raw-data recording (MCAP), direct NMEA 0183
connections (serial, UDP, TCP) and the live service (`DPT` / `DBT` soundings positioned by GNSS, sent to BathyView
over WebSocket, port 10120), and forwarding of navigation to OpenCPN (NMEA 0183 over UDP to `127.0.0.1:10111` by
default: in OpenCPN, add a network UDP connection on that port, **input only**), and the standalone service
executable `hydrobridge` (settings file `hydrobridge.json` in `%APPDATA%\OpenBathy\HydroBridge\` or
`~/.config/hydrobridge/`, data in `Documents\HydroBridge\` or `~/HydroBridge/`, one folder per session; commands
need the 6-digit pairing code shown at launch, except from the machine itself; stop with Ctrl+C) and its local web page (`http://<machine>:10120/`: status, settings, start / stop, paired
devices; works offline), and its command line (`info`, `replay` [`--serve`], CSV `export`:
[`../../docs/hydrobridge/command-line.md`](../../docs/hydrobridge/command-line.md)), with tests. NMEA 2000 is read
through a gateway (connection *Format*: Yacht Devices RAW, Actisense ASCII, Actisense NGT-1); the page lists the
devices seen on the backbone, an NMEA 2000 sounder is set as `<connection>/<address>` (e.g. `n2k/35`), and NMEA 2000
connections are never forwarded to OpenCPN (it connects to the gateway itself). For a serial link, an **opto-isolated USB – NMEA 0183 / RS-422
adapter** is recommended (no brand required); never wire a Raspberry Pi's 3.3 V UART pins directly. Design
documents are in French.

## Licence / License

GPL v2 ou ultérieure / GPL v2 or later — [`../../LICENSE`](../../LICENSE) ; code tiers / third-party code:
[`../../deps/`](../../deps/README.md).

© 2026 Marcaurelio Franzetti (margouilla)
