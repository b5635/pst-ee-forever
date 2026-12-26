# SPDX-License-Identifier: GPL-2.0-or-later
# How long the game takes to close: loads a save, plays a while, answers Yes in the quit box (tests\ingame\quit.lua) and
# measures from there to the end of the process. Exit 1 when a run took longer than -MaxMs.
#   tools\quit_time.ps1 [-Runs 3] [-After 5000] [-Save 000000126] [-MaxMs 1500]
#   tools\with_ini.ps1 -Set 'sound.surround=0' -Run { tools\quit_time.ps1 }      one part off: is it the cause?
param([int]$Runs = 3, [int]$After = 5000, [string]$Save = '000000126', [int]$MaxMs = 1500,
      [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game_lock.ps1')
$gameLock = Enter-Game
$root = Split-Path -Parent $PSScriptRoot
$baldur = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition\Baldur.lua'
$orig = [IO.File]::ReadAllBytes($baldur)   # the engine writes it when it quits, launch.ps1 when it starts
$log = Join-Path $Game 'pst_forever\logs\pst_forever.log'
$tmp = Join-Path $root 'build\tmp'; New-Item -ItemType Directory -Force $tmp | Out-Null
$lua = Join-Path $tmp 'quit_run.lua'
[IO.File]::WriteAllText($lua, "pstfQuitAfter = $After`n" + [IO.File]::ReadAllText((Join-Path $root 'tests\ingame\quit.lua')))
$bad = 0
try {
  if (Get-Process Torment -ErrorAction SilentlyContinue) { Write-Host 'quit_time: the game is running; close it first'; exit 2 }
  for ($i = 1; $i -le $Runs; $i++) {
    & (Join-Path $PSScriptRoot 'launch.ps1') -Save $Save -Lua $lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} 6>$null | Out-Null
    $p = Get-Process Torment -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $p) { Write-Host "quit_time: run ${i}: the game did not load"; $bad++; continue }
    $null = $p.Handle   # else ExitTime is not readable
    $line = $null; $limit = (Get-Date).AddMilliseconds($After + 60000)
    while (-not $line -and (Get-Date) -lt $limit) { Start-Sleep -Milliseconds 20; $line = Select-String -Path $log -Pattern '^(\S+) .*quit: Yes pressed' | Select-Object -First 1 }
    if (-not $line) { Write-Host "quit_time: run ${i}: Yes was never pressed"; Stop-Process -Id $p.Id -Confirm:$false; $bad++; continue }
    if (-not $p.WaitForExit(60000)) { Write-Host "quit_time: run ${i}: still there after a minute"; Stop-Process -Id $p.Id -Confirm:$false; $bad++; continue }
    $from = [datetime]::ParseExact($line.Matches[0].Groups[1].Value, 'HH:mm:ss.fff', $null)
    $ms = [int]($p.ExitTime.TimeOfDay - $from.TimeOfDay).TotalMilliseconds
    Write-Host "quit_time: run ${i}: $ms ms from Yes to closed, exit code $($p.ExitCode)"
    if ($ms -gt $MaxMs) { $bad++ }
  }
} finally { [IO.File]::WriteAllBytes($baldur, $orig); Exit-Game $gameLock }
Write-Host "quit_time: $(if ($bad) { "$bad of $Runs too slow or failed" } else { 'ok' })"
exit ([int]($bad -gt 0))
