# SPDX-License-Identifier: GPL-2.0-or-later
# The HD page threads must not call the game's inflater before the game's C runtime heap is up: starts the game N times
# with a slow DLL start (PSTF_START_SLOW_MS) and counts the faults.   tools\mp\test_start.ps1 [-N 3]
param([int]$N = 3)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game; $bad = 0
$env:PSTF_START_SLOW_MS = '300'
try {
  for ($i = 1; $i -le $N; $i++) {
    $why = 'start menu up'
    try { Start-Mp -Only host } catch { $why = "$_"; $bad++ } finally { Stop-Mp }
    $c = [regex]::Matches([IO.File]::ReadAllText((Join-Path $MpOut 'host.log')), 'CRASH [(]').Count
    Write-Host "start ${i}: $c faults, $why"
  }
} finally { Remove-Item Env:PSTF_START_SLOW_MS; Exit-Game $lock }
Write-Host "start: $(if ($bad) { "TEST FAIL $bad of $N" } else { 'ok' })"
exit [int]($bad -gt 0)
