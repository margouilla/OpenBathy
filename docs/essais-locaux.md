# Essais locaux sous WSL (Windows)

Avant chaque envoi d'un changement de BathyView ou de HydroBridge (CLAUDE.md), compiler et essayer sous les deux
Debian de WSL et sous Ubuntu 26.04 ; Flatpak si le changement touche au paquet, à CMake ou à l'interface de BathyView (Q81).
Les deux Debian couvrent les compilateurs de la CI Linux : **GCC 12** (Debian 12, comme les tâches
bookworm de la CI et Raspberry Pi OS bookworm), **GCC 14** et **Clang 19** (Debian 13, comme trixie). Kali a été
supprimée le 2026-12-17 (plus rien n'en dépendait).

Depuis le 2026-12-29, deux autres plateformes de la CI se compilent en local, avec **GCC 15** : Ubuntu 26.04 et l'OpenCPN
Flatpak (SDK freedesktop 25.08, dans `Debian`).

## Distributions

| Nom WSL | Système | Compilateurs | Emplacement |
|---|---|---|---|
| `Debian12` | Debian 12.15 (bookworm), image officielle (`debuerreotype`, `bookworm/oci/blobs/rootfs.tar.gz`, empreinte vérifiée) importée par `wsl --import` | GCC 12.2, Clang 14.0 | `C:\WSL\Debian12` |
| `Debian` | Debian 13.8 (trixie), Microsoft Store | GCC 14.2, Clang 19.1 | dossier du paquet Store sous `%LOCALAPPDATA%\Packages` |
| `Ubuntu2604` | Ubuntu 26.04.1, image officielle (`ubuntu-26.04.1-wsl-amd64.wsl`, empreinte vérifiée) importée par `wsl --import`, **sans systemd** | GCC 15.2 | `C:\WSL\Ubuntu2604` |

Sur les deux Debian : `build-essential`, `cmake`, `git`, `clang`, `clang-tidy`, `cppcheck`, `pkg-config`,
`libwxgtk3.2-dev`, `libgl-dev`, `python3`, **Node.js** (`nodejs` de Debian, installé le 2026-12-19 : 18.20 sous
`Debian12`, 20.19 sous `Debian` ; `/usr/bin/node`, utilisable par toute session, essais `hydrobridge_page_js` et
`hydrobridge_page_echo` : 86 essais sous WSL au lieu de 84), et **OpenCPN 5.14.2** par Flatpak (Flathub, `org.opencpn.OpenCPN`,
installé pour tout le système). Utilisateur par défaut : celui de Debian 13 (groupe `sudo`, `/etc/wsl.conf`).

Sur `Ubuntu2604` : les paquets de `tools/ci/build-linux.sh` et `nodejs` (22.22), et **OpenCPN 5.14.2** du PPA
d'OpenCPN (accord Q81 ; `/etc/apt/sources.list.d/opencpn.sources`, clé `5F35EA06…FF7CB0D5` vérifiée ; celui d'Ubuntu, 5.12.4, est
trop ancien pour BathyView). `wsl -d Ubuntu2604 -- opencpn` suffit : ni bus privé, ni `DISPLAY` à donner. Paquet Ubuntu x86_64
compilé en local essayé le 2026-12-29 comme le Flatpak (plus bas) : importé, chargé, dessin OpenGL vérifié, arrêt propre.

**systemd arrêté dans `Ubuntu2604`** : avec le WSL installé ici (2.3.26), l'image d'origine ne démarre pas
(`Wsl/Service/E_UNEXPECTED`, « Init has exited » dans `dmesg`). Cause probable : ce WSL monte les cgroups en v1 (mode hybride), que le systemd de
26.04 n'accepte plus. Dans l'image, `/etc/wsl.conf` a donc été remplacé avant l'import par `[boot] systemd=false` et
`[user] default=…`. `wsl --list --online` y propose « Ubuntu » sans numéro : ne pas s'y fier.

Sur `Debian` en plus : `org.freedesktop.Sdk//25.08`, installé pour tout le système (compilation Flatpak).

Installer un paquet sans mot de passe : `wsl -d Debian12 -u root -- apt-get install <paquet>`.

## Lancer les essais

Depuis PowerShell, dans le dossier du dépôt :

```powershell
wsl -d Debian12 -- bash tools/essais-wsl.sh gcc          # GCC 12
wsl -d Debian   -- bash tools/essais-wsl.sh gcc          # GCC 14
wsl -d Debian   -- bash tools/essais-wsl.sh clang        # Clang 19
wsl -d Debian   -- bash tools/essais-wsl.sh clang san    # Clang 19 avec ASan et UBSan
wsl -d Debian   -- bash tools/essais-wsl.sh gcc -- -R test_core   # options de ctest après --
wsl -d Ubuntu2604 -- bash tools/essais-wsl.sh gcc        # GCC 15
wsl -d Debian   -- bash tools/essais-wsl.sh flatpak      # GCC 15 du SDK Flatpak, BathyView seulement
```

