# SPDX-License-Identifier: GPL-2.0-or-later
# Runs one scenario of docs/SCENARIO_TEST_PLAN.md: tests\ingame\scenarios\lib.lua + the scenario file, in its save,
# then scans the run's log lines for trouble (script state lost, faults, crashes) and prints a verdict line.
# A scenario file starts with a header line:   -- scenario: save=000700162 env=PSTF_TBC_AUTOPARTY=1 timeout=300
#   tools\scenario.ps1 -Id S23            (file tests\ingame\scenarios\S23_*.lua)
#   tools\scenario.ps1 -Id S00 -Save 000700083   (lists every creature of that save's area: ids, names, EA, hp)
#   tools\scenario.ps1 -Id S23 -Shots     (also PSTF_SHOT_DIR = logs\scen_S23, a half-size shot every 3 s)
# Exit 0 = ran to "ok", 1 = ISSUE lines (read them), 2 = TEST FAIL / no result. Saves: tools\install_walk_saves.ps1.
# Each run's logs are kept as build\scen\<Id>.log and build\scen\<Id>.combat.log.
param(
  [Parameter(Mandatory = $true)][string]$Id,
  [switch]$Shots,
  [string]$Save = '',          # override the header's save (S00 = list the actors of any save)
  [hashtable]$Env = @{},       # extra game environment (on top of the header's env=)
  [string]$Only = '',          # cast suites (header list=): just these resrefs, comma list (pstfCastOnly)
  [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$file = Get-ChildItem (Join-Path $root 'tests\ingame\scenarios') -Filter "$($Id)_*.lua" | Select-Object -First 1
if (-not $file) { Write-Host "scenario: no tests\ingame\scenarios\$($Id)_*.lua"; exit 2 }
$head = (Get-Content $file.FullName -TotalCount 1)
if ($head -notmatch '^-- scenario:') { Write-Host "scenario: $($file.Name) has no '-- scenario:' header"; exit 2 }
$opt = @{ save = ''; timeout = '300'; env = ''; list = '' }
foreach ($kv in ($head -replace '^-- scenario:\s*', '') -split '\s+') {
  if ($kv -match '^(\w+)=(.*)$') { $opt[$Matches[1]] = $Matches[2] }
}
if ($Save) { $opt.save = $Save }
$envs = @{ PSTF_TEST_TICK = '1' }
foreach ($e in ($opt.env -split ',')) { if ($e -match '^(\w+)=(.*)$') { $envs[$Matches[1]] = $Matches[2] } }
foreach ($k in $Env.Keys) { $envs[$k] = $Env[$k] }
if ($Shots) {
  $dir = Join-Path $Game "pst_forever\logs\scen_$Id"
  New-Item -ItemType Directory -Force $dir | Out-Null
  $envs.PSTF_SHOT_DIR = $dir; $envs.PSTF_SHOT_EVERY_MS = '3000'
}
$out = Join-Path $root "build\scen"
New-Item -ItemType Directory -Force $out | Out-Null
$lua = Join-Path $out "$Id.lua"
$list = ''
# header list=spells|items|weapons: the cast suites' tables (tools\cast_list.py), put in front of the scenario
if ($opt.list) { $list = (python -I (Join-Path $PSScriptRoot 'cast_list.py') $opt.list) -join "`n" }
if ($Only) { $list += "`npstfCastOnly = '$Only'" }
$text = "S = {id = '$Id'}`n" + $list + "`n" + (Get-Content -Raw (Join-Path $root 'tests\ingame\scenarios\lib.lua')) + "`n" + (Get-Content -Raw $file.FullName)
Set-Content -Path $lua -Value $text -Encoding utf8
$log = Join-Path $Game 'pst_forever\logs\pst_forever.log'
$res = & (Join-Path $PSScriptRoot 'launch.ps1') -Save $opt.save -Lua $lua -Env $envs -Until "scenario $($Id): (ok|ISSUE summary)|TEST FAIL" -Close -Timeout ([int]$opt.timeout) *>&1
$res | Where-Object { $_ -match "scenario $Id|TEST FAIL|launch:" } | ForEach-Object { Write-Host $_ }
# Trouble the engine side logged during the run (the log is rewritten per launch)
$trouble = Select-String -Path $log -Pattern 'script state lost|faulted|CRASH [(]|test tick error|lua error' -ErrorAction SilentlyContinue |
  Select-Object -First 25
if ($envs.PSTF_FAULT) {
  # S179: the injected fault's "faulted" line is the outcome under test: it must be there, and it is no trouble
  $hit = $trouble | Where-Object { $_.Line -match 'faulted' }
  $trouble = @($trouble | Where-Object { $_.Line -notmatch 'faulted' })
  if ($hit) { Write-Host "  fault: $($hit[0].Line.Trim())" } else { Write-Host "  fault: no handler reported 'faulted' (PSTF_FAULT=$($envs.PSTF_FAULT))"; $trouble += 'no fault' }
  if ($trouble.Count -eq 0) { $trouble = $null }
}
foreach ($t in $trouble) { Write-Host "  log: $($t.Line.Trim())" }
# Keep this run's logs (the next launch rewrites them): build\scen\<Id>.log and <Id>.combat.log
foreach ($pair in @(@($log, "$Id.log"), @((Join-Path $Game 'pst_forever\logs\combat.log'), "$Id.combat.log"))) {
  for ($try = 0; $try -lt 20; $try++) {  # the closing game may still hold the file
    try { Copy-Item $pair[0] (Join-Path $out $pair[1]) -ErrorAction Stop; break } catch { Start-Sleep -Milliseconds 250 }
  }
}
$all = $res -join "`n"
if ($all -match 'TEST FAIL' -or $all -notmatch "scenario $($Id): (ok|ISSUE summary)") { Write-Host "scenario ${Id}: FAIL"; exit 2 }
if ($all -match "scenario $($Id): ISSUE" -or $trouble) { Write-Host "scenario ${Id}: ISSUES (see above, combat.log)"; exit 1 }
Write-Host "scenario ${Id}: ok"; exit 0
