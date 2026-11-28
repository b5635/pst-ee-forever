# SPDX-License-Identifier: GPL-2.0-or-later
# Records the clips of the "What if Planescape: Torment's combat was like Baldur's Gate 3?" Short, one MP4 per clip
# (build\rec\bg3\<name>.mp4 + <name>.events.txt), so any section can be redone alone:
#   tools\showcase\record_bg3.ps1                    all clips
#   tools\showcase\record_bg3.ps1 -Only melee,spells
# The party is played with the real mouse (tools\showcase\bg3_lib.lua -> record.ps1 -Clicks, human-looking glides),
# so leave the mouse alone while it records. Game music is off (Baldur.lua 'Volume Music' 0, put back afterwards).
# Enemy-caster clips run a scenario (tests\ingame\scenarios\lib.lua + Sxx file) with the party on autopilot.
# Then python -I tools/showcase/make_bg3.py cuts build\rec\bg3\bg3_short.mp4.
param(
  [string[]]$Only = @(),
  [int]$Width = 1920,
  [int]$Fps = 60,
  [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition',
  [string]$Docs = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition')
)
$ErrorActionPreference = 'Stop'
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })   # -File passes 'a,b' as one string
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root 'build\rec\bg3'
$tmp = Join-Path $root 'build\tmp\bg3'
New-Item -ItemType Directory -Force $out, $tmp | Out-Null
$sc = Join-Path $root 'tools\showcase'
$lib = Get-Content -Raw (Join-Path $sc 'bg3_lib.lua')

