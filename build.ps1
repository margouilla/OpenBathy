# OpenBathy - compilation + essais sous Windows
# Usage : powershell -ExecutionPolicy Bypass -File build.ps1 [-Cible bathyview|hydrobridge] [-Arch x86|x64]
#                                                            [-Clean] [-Gros] [-Paquet] [-Installer]
#   -Cible bathyview   (défaut) : libs + BathyView, 32 bits comme OpenCPN 5.14, dossier build-x86\
#   -Cible bathyview -Arch x64  : libs + BathyView, 64 bits pour OpenCPN 5.15 et suivants (wxWidgets 3.4.0),
#                                 dossier build-bathyview-x64\
#   -Cible hydrobridge          : libs + HydroBridge, 64 bits, dossier build-x64\
#   -Clean     : repart d'un dossier de compilation vide
#   -Gros      : lance en plus les essais « fichier > 4 Gio » (~4,3 Go temporaires par essai ; BathyView :
#                import de XYZ de plus de 2 et 4 Go, ~7 Go temporaires)
#   -Paquet    : BathyView : paquet du gestionnaire de plugins d'OpenCPN dans dist\
#   -Installer : BathyView x86 : copie le plugin dans %LOCALAPPDATA%\opencpn\plugins (OpenCPN fermé) ; refusé en
#                x64 : ce dossier est commun aux OpenCPN 32 et 64 bits, la DLL du 5.14 serait remplacée
#   -Wx        : dossier de wxWidgets (défaut : 3.2.6 en x86 ; build-deps\wxWidgets-3.4.0 en x64)
# Fichier enregistré en UTF-8 avec BOM (accents lus correctement par Windows PowerShell 5).
param([ValidateSet("bathyview", "hydrobridge")][string]$Cible = "bathyview",
      [ValidateSet("", "x86", "x64")][string]$Arch = "",
      [switch]$Clean, [switch]$Gros, [switch]$Paquet, [switch]$Installer,
      [string]$Wx = "")

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8
$root = $PSScriptRoot
$vs   = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1"
$ocpn = "C:\Program Files (x86)\OpenCPN"
$bv   = $Cible -eq "bathyview"
if (-not $Arch) { $Arch = if ($bv) { "x86" } else { "x64" } }
if (-not $bv -and $Arch -ne "x64") { Write-Host "HydroBridge : 64 bits seulement" -ForegroundColor Red; exit 1 }
$bv64 = $bv -and $Arch -eq "x64"
if ($bv64 -and $Installer) {
  Write-Host ("-Installer refusé en x64 : %LOCALAPPDATA%\opencpn\plugins est commun aux OpenCPN 32 et 64 bits. " +
              "Utilisez -Paquet, puis Options > Plugins > Importer dans OpenCPN x64.") -ForegroundColor Red
  exit 1
}
if (-not $Wx) {
  $Wx = if ($bv64) { Join-Path $root "build-deps\wxWidgets-3.4.0" }
        else { "D:\Bathymetry\Projets\OpenCPN_PersonnalDepth\deps\wxWidgets-3.2.6" }
}
$wxLib = Join-Path $Wx $(if ($bv64) { "lib\vc14x_x64_dll" } else { "lib\vc14x_dll" })
if ($bv64 -and -not (Test-Path $wxLib)) {
  Write-Host ("wxWidgets x64 introuvable : $wxLib`nExtraire dans $Wx les archives officielles " +
              "wxWidgets-3.4.0-headers.7z et wxMSW-3.4.0_vc14x_x64_Dev.7z " +
              "(https://github.com/wxWidgets/wxWidgets/releases/tag/v3.4.0)") -ForegroundColor Red
  exit 1
}
$build = Join-Path $root $(if ($bv64) { "build-bathyview-x64" } else { "build-$Arch" })
Set-Location $root

# 1. Environnement Visual Studio
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
  # vswhere.exe (appelé par les scripts de Visual Studio) n'est pas toujours dans le PATH
  $inst = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
  if ((Test-Path "$inst\vswhere.exe") -and ($env:PATH -notlike "*$inst*")) { $env:PATH = "$inst;$env:PATH" }
  & $vs -Arch $(if ($Arch -eq "x86") { "x86" } else { "amd64" }) -HostArch amd64 -SkipAutomaticLocation | Out-Null
}
Set-Location $root

