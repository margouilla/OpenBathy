# OpenBathy - outil d'essai : rejoue un journal NMEA 0183 en UDP, à la vitesse d'origine
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Usage : déposer le journal sur replay-nmea.cmd, ou
#   powershell -ExecutionPolicy Bypass -File replay-nmea.ps1 journal.txt [-Address 127.0.0.1] [-Port 10110]
# Journaux lus : phrases brutes, une par ligne, ou précédées d'autre chose (heure, CSV du plugin VDR d'OpenCPN).
# Rythme : heures des phrases GNSS du journal ; les phrases reçues entre deux heures sont réparties dans l'intervalle.
# Pas de réglage de vitesse : HydroBridge compare l'heure GNSS à l'horloge du PC, un rejeu accéléré la fausserait.
# Messages en anglais (testeurs) et en ASCII ; Windows PowerShell 5.1 ou plus récent, rien à installer.
param([Parameter(Position = 0)][string]$File, [string]$Address = "127.0.0.1", [int]$Port = 10110,
      [double]$MaxGap = 60)
$ErrorActionPreference = "Stop"
$inv = [Globalization.CultureInfo]::InvariantCulture

if (-not $File) { Write-Host "Drop an NMEA 0183 log file onto replay-nmea.cmd."; exit 2 }
if (-not (Test-Path -LiteralPath $File -PathType Leaf)) { Write-Host "File not found: $File"; exit 2 }
$File = (Resolve-Path -LiteralPath $File).ProviderPath

$rx = New-Object Text.RegularExpressions.Regex('[$!][A-Z][A-Z0-9]{3,}[0-9A-Z]*,[^*"$!\r\n]*(\*[0-9A-Fa-f]{2})?', 'Compiled')

