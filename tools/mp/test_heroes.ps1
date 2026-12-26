# SPDX-License-Identifier: GPL-2.0-or-later
# The Diablo heroes in the game, one start per hero and test: hero (creation screen, sheet, sets by weapon), hero_class
# (a thief, a mage and a priest: items, a memorised cast, Level Up), hero_play
# (walk, five swings, cast), hires_heroes (HD sprite, sheet, paperdoll; only when named: -Tests hires_heroes), hero_idle (the long standing fidgets; only when named), hero_fight (hit, death, cries), hero_blood (a blow draws blood, no sparks; only when named), hero_faces (the bar face in each state: pictures face_<state>_<n>.bmp), hero_customize (level 3's experience, Customize on the record screen). Needs a deploy with their art. Pictures in build\mp\heroes\<hero>_<test>.
#   tools\mp\test_heroes.ps1 [-Only warlock,druid] [-Tests hero,hero_play] [-Every 700]
param([string[]]$Only = @('amazon', 'assassin', 'barbarian', 'druid', 'necromancer', 'paladin', 'sorceress', 'warlock'),
      [string[]]$Tests = @('hero', 'hero_class', 'hero_play', 'hero_fight', 'hero_faces', 'hero_customize'), [int]$Every = 700)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
Set-Location $root
if (Get-Process Torment -ErrorAction SilentlyContinue) { throw 'a game is running; close it first' }
$log = 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs\pst_forever.log'
$bad = 0
foreach ($hero in $Only) { foreach ($test in $Tests) {
  $dir = Join-Path $root "build\mp\heroes\${hero}_$test"
  if (Test-Path $dir) { Remove-Item "$dir\*.bmp" -Confirm:$false }
  New-Item -ItemType Directory -Force $dir | Out-Null
  $lua = Join-Path $dir "$test.lua"
  [IO.File]::WriteAllText($lua, "pstfHero = '$hero'`npstfShots = '$($dir -replace '\\', '/')'`n" + [IO.File]::ReadAllText((Join-Path $root "tests\ingame\$test.lua")))
  # each start in a PowerShell of its own (test_chargen_save.ps1)
  $cmd = "Set-Location '$root'; .\tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=1','party.size=9','dev.starting_gear=1' -Run { .\tools\launch.ps1 -Save 000000126 -Lua '$lua' " +
    "-Env @{ PSTF_DLG_TEST = '1'; PSTF_TBC_NOFIGHT = '1'; PSTF_FEEDBACK_LOG = '1'; PSTF_FILE_LOG = '1'; PSTF_CMD_DIR = '$dir'; PSTF_SHOT_DIR = '$dir'; PSTF_SHOT_EVERY_MS = '$Every' } -Until '${test}: ok|TEST FAIL|CRASH \(' -Close -Timeout 110 }"
  for ($w = 0; $w -lt 30 -and (Get-Process Torment -ErrorAction SilentlyContinue); ++$w) { Start-Sleep 1 }   # the last one is still closing
  $out = powershell -NoProfile -ExecutionPolicy Bypass -Command $cmd
  $got = @(Select-String -Path $log -Pattern "${test}: ok|TEST FAIL|CRASH \(" | ForEach-Object Line)
  if (($got -match "${test}: ok") -and -not ($got -match 'TEST FAIL|CRASH')) { "${hero} ${test}: ok" }
  else { $bad++; "${hero} ${test}: FAIL $got"; if (-not $got) { $out | Select-Object -Last 5 } }
} }
"test_heroes: $(if ($bad) { "FAIL, $bad run(s)" } else { 'ok' })"
exit [int]($bad -gt 0)