# Mouse clips: bg3_lib.lua + tools\showcase\bg3_<name>.lua. Scenario clips: scenarios\lib.lua + the file, its start
# delayed (Delay ticks) so the launch overlays are gone before the fight.
$tick = @{PSTF_TEST_TICK = '1'}
$clips = [ordered]@{
  melee   = @{Save = '000000126'; Env = $tick; Timeout = 400; Mouse = $true}
  moves   = @{Save = '000000126'; Env = $tick; Timeout = 500; Mouse = $true}
  spells  = @{Save = '000000990'; Env = @{PSTF_TEST_TICK = '1'; PSTF_FEEDBACK_LOG = '1'}; Timeout = 600; Mouse = $true}
  party8  = @{Save = '000000200'; Env = $tick; Timeout = 500; Mouse = $true}
  hezobol = @{Save = '000700186'; Scenario = 'S08_hezobol'; Env = @{PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'}
              Lua = "S.stepCaster{name = 'Hezobol', last = 7, maxFrames = 9000}"; Timeout = 700}
  thorn   = @{Save = '000700145'; Scenario = 'S05_thorncombe'; Env = @{PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'}
              Lua = "S.stepCaster{name = 'Lady Thorncombe', last = 6, maxFrames = 9000}"; Timeout = 700}
  ax      = @{Save = '000000990'; Env = @{PSTF_TEST_TICK = '1'; PSTF_FEEDBACK_LOG = '1'}; Timeout = 600; Mouse = $true}
  # longer fights where the enemies come at the party (party on autopilot); Rounds = the scenario's rounds goal
  fiend   = @{Save = '000700184'; Scenario = 'S42_moridor'; Env = @{PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'}
              Rounds = 9; MaxFrames = 18000; Timeout = 900}
  bar     = @{Save = '000700106'; Scenario = 'S20_smoldering_corpse'; Env = @{PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'}
              Lua = "S.clickReplies = true  -- Adahn's response opens a talk: click through it`nS.brawl{name = 'Adahn', provoke = false, hostile = true, hp = 40, rounds = 6, set = {{'SC_Hostile', 'AR0402', 1}}, expect = {{'SC_Hostile', 'AR0402', 1}}, maxFrames = 14000}"
              Timeout = 900}
  trias   = @{Save = '000700188'; Scenario = 'S40_trias'; Env = @{PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'}
              Rounds = 6; MaxFrames = 14000; Timeout = 900}
  transcendent = @{Save = '000700204'; Scenario = 'S02_transcendent'; Env = @{PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'}
              Timeout = 1100}
}
$delay = 420   # scenario ticks before its first step (~14 s)

$baldur = Join-Path $Docs 'Baldur.lua'
function Set-Value([string]$file, [string]$pattern, [string]$value) {
  $txt = [IO.File]::ReadAllText($file)
  $m = [regex]::Match($txt, $pattern, 'Multiline')
  if (-not $m.Success) { throw "no match for $pattern in $file" }
  $new = $txt.Substring(0, $m.Groups[2].Index) + $value + $txt.Substring($m.Groups[2].Index + $m.Groups[2].Length)
  [IO.File]::WriteAllText($file, $new)
  return $m.Groups[2].Value
}
$musicPat = "(SetPrivateProfileString\('Program Options','Volume Music',')(\d+)('\))"
$lastPat = "(SetPrivateProfileString\('Game Options','Last Save PST',')([^']*)('\))"
$music = $null
$lastSave = $null
$failed = @()
try {
  $lastSave = ([regex]::Match([IO.File]::ReadAllText($baldur), $lastPat)).Groups[2].Value   # launch.ps1 changes it
  $music = Set-Value $baldur $musicPat '0'
  Write-Host "bg3: game music off (was $music)"
  foreach ($name in $clips.Keys) {
    if ($Only.Count -and $Only -notcontains $name) { continue }
    $c = $clips[$name]
    $lua = Join-Path $tmp "$name.lua"
    if ($c.Scenario) {
      $id = $c.Scenario.Split('_')[0]
      $call = $c.Lua
      if (-not $call) {   # the scenario file itself, its rounds goal / frame budget raised for a longer clip
        $call = Get-Content -Raw (Join-Path $root "tests\ingame\scenarios\$($c.Scenario).lua")
        if ($c.Rounds) { $call = $call -replace 'rounds = \d+', "rounds = $($c.Rounds)" }
        if ($c.MaxFrames) {
          if ($call -match 'maxFrames = \d+') { $call = $call -replace 'maxFrames = \d+', "maxFrames = $($c.MaxFrames)" }
          else { $call = $call -replace 'S\.brawl\{', "S.brawl{maxFrames = $($c.MaxFrames), " }
        }
      }
      $body = "S = {id = '$id'}`n" + (Get-Content -Raw (Join-Path $root 'tests\ingame\scenarios\lib.lua')) + "`n" + $call + "`n" +
        "do local s = {} for k, f in pairs(S.steps) do s[k + $delay] = f end S.steps = s S.maxFrames = S.maxFrames + $delay`n" +
        "  local t = S.tick S.tick = function(fr, ...) if fr > $delay then return t(fr - $delay, ...) end end end`n"
      $until = "scenario $($id): (ok|ISSUE summary)|TEST FAIL"
    } else {
      $body = $lib + "`n" + (Get-Content -Raw (Join-Path $sc "bg3_$name.lua"))
      $until = "bg3_$($name): done|TEST FAIL"
    }
    Set-Content -Encoding utf8 $lua $body
    $launch = @{Save = $c.Save; Lua = $lua; Env = $c.Env; Until = $until; Timeout = $c.Timeout}
    $extra = @{}
    if ($c.Mouse) { $extra = @{DrawMouse = $true; Clicks = $true} }
    Write-Host "bg3: recording $name"
    & (Join-Path $root 'tools\record.ps1') -Out (Join-Path $out "$name.mp4") -Width $Width -Fps $Fps -Launch $launch @extra
    if ($LASTEXITCODE -ne 0) { $failed += $name }
    Set-Value $baldur $musicPat '0' | Out-Null   # the engine writes Baldur.lua back on exit
  }
} finally {
  if ($null -ne $music) { Set-Value $baldur $musicPat $music | Out-Null; Write-Host "bg3: game music back to $music" }
  if ($lastSave) { Set-Value $baldur $lastPat $lastSave | Out-Null; Write-Host "bg3: last save back to $lastSave" }
}
if ($failed.Count) { Write-Host "bg3: FAILED $($failed -join ', ')"; exit 1 }
Write-Host "bg3: clips in $out"