function Open-Log {
  $fs = New-Object IO.FileStream($File, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
  New-Object IO.StreamReader($fs, [Text.Encoding]::GetEncoding(28591))
}
# Heure de la phrase en secondes du jour, -1 si elle n'en porte pas
function Get-NmeaTime([string]$s, [string]$type) {
  $i = switch ($type) { 'RMC' { 1 } 'GGA' { 1 } 'ZDA' { 1 } 'GLL' { 5 } default { return -1.0 } }
  $f = $s.Split(',')
  if ($f.Length -le $i -or $f[$i] -notmatch '^\d{6}(\.\d*)?') { return -1.0 }
  $t = $f[$i]
  $sec = 0.0
  if (-not [double]::TryParse($t.Substring(4).Split('*')[0], [Globalization.NumberStyles]::Float, $inv, [ref]$sec)) { return -1.0 }
  [int]$t.Substring(0, 2) * 3600 + [int]$t.Substring(2, 2) * 60 + $sec
}

# Premier passage sur le début du journal : phrase qui donne l'heure, phrases de profondeur
$seen = @{}; $n = 0
$r = Open-Log
try {
  while ($n -lt 5000 -and $null -ne ($line = $r.ReadLine())) {
    $m = $rx.Match($line)
    if (-not $m.Success) { continue }
    $n++
    $id = $m.Value.Substring(1).Split(',')[0]
    if (-not $seen.ContainsKey($id)) { $seen[$id] = $false }
    if ($id.Length -eq 5 -and -not $seen[$id]) { $seen[$id] = (Get-NmeaTime $m.Value $id.Substring(2)) -ge 0 }
  }
} finally { $r.Dispose() }
if ($n -eq 0) { Write-Host "No NMEA 0183 sentence in this file."; exit 1 }
$clock = $null
foreach ($t in 'RMC', 'GGA', 'GLL', 'ZDA') {
  $clock = $seen.Keys | Where-Object { $_.Length -eq 5 -and $_.Substring(2) -eq $t -and $seen[$_] } | Sort-Object | Select-Object -First 1
  if ($clock) { break }
}
if (-not $clock) { Write-Host "No GPS time in this log (RMC, GGA, GLL or ZDA): it cannot be replayed."; exit 1 }
$depth = @($seen.Keys | Where-Object { $_ -match '^[A-Z]{2}(DPT|DBT)$' } | Sort-Object)

Write-Host "Log:       $([IO.Path]::GetFileName($File))"
Write-Host "Sending:   UDP ${Address}:$Port, at normal speed (time taken from $clock)"
Write-Host "Sentences: $(($seen.Keys | Sort-Object) -join ' ')"
if ($depth.Count) {
  $keys = @($depth | ForEach-Object { 'nmea/' + $_.Substring(0, 2) } | Select-Object -Unique)
  Write-Host "Sounder:   $($depth -join ' ') (in HydroBridge, under Sounders: $($keys -join ' or '))"
} else { Write-Host "WARNING:   no depth sentence (DPT or DBT) at the beginning of this log." }
Write-Host "Ctrl+C stops."; Write-Host ""

$udp = New-Object Net.Sockets.UdpClient
# sans programme à l'écoute, Windows signale une erreur (ICMP) à l'envoi suivant : ignorée (SIO_UDP_CONNRESET)
try { [void]$udp.Client.IOControl(-1744830452, [byte[]](0, 0, 0, 0), $null) } catch { }
$ip = [Net.Dns]::GetHostAddresses($Address) | Where-Object { $_.AddressFamily -eq 'InterNetwork' } | Select-Object -First 1
if (-not $ip) { Write-Host "Unknown address: $Address"; exit 2 }
$to = New-Object Net.IPEndPoint($ip, $Port)
$script:sent = 0; $script:due = 0.0; $script:shown = -10.0
$watch = [Diagnostics.Stopwatch]::StartNew()

function Wait-Until([double]$t) {
  while (($d = $t - $watch.Elapsed.TotalSeconds) -gt 0.002) { Start-Sleep -Milliseconds ([int][Math]::Min(500, [Math]::Max(1, $d * 1000))) }
}
# Envoie les phrases d'une époque, réparties sur sa durée
function Send-Block($lines, [double]$dur) {
  $c = $lines.Count
  $span = [Math]::Min($dur, 1.0) * 0.8
  for ($k = 0; $k -lt $c; $k++) {
    Wait-Until ($script:due + $span * $k / $c)
    $b = [Text.Encoding]::ASCII.GetBytes($lines[$k] + "`r`n")
    [void]$udp.Send($b, $b.Length, $to)
    $script:sent++
  }
  $script:due += $dur
}
function Show-Progress([double]$tod, [bool]$force) {
  $e = $watch.Elapsed.TotalSeconds
  if (-not $force -and $e - $script:shown -lt 5) { return }
  $script:shown = $e
  $x = [TimeSpan]::FromSeconds([Math]::Floor($tod))
  Write-Host ("{0:hh\:mm\:ss}  log time {1:hh\:mm\:ss} UTC, {2} sentences sent" -f $watch.Elapsed, $x, $script:sent)
}

$block = New-Object Collections.Generic.List[string]
$last = -1.0
$r = Open-Log
try {
  while ($null -ne ($line = $r.ReadLine())) {
    $m = $rx.Match($line)
    if (-not $m.Success) { continue }
    $s = $m.Value
    if ($s.Length -gt 6 -and $s.Substring(1, 5) -ceq $clock) {
      $t = Get-NmeaTime $s $clock.Substring(2)
      if ($t -ge 0) {
        if ($last -ge 0) {
          $dt = $t - $last
          if ($dt -lt -43200) { $dt += 86400 }  # minuit
          if ($dt -lt 0) { Write-Host "Time goes back in the log: continuing."; $dt = 0 }
          if ($dt -gt $MaxGap) {
            Write-Host ("Gap of {0:0} s in the log, shortened to 5 s. For a clean result, replay each part separately." -f $dt)
            $dt = 5
          }
          Send-Block $block $dt
          $block.Clear()
          Show-Progress $t $false
        }
        $last = $t
      }
    }
    if ($last -ge 0) { $block.Add($s) }  # avant la première heure : rien à dater
  }
  if ($block.Count) { Send-Block $block 1.0 }
  Show-Progress $last $true
  Write-Host "Finished: $script:sent sentences sent."
} finally { $r.Dispose(); $udp.Close() }
