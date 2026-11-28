# Essai MCAP (HydroBridge, C1) sous Windows 32 bits, chaîne d'OpenCPN
# Usage : powershell -ExecutionPolicy Bypass -File essai.ps1
#   compile en 32 bits (MSVC x86, Visual Studio 2026), puis lance l'essai avec la
#   msvcp140.dll d'OpenCPN 5.14 posée à côté de l'exécutable (conditions d'un plugin).
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$vs   = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1"
$ocpn = "C:\Program Files (x86)\OpenCPN"
Set-Location $root

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
  & $vs -Arch x86 -HostArch amd64 -SkipAutomaticLocation | Out-Null
}
Set-Location $root

if (-not (Test-Path build\CMakeCache.txt)) {
  cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -Wno-dev
  if ($LASTEXITCODE) { Write-Host "ECHEC de la configuration" -ForegroundColor Red; exit 1 }
}
cmake --build build --config Release *> build.log
$errs = Select-String -Path build.log -Pattern ": error|fatal error| error LNK" | Select-Object -First 20
if ($errs -or $LASTEXITCODE) { $errs; Write-Host "ECHEC de la compilation (voir build.log)" -ForegroundColor Red; exit 1 }
$warn = (Select-String -Path build.log -Pattern ": warning" | Measure-Object).Count
Write-Host "Compilation : OK ($warn avertissements)" -ForegroundColor Green

$exe = Join-Path $root "build\Release\hb_mcap_essai.exe"
$out = Join-Path $root "resultats"
New-Item -ItemType Directory -Force $out | Out-Null
if (Test-Path "$ocpn\msvcp140.dll") {
  Copy-Item "$ocpn\msvcp140.dll" (Split-Path $exe) -Force
  Write-Host "msvcp140.dll d'OpenCPN copiée à côté de l'essai"
} else { Write-Host "msvcp140.dll d'OpenCPN introuvable dans $ocpn : essai avec celle du système" -ForegroundColor Yellow }

$res = @()
& $exe write "$out\ok.hbr.mcap" 600;            $res += "ecriture : code $LASTEXITCODE"
& $exe read  "$out\ok.hbr.mcap" | Tee-Object -Variable r1 | Out-Host; $res += "relecture : $($r1[-1])"
& $exe write "$out\tronque.hbr.mcap" 600 x;     $res += "arret brutal : code $LASTEXITCODE"
$f = [System.IO.File]::Open("$out\tronque.hbr.mcap", 'Open'); $f.SetLength($f.Length - 37); $f.Close()
& $exe read  "$out\tronque.hbr.mcap" | Tee-Object -Variable r2 | Out-Host; $res += "relecture du fichier tronque : $($r2[-1])"
# chemin avec accents et espace (dossiers « Documents\Données » des utilisateurs)
$acc = Join-Path $out "Données été"
New-Item -ItemType Directory -Force $acc | Out-Null
& $exe write "$acc\accents.hbr.mcap" 60;    $res += "ecriture, chemin accentue : code $LASTEXITCODE"
& $exe read  "$acc\accents.hbr.mcap" | Tee-Object -Variable r3 | Out-Host; $res += "relecture, chemin accentue : $($r3[-1])"
$res | Set-Content "$out\resultat.txt" -Encoding UTF8
Write-Host ""
$res
Write-Host "Attendu : 6063 messages (fichier complet), 6062 (tronque), 1 phrase a somme fausse conservee ; 609 messages (chemin accentue, 60 s)." -ForegroundColor Cyan
