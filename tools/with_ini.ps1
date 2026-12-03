# SPDX-License-Identifier: GPL-2.0-or-later
# Runs a command with the deployed pst_forever.ini changed, then puts it back (coverage plan G21).
#   tools\with_ini.ps1 -AllOff -Run { tools\scenario.ps1 -Id S175 }     every 0/1 feature switch 0 ([dev] kept)
#   tools\with_ini.ps1 -Set 'tbc.instant_free=0','smooth.interpolation=1' -Run { ... }
# A 0/1 key is a switch unless ini_doc.cpp kNotBool names it (lighting.debug, smooth.frame_rate, ...).
param([switch]$AllOff, [string[]]$Set = @(), [Parameter(Mandatory)][scriptblock]$Run,
      [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game_lock.ps1')
$gameLock = Enter-Game   # one game, several sessions: wait for the other test
try {
if (Get-Process Torment -ErrorAction SilentlyContinue) { Write-Host 'with_ini: the game is running; close it first'; exit 2 }
$ini = Join-Path $Game 'pst_forever\pst_forever.ini'
$orig = [IO.File]::ReadAllText($ini)
$notBool = @('lighting.debug', 'smooth.frame_rate', 'locks.retry_hours', 'tbc.save_sound_ms')
$want = @{}
foreach ($s in $Set) { if ($s -match '^([^.]+)\.([^=]+)=(.*)$') { $want["$($Matches[1]).$($Matches[2])"] = $Matches[3] } }
$sec = ''
$n = 0
$out = foreach ($line in ($orig -split "`r?`n")) {
  if ($line -match '^\[(.+)\]') { $sec = $Matches[1]; $line; continue }
  if ($line -match '^([A-Za-z0-9_]+)=(.*)$') {
    $id = "$sec.$($Matches[1])"
    if ($want.ContainsKey($id)) { $n++; "$($Matches[1])=$($want[$id])"; continue }
    if ($AllOff -and $sec -ne 'dev' -and $Matches[2] -eq '1' -and $notBool -notcontains $id) { $n++; "$($Matches[1])=0"; continue }
  }
  $line
}
[IO.File]::WriteAllText($ini, ($out -join "`r`n"), (New-Object Text.UTF8Encoding $false))
Write-Host "with_ini: $n keys changed"
$rc = 1
try { & $Run; $rc = $LASTEXITCODE }
finally { [IO.File]::WriteAllText($ini, $orig, (New-Object Text.UTF8Encoding $false)); Write-Host 'with_ini: pst_forever.ini restored' }
exit $rc
} finally { Exit-Game $gameLock }
