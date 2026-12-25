# SPDX-License-Identifier: GPL-2.0-or-later
# Two games on one PC read the same HD files. The engine opens a file with no sharing, so the second one got an empty page and
# crashed (Torment.exe+47DB5D). This holds the Hive's pages open for reading from outside, as the other game does, and moves the camera.
#   tools\mp\test_shared_file.ps1        with [mp] on: must live     -Off: [mp] off, the engine's own way: must crash (the toggle check)
param([switch]$Off, [int]$Runs = 1)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
$game = 'C:\GOG Games\Planescape Torment - Enhanced Edition'
$log = "$game\pst_forever\logs\pst_forever.log"
$bad = 0
foreach ($i in 1..$Runs) {
  $job = Start-Job -ArgumentList $game, $log -ScriptBlock {
    param($game, $log)
    $t0 = Get-Date
    while (((Get-Date) - $t0).TotalSeconds -lt 120) {
      Start-Sleep -Milliseconds 100
      if ((Test-Path $log) -and (Get-Item $log).LastWriteTime -gt $t0 -and (Select-String -Path $log -Pattern 'autoload: world ready' -Quiet)) { break }
    }
    Start-Sleep 2
    $held = foreach ($f in Get-ChildItem "$game\pst_forever\assets\hires" -Recurse -Filter 'A0400*.PVRZ') { try { [IO.File]::Open($f.FullName, 'Open', 'Read', 'ReadWrite') } catch { } }
    @($held).Count
    Start-Sleep 12
    $held | ForEach-Object { $_.Dispose() }
  }
  & "$root\tools\with_ini.ps1" -Set "mp.enabled=$([int](-not $Off))" -Run {
    & "$root\tools\launch.ps1" -Save 000000126 -Lua "$root\tests\ingame\shared_file.lua" -Env @{ PSTF_TEST_TICK = '1'; PSTF_TBC_NOFIGHT = '1' } -Until 'shared_file: ok|CRASH \(' -Close -Timeout 120 *> $null
  }.GetNewClosure()
  $held = Receive-Job $job -Wait -AutoRemoveJob
  $text = Get-Content $log -Raw
  $moved = $text -match 'shared_file: move'; $ok = $text -match 'lua note: shared_file: ok'; $crash = $text -match 'CRASH \(first chance\) \S+ at (\S+),'
  $where = if ($crash) { $Matches[1] } else { 'none' }
  $pass = $held -gt 0 -and $moved -and $(if ($Off) { $where -eq 'Torment.exe+47DB5D' } else { $ok -and -not $crash })
  if (-not $pass) { $bad++ }
  Write-Host "$(if ($pass) { 'ok  ' } else { 'FAIL' }) run ${i}: $held pages held, camera moved $moved, lived $ok, crash $where"
}
exit [int]($bad -gt 0)
