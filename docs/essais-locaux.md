# Essais locaux sous WSL (Windows)

Avant chaque envoi d'un changement de BathyView ou de HydroBridge (CLAUDE.md), compiler et essayer sous les deux
Debian de WSL. Ensemble, elles couvrent les compilateurs de la CI Linux : **GCC 12** (Debian 12, comme les tâches
bookworm de la CI et Raspberry Pi OS bookworm), **GCC 14** et **Clang 19** (Debian 13, comme trixie). Kali a été
supprimée le 2026-12-17 (plus rien n'en dépendait).

## Distributions

| Nom WSL | Système | Compilateurs | Emplacement |
|---|---|---|---|
| `Debian12` | Debian 12.15 (bookworm), image officielle (`debuerreotype`, `bookworm/oci/blobs/rootfs.tar.gz`, empreinte vérifiée) importée par `wsl --import` | GCC 12.2, Clang 14.0 | `C:\WSL\Debian12` |
| `Debian` | Debian 13.8 (trixie), Microsoft Store | GCC 14.2, Clang 19.1 | dossier du paquet Store sous `%LOCALAPPDATA%\Packages` |

Sur les deux : `build-essential`, `cmake`, `git`, `clang`, `clang-tidy`, `cppcheck`, `pkg-config`,
`libwxgtk3.2-dev`, `libgl-dev`, `python3`, **Node.js** (`nodejs` de Debian, installé le 2026-12-19 : 18.20 sous
`Debian12`, 20.19 sous `Debian` ; `/usr/bin/node`, utilisable par toute session, essais `hydrobridge_page_js` et
`hydrobridge_page_echo` : 86 essais sous WSL au lieu de 84), et **OpenCPN 5.14.2** par Flatpak (Flathub, `org.opencpn.OpenCPN`,
installé pour tout le système). Utilisateur par défaut : celui de Debian 13 (groupe `sudo`, `/etc/wsl.conf`).

Installer un paquet sans mot de passe : `wsl -d Debian12 -u root -- apt-get install <paquet>`.

## Lancer les essais

Depuis PowerShell, dans le dossier du dépôt :

```powershell
wsl -d Debian12 -- bash tools/essais-wsl.sh gcc          # GCC 12
wsl -d Debian   -- bash tools/essais-wsl.sh gcc          # GCC 14
wsl -d Debian   -- bash tools/essais-wsl.sh clang        # Clang 19
wsl -d Debian   -- bash tools/essais-wsl.sh clang san    # Clang 19 avec ASan et UBSan
wsl -d Debian   -- bash tools/essais-wsl.sh gcc -- -R test_core   # options de ctest après --
```

Deux séries à la fois dans la **même** distribution (GCC et Clang) : donner à chacune son dossier temporaire
(`TMPDIR`), car `bathyview_core` écrit dans `/tmp` sous des noms fixes et les deux séries se gênent.

`tools/essais-wsl.sh` compile HydroBridge et BathyView (sans GDAL, comme la CI) dans `~/ob-deb<12|13>-<gcc|clang>[-san]`.
Il compile dans le système de fichiers Linux, beaucoup plus rapide que `/mnt/d`. Il applique la règle de la CI
(**0 avertissement hors `/_deps/`**, journal `build.log`), puis lance `ctest`. Le code de sortie est non nul en cas
d'avertissement ou d'échec.

## ASan et UBSan

Option CMake `OPENBATHY_SANITIZE` (arrêtée par défaut), pour GCC et Clang seulement. Elle est refusée sous MSVC, qui
n'a pas UBSan. Elle compile tout le code, tiers compris, avec `-fsanitize=address,undefined -fno-omit-frame-pointer`.

`essais-wsl.sh … san` construit en `RelWithDebInfo` et pose ces variables (gardées si elles sont déjà posées) :
- `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` ;
- `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:suppressions=tools/sanitize/ubsan.supp`.

Les erreurs UBSan sont récupérables à la compilation : c'est `halt_on_error=1` qui arrête l'essai. Cela permet de
taire, par `tools/sanitize/ubsan.supp`, ce que signale le code tiers de `deps/`, copié sans modification : lectures non
alignées de LZMA, pointeur nul + 0 de miniz, type de rappel de SQLite. Ces suppressions ne visent jamais notre code.
Sans ces variables (`ctest` lancé à la main), UBSan affiche un message et l'essai continue.

L'essai `bathyview_symbols` n'est pas enregistré dans ce mode : le plugin instrumenté demande à l'hôte les fonctions
d'ASan et d'UBSan. Le plugin ainsi construit ne se charge pas dans un OpenCPN ordinaire : il sert aux essais
seulement.

Pour recenser tous les messages sans arrêter les essais :

```powershell
wsl -d Debian -- bash -c 'mkdir -p ~/san && UBSAN_OPTIONS=halt_on_error=0:log_path=$HOME/san/ub ASAN_OPTIONS=log_path=$HOME/san/asan bash tools/essais-wsl.sh clang san'
```

## OpenCPN dans WSL

```powershell
wsl -d Debian12 -- flatpak run org.opencpn.OpenCPN
```

La fenêtre s'ouvre par WSLg (même version qu'OpenCPN Windows, 5.14.2). OpenCPN Flatpak s'exécute dans le runtime
freedesktop 25.08, avec son propre wxWidgets. Un plugin compilé ici contre le wxWidgets de la distribution n'est donc
pas assuré de s'y charger. Le paquet fait pour lui est celui de la cible `PD_TARGET=flatpak…`
(`plugins/bathyview/CMakeLists.txt`), construit par la tâche « Flatpak » de la CI (`tools/ci/build-flatpak.sh` ; en
local, il faudrait le SDK `org.freedesktop.Sdk` 25.08, non installé). Essayé le 2026-12-28 avec
le paquet x86_64 de la CI (`dev.210`) : importé, chargé, arrêté proprement ; dessin non vérifié (`--no_opengl`).

Pour refaire cet essai sous `Debian` sans toucher aux réglages : `HOME` sur un dossier vide et `--filesystem=<ce dossier>`.
Pièges rencontrés :
- `/tmp/.X11-unix` vide : donner `--filesystem=/mnt/wslg` et `DISPLAY=unix:/mnt/wslg/.X11-unix/X0` dans le bac à sable ;
- essai OpenGL d'OpenCPN sans fin dans ces conditions : `--no_opengl` ;
- `opencpn-cmd import-plugin` laisse un témoin d'échec (`undefined symbol: toUsrDepth_Plugin`, fonction du programme
  graphique seulement) : effacer `config/opencpn/load_stamps/libBathyView_pi`, sinon le plugin est refusé ;
- OpenCPN tué : effacer `config/opencpn/startcheck.dat`, sinon il attend une réponse sur le mode sans échec.

## Place disque

Mesurée le 2026-12-17, WSL arrêté (taille des disques virtuels `ext4.vhdx`) :

| Distribution | Taille | Dont |
|---|---|---|
| `Debian12` | 4,8 Go | OpenCPN Flatpak et runtime 2,2 Go, une compilation Release ~0,2 Go |
| `Debian` | 20,7 Go | compilations Release ~0,2 Go chacune, ASan ~1,3 Go ; le reste hors OpenBathy |

Un disque virtuel WSL grossit mais ne rend jamais la place libérée à l'intérieur. Pour la rendre (PowerShell
administrateur, WSL arrêté) :

```powershell
wsl --shutdown
"select vdisk file=`"<chemin>\ext4.vhdx`"`nattach vdisk readonly`ncompact vdisk`ndetach vdisk" | diskpart
```
