# SPDX-License-Identifier: GPL-2.0-or-later
# Records the game footage and shots the options window's previews are cut from (docs/CONFIG_MEDIA.md).
#   tools\record_config_media.ps1 [-Only combat_text,statusfx,..] [-List]
# Clips go to build\rec\cfg\<name>.mp4 (full screen, no sound: tools\record.ps1), shots to build\cfgshots\<name>.bmp.
# Then python -I tools/make_config_media.py cuts and crops them into data/config_media. Each row: the save, the Lua (with an
# optional prefix line for the scenario), the env, the line that ends it, and ini keys set for the run (tools\with_ini.ps1).
# ini works only on shot rows: a clip row records through record.ps1, whose game runs in a background job (another
# process) that waits for the game lock with_ini already holds here, for ever.
param([string[]]$Only = @(), [switch]$List)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$game = 'C:\GOG Games\Planescape Torment - Enhanced Edition'
$logs = Join-Path $game 'pst_forever\logs'
$tick = @{PSTF_TEST_TICK = '1'; PSTF_TBC_NOFIGHT = '1'}
$fight = @{PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'}
$dlg = @{PSTF_DLG_TEST = '1'; PSTF_TBC_NOFIGHT = '1'}

$rows = @(
  # clips
  @{name = 'save_banner'; save = '000000126'; lua = 'save_banner.lua'; env = $tick; until = 'save_banner: ok|TEST FAIL'}
  @{name = 'combat_text'; save = '000000126'; lua = 'combat_text.lua'; env = $fight; until = 'combat_text: ok|TEST FAIL'; timeout = 400}
  # attack_die: set dice_panel=1 in the deployed ini first (off by default, and a clip row takes no ini)
  @{name = 'attack_die'; save = '000000200'; lua = 'attack_die.lua'; env = $fight; until = 'attack_die: ok|TEST FAIL'; timeout = 600}
  @{name = 'conditions'; save = '000000126'; lua = 'conditions.lua'; env = $tick; until = 'conditions: ok|TEST FAIL'}
  @{name = 'statusfx'; save = '000000126'; lua = 'statusfx_look.lua'; prefix = "pstfLookOnly = 'stunloop,fear'"; env = $tick
    until = 'statusfx_look: ok|TEST FAIL'; timeout = 300}
  @{name = 'statusfx_bg2'; save = '000000126'; lua = 'statusfx_bg2_look.lua'; prefix = "pstfShots = 'statusfx_bg2'"; env = $tick
    until = 'statusfx_bg2_look: ok|TEST FAIL'; timeout = 240; frames = $true}
  # frames: the script saves the game's own picture tick by tick, so whatever lies over the game's window is not in the clip
  @{name = 'gibs'; save = '000700088'; lua = 'deaths_show.lua'; env = $tick; until = 'deaths_show: ok|TEST FAIL'; frames = $true
    prefix = "pstfShow = {{'gibs', 0x01000000, 60, 0}, {'gibs', 0x01000000, 60, 26}, {'gibs', 0x01000000, 60, 26}}; pstfShowFor = 50; pstfShowShots = 'gibs'"}
  @{name = 'petrify'; save = '000700088'; lua = 'deaths_show.lua'; env = $tick; until = 'deaths_show: ok|TEST FAIL'; frames = $true
    prefix = "pstfShow = {{'stone', 134, 0, 0}, {'stone', 134, 0, 12}}; pstfShowFor = 6000; pstfShowMs = 6800; pstfShowShots = 'petrify'"}
  @{name = 'elemental_deaths'; save = '000700088'; lua = 'deaths_show.lua'; env = $tick; until = 'deaths_show: ok|TEST FAIL'; frames = $true; prefix = "pstfShowFor = 6000; pstfShowMs = 9000; pstfShowShots = 'elemental_deaths'"}
  @{name = 'damage'; save = '000700088'; lua = 'deaths_show.lua'; env = $tick; until = 'deaths_show: ok|TEST FAIL'; frames = $true
    prefix = "pstfShow = {{'burn', 8, 24, 0, 1}, {'spectral', 0x200, 24, 26, 1}, {'frost', 2, 24, 26, 1}, {'shock', 4, 24, 26, 1}, {'corrode', 1, 24, 26, 1}}; pstfShowFor = 45; pstfShowShots = 'damage'"}
  @{name = 'damage_iwd'; save = '000700088'; lua = 'deaths_show.lua'; env = $tick; until = 'deaths_show: ok|TEST FAIL'; frames = $true
    prefix = "pstfShow = {{'burn', 8, 24, 0, 1}, {'spectral', 0x200, 24, 26, 1}, {'frost', 2, 24, 26, 1}, {'shock', 4, 24, 26, 1}, {'corrode', 1, 24, 26, 1}}; pstfShowFor = 45; pstfShowShots = 'damage_iwd'"}
  @{name = 'bleeding'; save = '000000126'; lua = 'gore_drips.lua'; env = $tick; until = 'gore_drips: ok|TEST FAIL'}
  @{name = 'formation8'; save = '000000200'; lua = 'party8_formation.lua'; env = $tick; until = 'party8_formation: ok|TEST FAIL'; timeout = 300}
  @{name = 'hd_anims'; save = '000700066'; lua = 'cfg_hold.lua'; prefix = 'pstfHold = {x = 1638, y = 1200, ticks = 300}'; env = $tick
    until = 'cfg_hold: ok|TEST FAIL'}
  @{name = 'hd_anims_candles'; save = '000700019'; lua = 'cfg_hold.lua'; prefix = 'pstfHold = {x = 922, y = 693, ticks = 300}'
    env = $tick; until = 'cfg_hold: ok|TEST FAIL'}
  @{name = 'spell_area'; save = '000000990'; lua = 'cfg_spell_area.lua'; env = @{PSTF_TEST_TICK = '1'}; until = 'cfg_spell_area: ok|TEST FAIL'}
  @{name = 'cinematic'; save = '000000990'; lua = 'cinematic.lua'; env = $dlg; until = 'cinematic: ok|TEST FAIL'; timeout = 300}
  # shots (PSTF_LightShot full size): file = what the scenario writes into the logs folder
  @{name = 'ab_atmosphere'; shots = 'ab_atmosphere_*'; save = '000700164'; lua = 'cfg_ab.lua'
    prefix = "pstfAB = {name = 'atmosphere', set = 'atmosphere', at = {40}}"; env = $tick; until = 'cfg_ab: ok|TEST FAIL'}
  # fog and haze alone at 100 %, full screen: the Dead Nations (fog shows best on that floor), a lab on the Mortuary's 2nd floor
  # (no prefix = a survey of ten places in the save's area, to look for a better one)
  @{name = 'cfgair_fog'; shots = 'cfgair_fog_*'; save = '000700070'; lua = 'cfg_air.lua'
    prefix = "pstfAir = {name = 'fog', spots = {{2286, 853}}}"; env = $tick; until = 'cfg_air: ok|TEST FAIL'}
  @{name = 'cfgair_haze'; shots = 'cfgair_haze_*'; save = '000700014'; lua = 'cfg_air.lua'
    prefix = "pstfAir = {name = 'haze', spots = {{755, 2618}}}"; env = $tick; until = 'cfg_air: ok|TEST FAIL'}
  # embers over the furnace in the Foundry
  @{name = 'dust_foundry'; shots = 'dust_foundry_*'; save = '000700104'; lua = 'particles.lua'
    prefix = "pstfDust = {name = 'foundry', at = {600, 850}}"; env = $tick; until = 'particles: ok|TEST FAIL'}
  # flat against volumetric fog, with Ignus burning in it and the party round him
  @{name = 'cfgair_volumetric'; shots = 'cfgair_volumetric_*'; save = '000700070'; lua = 'cfg_air.lua'
    prefix = "pstfAir = {name = 'volumetric', volumetric = true, fire = 'IGNUS', spots = {{2526, 893}}}"; env = $tick
    until = 'cfg_air: ok|TEST FAIL'}
  @{name = 'ab_rain'; shots = 'ab_rain_*'; save = '000700088'; lua = 'cfg_ab.lua'   # full screen, the Lower Ward
    prefix = "PSTF_Weather(100, 100, 1); pstfAB = {name = 'rain', set = 'rain', at = {160}}"; env = $tick; until = 'cfg_ab: ok|TEST FAIL'}
  @{name = 'ab_bloom'; shots = 'ab_bloom_*'; save = '000000990'; lua = 'cfg_ab.lua'
    prefix = "pstfAB = {name = 'bloom', set = 'bloom', at = {40, 55, 70, 85, 100, 115, 130}, cast = {'Nameless', 2506}}"; env = $tick
    until = 'cfg_ab: ok|TEST FAIL'; ini = @('tbc.combat_text=0', 'tbc.save_banner=0')}
  @{name = 'point_shadows'; shots = 'ignus_shadows_*'; save = '000000990'; lua = 'lighting_ignus_shadows.lua'; env = $tick
    prefix = 'pstfFullShot = 1'; until = 'lighting_ignus_shadows: ok|TEST FAIL'; ini = @('tbc.combat_text=0', 'tbc.save_banner=0')}
  @{name = 'hfx'; shots = 'hfx_SPWI506_day_*'; save = '000000990'; lua = 'hires_effects.lua'
    prefix = "pstfHfxList = {{'Nameless', 'SPWI506', 2506, 300, 6, 'S056'}}; pstfHfxHours = {'day'}"; env = $tick
    until = 'hires_effects: ok|TEST FAIL'; timeout = 400; ini = @('tbc.combat_text=0', 'tbc.save_banner=0')}
)
if ($List) { $rows | ForEach-Object { $_.name }; exit 0 }

$cfgLua = Join-Path $root 'build\cfg_lua'
$recDir = Join-Path $root 'build\rec\cfg'
$shotDir = Join-Path $root 'build\cfgshots'
New-Item -ItemType Directory -Force $cfgLua, $recDir, $shotDir | Out-Null
$failed = @()
foreach ($r in $rows) {
  if ($Only.Count -and $Only -notcontains $r.name) { continue }
  $lua = Join-Path $root "tests\ingame\$($r.lua)"
  if ($r.prefix) {  # a copy with the prefix line in front
    $copy = Join-Path $cfgLua "$($r.name).lua"
    [IO.File]::WriteAllText($copy, $r.prefix + "`n" + [IO.File]::ReadAllText($lua), (New-Object Text.UTF8Encoding $false))
    $lua = $copy
  }
  $timeout = if ($r.timeout) { $r.timeout } else { 240 }
  $launch = @{Save = $r.save; Lua = $lua; Env = $r.env; Until = $r.until; Timeout = $timeout}
  Write-Host "record_config_media: $($r.name)"
  $frames = Join-Path $logs "frames_$($r.name)"  # on the game's drive: a slow one makes gaps
  if ($r.frames) { New-Item -ItemType Directory -Force $frames | Out-Null; Remove-Item (Join-Path $frames '*.bmp') }
  $run = if ($r.shot -or $r.shots -or $r.frames) {
    { $a = $launch.Clone(); $a.Close = $true; & (Join-Path $PSScriptRoot 'launch.ps1') @a | Select-Object -Last 3 }
  } else {
    { & (Join-Path $PSScriptRoot 'record.ps1') -Out (Join-Path $recDir "$($r.name).mp4") -Width 2560 -NoAudio -Launch $launch | Select-Object -Last 2 }
  }
  for ($w = 0; $w -lt 100 -and (Get-Process Torment -ErrorAction SilentlyContinue); $w++) { Start-Sleep -Milliseconds 200 }  # the last run closing
  if ($r.ini) { & (Join-Path $PSScriptRoot 'with_ini.ps1') -Set $r.ini -Run $run } else { & $run }
  if ($LASTEXITCODE -ne 0) { $failed += $r.name }
  if ($r.frames) { python -I (Join-Path $PSScriptRoot 'make_config_media.py') --frames $r.name --folder $frames }
  if ($r.shot) { Copy-Item (Join-Path $logs $r.shot) (Join-Path $shotDir "$($r.name).bmp") -Force }
  if ($r.shots) { Get-ChildItem $logs -Filter "$($r.shots).bmp" | Copy-Item -Destination $shotDir -Force }
}
if ($failed.Count) { Write-Host "record_config_media: failed: $($failed -join ', ')"; exit 1 }
Write-Host 'record_config_media: ok'