Deux séries à la fois dans la **même** distribution (GCC et Clang) : donner à chacune son dossier temporaire
(`TMPDIR`), car `bathyview_core` écrit dans `/tmp` sous des noms fixes et les deux séries se gênent.

`tools/essais-wsl.sh` compile HydroBridge et BathyView (sans GDAL, comme la CI) dans
`~/ob-<deb12|deb13|ubuntu26.04>-<gcc|clang>[-san]`.
Il compile dans le système de fichiers Linux, beaucoup plus rapide que `/mnt/d`. Il applique la règle de la CI
(**0 avertissement hors `/_deps/`**, journal `build.log`), puis lance `ctest`. Le code de sortie est non nul en cas
d'avertissement ou d'échec.

Sans `san` et sans option de `ctest`, le script fait aussi le paquet de BathyView et le contrôle
(`tools/ci/check_packages.py --only`). Ce paquet va dans `<dossier de compilation>/dist` (`PD_DIST_DIR`), jamais dans `dist/` du
dépôt, et sa version finit par `-local`.

`flatpak` lance `tools/ci/build-flatpak.sh`, le script de la CI : il utilise l'OpenCPN et le SDK installés pour tout le système
sans rien installer (la CI, elle, installe en `--user`), et range tout dans `~/ob-flatpak` (`OB_OUT`).

Plusieurs essais à la fois : `CTEST_PARALLEL_LEVEL`, par exemple
`wsl -d Ubuntu2604 -- env CTEST_PARALLEL_LEVEL=4 bash tools/essais-wsl.sh gcc`.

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
pas assuré de s'y charger. Le paquet fait pour lui est celui de `tools/essais-wsl.sh flatpak`.

**Démarrage très lent sous `Debian`** (pris d'abord pour un essai OpenGL sans fin) : au lancement, wxWidgets interroge le portail
de bureau par D-Bus. Le portail ne répond pas ici, et l'attente dure 25 s pour chaque programme : OpenCPN, puis
`opencpn-glutil`, que l'essai OpenGL lance en bloquant la fenêtre. Remède : un bus de session privé, 2 s au lieu de 53 s.

```powershell
wsl -d Debian -- dbus-run-session -- flatpak run --filesystem=/mnt/wslg --env=DISPLAY=unix:/mnt/wslg/.X11-unix/X0 org.opencpn.OpenCPN
```

Essayé le 2026-12-29 avec le paquet Flatpak x86_64 compilé en local et une petite base fictive : importé, chargé, **dessin
OpenGL vérifié** sur copie d'écran (palette, ombrage, isobathes, sondes, bandeau), arrêt propre. Le rendu est logiciel (`llvmpipe`) :
cet essai ne dit rien des cartes graphiques.

Pour refaire cet essai sans toucher aux réglages : `HOME` sur un dossier vide et `--filesystem=<ce dossier>`.
Pièges rencontrés :
- `/tmp/.X11-unix` vide : d'où `--filesystem=/mnt/wslg` et `DISPLAY` dans la commande ci-dessus ;
- ne pas couper D-Bus : sous Flatpak, OpenCPN s'en sert pour savoir s'il est déjà ouvert, et s'arrête aussitôt sans bus ;
- premier démarrage : assistant, sauf si `opencpn.conf` existe ; puis « Agree » à chaque nouveau dossier. OpenCPN attend ces réponses ;
- `opencpn-cmd import-plugin` laisse un témoin d'échec (`undefined symbol: toUsrDepth_Plugin`, fonction du programme
  graphique seulement) : effacer `config/opencpn/load_stamps/libBathyView_pi`, sinon le plugin est refusé ;
- OpenCPN tué : effacer `config/opencpn/startcheck.dat`, sinon il attend une réponse sur le mode sans échec.

## Place disque

Mesurée le 2026-12-29 (taille des disques virtuels `ext4.vhdx`) :

| Distribution | Taille | Dont |
|---|---|---|
| `Debian12` | 5,8 Go | OpenCPN Flatpak et runtime 2,2 Go, une compilation Release ~0,2 Go |
| `Debian` | 23,0 Go | SDK Flatpak 1,6 Go, compilations Release ~0,2 Go chacune, ASan ~1,3 Go ; le reste surtout hors OpenBathy |
| `Ubuntu2604` | 3,4 Go | système, compilateur, OpenCPN et une compilation Release |

Un disque virtuel WSL grossit mais ne rend jamais la place libérée à l'intérieur. Pour la rendre (PowerShell
administrateur, WSL arrêté) :

```powershell
wsl --shutdown
"select vdisk file=`"<chemin>\ext4.vhdx`"`nattach vdisk readonly`ncompact vdisk`ndetach vdisk" | diskpart
```
