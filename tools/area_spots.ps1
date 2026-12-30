# SPDX-License-Identifier: GPL-2.0-or-later
# Duration audit: every player spell aimed at a spot, cast by a real click on the ground in a turn-based fight
# (tests\ingame\area_point_cast.lua), one start of the game each, about 40 s.
#   tools\area_spots.ps1 [-Only SPWI402,SPWI701]
# One line per spell (ok or the failure) here and in build\duration\area_spots.tsv; the logs are kept beside it.
param([string[]]$Only = @(), [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition')
$root = Split-Path -Parent $PSScriptRoot
$spells = @(
  @('SPWI108', 'Pacify', 'quiet = true'), @('SPWI117', 'Seeking Flames', "caster = 'Ignus'"), @('SPWI118', 'Scripture of Steel', 'give = 1, own = true'),
  @('SPWI212', 'Swarm Curse', 'rounds = 4, hits = 3'), @('SPWI213', 'Horror', 'give = 2, brawl = true'), @('SPWI217', "Ignus' Terror", "caster = 'Ignus', brawl = true"),
  @('SPWI307', 'Hold Undead', 'quiet = true'), @('SPWI308', "Tasha's Unbearable Derisive Laughter", 'brawl = true'),
  @('SPWI401', 'Blacksphere', ''), @('SPWI402', 'Confusion', 'brawl = true'), @('SPWI501', 'Cloudkill', ''),
  @('SPWI502', 'Cone of Cold', ''), @('SPWI505', 'Desert Hell', 'brawl = true'), @('SPWI603', 'Howl of Pandemonium', 'brawl = true'),
  @('SPWI604', 'Chain Lightning Storm', ''), @('SPWI701', 'Acid Storm', 'rounds = 7'), @('SPWI702', 'Blade Storm', ''),
  @('SPWI705', 'Stygian Ice Storm', 'give = 7, two = true, brawl = true'), @('SPWI802', 'Meteor Storm Bombardment', 'give = 8'), @('SPWI804', "Ignus' Fury", 'brawl = true'),
  @('SPWI901', 'Celestial Host', ''), @('SPWI905', "Elysium's Fires", 'give = 9'),
  @('SPPR101', 'Blessing', "caster = 'Grace', own = true"), @('SPPR103', 'Curse', "caster = 'Grace'"),
  @('SPPR105', 'Halo of Lesser Revelation', "caster = 'Grace'"), @('SPPR301', 'Call Lightning', "caster = 'Grace'"))
$out = Join-Path $root 'build\duration'
New-Item -ItemType Directory -Force $out | Out-Null
. (Join-Path $PSScriptRoot 'game_lock.ps1')
$bad = 0
foreach ($s in $spells) {
  $res, $name, $more = $s
  if ($Only.Count -and $Only -notcontains $res) { continue }
  $row = @("res = '$res'", "name = '$($name.Replace("'", "\'"))'")
  if ($more -notmatch 'rounds') { $row += 'rounds = 3' }
  if ($more -notmatch 'hits') { $row += 'hits = 0' }
  if ($more) { $row += $more }
  $tmp = Join-Path $root "build\tmp_area_spot_$PID.lua"
  "pstfPoint = {$($row -join ', ')}`n" + (Get-Content (Join-Path $root 'tests\ingame\area_point_cast.lua') -Raw) | Set-Content $tmp -Encoding utf8
  $gameLock = Enter-Game  # until the log is read: another session's start writes a new one
  $t = & (Join-Path $PSScriptRoot 'itest.ps1') -Save 000000990 -Lua $tmp -Env @{PSTF_TEST_TICK='1'} `
    -Until 'area_point_cast: ok|TEST FAIL' -Timeout 260 -Show 'area_point_cast|CRASH \(|faulted|tick error' 6>&1 | Out-String
  $log = Join-Path $Game 'pst_forever\logs\pst_forever.log'
  Copy-Item $log (Join-Path $out "spot_$res.log") -Force
  $said = Select-String -Path $log -Pattern 'area_point_cast: ok|TEST FAIL.*|CRASH \(.*|.*faulted.*' | ForEach-Object { $_.Matches[0].Value } | Select-Object -Last 1
  Exit-Game $gameLock
  if ($said -ne 'area_point_cast: ok') { $bad++ }
  $line = "$res`t$name`t$(if ($said) { $said } else { 'no result (timeout)' })"
  $line; Add-Content (Join-Path $out 'area_spots.tsv') $line -Encoding utf8
  Remove-Item $tmp
}
"area_spots: $bad failed"
exit $(if ($bad) { 1 } else { 0 })
