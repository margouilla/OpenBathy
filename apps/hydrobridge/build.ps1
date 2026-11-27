# HydroBridge_pi - compilation + essais sous Windows 32 bits (chaîne d'OpenCPN)
# Usage : powershell -ExecutionPolicy Bypass -File build.ps1   [-Clean] [-Gros]
#   -Clean : repart d'un dossier build\ vide
#   -Gros  : lance en plus l'essai « fichier > 4 Gio » (positions 64 bits ; ~4,3 Go
#            d'espace temporaire dans build\, une à quelques minutes)
# Fichier enregistré en UTF-8 avec BOM (accents lus correctement par Windows PowerShell 5).
param([switch]$Clean, [switch]$Gros)

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8
$root = $PSScriptRoot
$vs   = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1"
$ocpn = "C:\Program Files (x86)\OpenCPN"
Set-Location $root

# 1. Environnement Visual Studio (32 bits, comme OpenCPN)
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
  # vswhere.exe (appelé par les scripts de Visual Studio) n'est pas toujours dans le PATH
  $inst = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
  if ((Test-Path "$inst\vswhere.exe") -and ($env:PATH -notlike "*$inst*")) { $env:PATH = "$inst;$env:PATH" }
  & $vs -Arch x86 -HostArch amd64 -SkipAutomaticLocation | Out-Null
}
Set-Location $root

# 2. Sous-module bathycore (code partagé, épinglé sur une étiquette), puis configuration
#    (seulement la première fois, ou avec -Clean)
if (-not (Test-Path extern\bathycore\CMakeLists.txt)) {
  git submodule update --init
  if ($LASTEXITCODE) { Write-Host "ÉCHEC de la récupération du sous-module extern\bathycore" -ForegroundColor Red; exit 1 }
}
if ($Clean -and (Test-Path build)) { Remove-Item build -Recurse -Force }
if (-not (Test-Path build\CMakeCache.txt)) {
  Write-Host "== Configuration ==" -ForegroundColor Cyan
  cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -Wno-dev
  if ($LASTEXITCODE) { Write-Host "ÉCHEC de la configuration" -ForegroundColor Red; exit 1 }
}

# 3. Compilation (sortie complète dans build.log)
Write-Host "== Compilation ==" -ForegroundColor Cyan
cmake --build build --config Release *> build.log
$code = $LASTEXITCODE
$errs = Select-String -Path build.log -Pattern ": error|fatal error| error LNK" |
        ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique
# MSBuild répète chaque avertissement dans son résumé : on compte les lignes distinctes
$warn = Select-String -Path build.log -Pattern ": warning [A-Z]+\d+" |
        ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique
$mcap  = @($warn | Where-Object { $_ -match "mcap-cpp-2\.2\.0" -and $_ -match "warning C4244" })
$other = @($warn | Where-Object { -not ($_ -match "mcap-cpp-2\.2\.0" -and $_ -match "warning C4244") })
Write-Host ("Erreurs : {0} ; avertissements : {1} (dont {2} C4244 de MCAP, acceptés ; {3} autres)" -f `
  @($errs).Count, @($warn).Count, $mcap.Count, $other.Count)
$other | ForEach-Object { Write-Host $_ -ForegroundColor Yellow }
if ($errs -or $code) {
  $errs | Select-Object -First 20 | ForEach-Object { Write-Host $_ -ForegroundColor Red }
  Write-Host "ÉCHEC de la compilation - détails dans build.log" -ForegroundColor Red
  exit 1
}
Write-Host "Compilation OK" -ForegroundColor Green

# 4. msvcp140.dll d'OpenCPN à côté des essais (conditions d'un plugin chargé par OpenCPN)
$bin = Join-Path $root "build\Release"
if (Test-Path "$ocpn\msvcp140.dll") {
  Copy-Item "$ocpn\msvcp140.dll" $bin -Force
  if (Test-Path "$ocpn\vcruntime140.dll") { Copy-Item "$ocpn\vcruntime140.dll" $bin -Force }
  $v = (Get-Item "$ocpn\msvcp140.dll").VersionInfo.FileVersion
  Write-Host "msvcp140.dll d'OpenCPN ($v) copiée à côté des essais"
} else {
  Write-Host "msvcp140.dll d'OpenCPN introuvable dans $ocpn : essais avec celle du système" -ForegroundColor Yellow
}

# 5. Essais
Write-Host "== Essais ==" -ForegroundColor Cyan
ctest --test-dir build -C Release --output-on-failure
if ($LASTEXITCODE) { Write-Host "ÉCHEC des essais" -ForegroundColor Red; exit 1 }

if ($Gros) {
  Write-Host "== Essai fichier > 4 Gio ==" -ForegroundColor Cyan
  & (Join-Path $bin "test_io.exe") --gros --dir (Join-Path $root "build\tmp_gros")
  if ($LASTEXITCODE) { Write-Host "ÉCHEC de l'essai fichier > 4 Gio" -ForegroundColor Red; exit 1 }
}
Write-Host "Tous les essais réussis" -ForegroundColor Green
