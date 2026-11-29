# HydroBridge

*Nom provisoire / provisional name.*

## Français

**Application autonome** (service + page web locale + ligne de commande ; PC ou Raspberry Pi, 64 bits)
d'**acquisition** des instruments du bord (GNSS, compas, centrale d'attitude, sondeur, sonar…) et de
**traitement** en direct et en post-traitement. Elle envoie ses sondes à BathyView (plugin OpenCPN) par le
réseau local et la navigation à OpenCPN (UDP). Voir [`../../docs/architecture.md`](../../docs/architecture.md).

**État : développement (V0).** Le dossier contient le brut d'acquisition (MCAP), les connexions NMEA 0183
directes (série, UDP, TCP) et le service du direct (sondes `DPT` / `DBT` positionnées par le GNSS, envoyées à
BathyView par WebSocket, port 10120, contrat C2), avec leurs essais (`tests/hydrobridge/`). Repris de `HydroBridge_pi` (historique
conservé).

### Matériel pour les connexions NMEA 0183

- **UDP / TCP** : rien à acheter si un multiplexeur Wi-Fi ou une passerelle est déjà à bord.
- **Série** : NMEA 0183 est en RS-422 (différentiel) et un PC n'a plus de port série. Adaptateur
  **USB – NMEA 0183 / RS-422 à isolation galvanique** recommandé (évite les boucles de masse avec le bord), sans
  marque imposée ; un adaptateur USB – RS-232 ordinaire marche souvent en écoute seule, sans garantie.
- **Raspberry Pi** : même adaptateur USB ; **jamais** de branchement direct sur les broches UART (3,3 V).
- Essais sans matériel : ports virtuels (com0com sous Windows, pty sous Linux / macOS).

- Documents de conception : [`../../docs/hydrobridge/`](../../docs/hydrobridge/LISEZMOI.md)
- Compilation : `build.ps1 -Cible hydrobridge` à la racine (Windows x64), ou CMake à la racine (Linux, macOS)

## English

**Standalone application** (service + local web page + command line; PC or Raspberry Pi, 64-bit) that
**acquires** onboard instruments and **processes** them live and afterwards; it sends soundings to BathyView
over the local network. **Status: development (V0)** — raw-data recording (MCAP), direct NMEA 0183
connections (serial, UDP, TCP) and the live service (`DPT` / `DBT` soundings positioned by GNSS, sent to BathyView
over WebSocket, port 10120), with tests. For a serial link, an **opto-isolated USB – NMEA 0183 / RS-422
adapter** is recommended (no brand required); never wire a Raspberry Pi's 3.3 V UART pins directly. Design
documents are in French.

## Licence / License

GPL v2 ou ultérieure / GPL v2 or later — [`../../LICENSE`](../../LICENSE) ; code tiers / third-party code:
[`../../deps/`](../../deps/README.md).

© 2026 Marcaurelio Franzetti (margouilla)