# 2. Configuration (seulement la première fois, ou avec -Clean)
if ($Clean -and (Test-Path $build)) { Remove-Item $build -Recurse -Force }
if (-not (Test-Path "$build\CMakeCache.txt")) {
  Write-Host "== Configuration ($Cible, $Arch) ==" -ForegroundColor Cyan
  if ($bv) {
    cmake -S . -B $build -G "Visual Studio 18 2026" -A $(if ($bv64) { "x64" } else { "Win32" }) -Wno-dev `
      -DOPENBATHY_HYDROBRIDGE=OFF -DOPENBATHY_BATHYVIEW=ON -DPD_WITH_GDAL=OFF `
      "-DwxWidgets_ROOT_DIR=$Wx" "-DwxWidgets_LIB_DIR=$wxLib"
  } else {
    cmake -S . -B $build -G "Visual Studio 18 2026" -A x64 -Wno-dev `
      -DOPENBATHY_HYDROBRIDGE=ON -DOPENBATHY_BATHYVIEW=OFF
  }
  if ($LASTEXITCODE) { Write-Host "ÉCHEC de la configuration" -ForegroundColor Red; exit 1 }
}

# 3. Compilation (sortie complète dans build.log) ; objectif : 0 avertissement dans notre code
Write-Host "== Compilation ==" -ForegroundColor Cyan
cmake --build $build --config Release *> build.log
$code = $LASTEXITCODE
$errs = Select-String -Path build.log -Pattern ": error|fatal error| error LNK" |
        ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique
$warn = Select-String -Path build.log -Pattern ": warning [A-Z]+\d+" |
        ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique
Write-Host ("Erreurs : {0} ; avertissements : {1}" -f @($errs).Count, @($warn).Count)
$warn | ForEach-Object { Write-Host $_ -ForegroundColor Yellow }
if ($errs -or $code) {
  $errs | Select-Object -First 20 | ForEach-Object { Write-Host $_ -ForegroundColor Red }
  Write-Host "ÉCHEC de la compilation - détails dans build.log" -ForegroundColor Red
  exit 1
}
Write-Host "Compilation OK" -ForegroundColor Green

# 4. msvcp140.dll d'OpenCPN à côté des essais (conditions d'un plugin chargé par OpenCPN, D10) : x86 seulement.
#    OpenCPN x64 n'en livre pas : lui et ses plugins prennent celle du système, comme les essais x64
$bin = Join-Path $build "bin\Release"
if ($bv -and -not $bv64) {
  if (Test-Path "$ocpn\msvcp140.dll") {
    Copy-Item "$ocpn\msvcp140.dll" $bin -Force
    if (Test-Path "$ocpn\vcruntime140.dll") { Copy-Item "$ocpn\vcruntime140.dll" $bin -Force }
    $v = (Get-Item "$ocpn\msvcp140.dll").VersionInfo.FileVersion
    Write-Host "msvcp140.dll d'OpenCPN ($v) copiée à côté des essais"
  } else {
    Write-Host "msvcp140.dll d'OpenCPN introuvable dans $ocpn : essais avec celle du système" -ForegroundColor Yellow
  }
}

# 5. Essais
Write-Host "== Essais ==" -ForegroundColor Cyan
ctest --test-dir $build -C Release --output-on-failure
if ($LASTEXITCODE) { Write-Host "ÉCHEC des essais" -ForegroundColor Red; exit 1 }
if ($Gros) {
  Write-Host "== Essais fichier > 4 Gio ==" -ForegroundColor Cyan
  & (Join-Path $bin "test_util.exe") --gros --dir (Join-Path $build "tmp_gros_util")
  if ($LASTEXITCODE) { Write-Host "ÉCHEC de l'essai fichier > 4 Gio (util)" -ForegroundColor Red; exit 1 }
  if (-not $bv) {
    & (Join-Path $bin "test_io.exe") --gros --dir (Join-Path $build "tmp_gros_io")
    if ($LASTEXITCODE) { Write-Host "ÉCHEC de l'essai fichier > 4 Gio (HydroBridge)" -ForegroundColor Red; exit 1 }
  } else {
    # T17 : import de XYZ simulés de plus de 2 et 4 Go (~7 Go temporaires, ~10 min), mémoire de pointe affichée
    & (Join-Path $bin "test_core.exe") --gros (Join-Path $build "tmp_gros_t17")
    if ($LASTEXITCODE) { Write-Host "ÉCHEC de l'essai d'import > 2 Go (BathyView)" -ForegroundColor Red; exit 1 }
  }
}
Write-Host "Tous les essais réussis" -ForegroundColor Green
if (-not $bv) { exit 0 }

# 6. BathyView : paquet pour Options > Plugins > Importer
$dll = Get-ChildItem $bin -Filter "*_pi.dll" | Select-Object -First 1
if ($Paquet) {
  Write-Host "== Paquet ==" -ForegroundColor Cyan
  cmake --build $build --config Release --target pd-package
  if ($LASTEXITCODE) { Write-Host "ÉCHEC du paquet" -ForegroundColor Red; exit 1 }
  Get-ChildItem dist
}

# 7. BathyView : installation dans le dossier plugins de l'utilisateur
if (-not $Installer) { exit 0 }
if (-not $dll) { Write-Host "Plugin introuvable dans $bin (wxWidgets absent ?)" -ForegroundColor Red; exit 1 }
if (Get-Process opencpn -ErrorAction SilentlyContinue) {
  Write-Host "OpenCPN est ouvert : fermez-le puis relancez ce script pour installer." -ForegroundColor Yellow
  exit 0
}
$name = [IO.Path]::GetFileNameWithoutExtension($dll.Name)
$dest = Join-Path $env:LOCALAPPDATA "opencpn\plugins"
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item $dll.FullName $dest -Force
$langDst = Join-Path $dest "$name\data\lang"
New-Item -ItemType Directory -Force $langDst | Out-Null
Copy-Item plugins\bathyview\data\lang\*.po $langDst -Force
# Références verticales (BathyElli v2.1 ZH + RAF20 + RAC23), hors dépôt
$refSrc = "D:\Bathymetry\Projets\OpenCPN_PersonnalDepth\ReferenceElevation"
$refDst = Join-Path $dest "$name\references"
if (Test-Path $refSrc) {
  New-Item -ItemType Directory -Force $refDst | Out-Null
  Get-ChildItem $refSrc -Recurse -Include *ZH*.glhi, RAF20*.tac, RAC*.mnt | Copy-Item -Destination $refDst -Force
  Write-Host "Références verticales copiées dans $refDst" -ForegroundColor Green
}
Write-Host "Installé dans $dest - vous pouvez lancer OpenCPN." -ForegroundColor Green
