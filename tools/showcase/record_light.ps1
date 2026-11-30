# SPDX-License-Identifier: GPL-2.0-or-later
# Records the clips of the two lighting Shorts (Ignus at night; behind the scenes: the layers), one MP4 per clip
# (build\rec\light\<name>.mp4 + <name>.events.txt):
#   tools\showcase\record_light.ps1                  all clips (walk, spells, layers)
#   tools\showcase\record_light.ps1 -Only layers
#   tools\showcase\record_light.ps1 -Dry -Only walk  no video: screenshots every 700 ms to build\rec\light\dry_<clip>\
# Each clip = bg3_lib.lua + light_lib.lua + light_<name>.lua, in the all-spells save 000000990 (the Hive at night).
# Game music is off while recording (Baldur.lua 'Volume Music' 0), and so is the
# attack die ([tbc] dice_panel in the deployed ini). Both put back after.
# Then python -I tools/showcase/make_light.py cuts build\rec\light\ignus_short.mp4 and layers_short.mp4.
param(
  [string[]]$Only = @(),
  [switch]$Dry,
  [int]$Width = 1920,
  [int]$Fps = 60,
  [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition',
  [string]$Docs = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition')
)
$ErrorActionPreference = 'Stop'
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root 'build\rec\light'
$tmp = Join-Path $root 'build\tmp\light'
New-Item -ItemType Directory -Force $out, $tmp | Out-Null
$sc = Join-Path $root 'tools\showcase'
$lib = (Get-Content -Raw (Join-Path $sc 'bg3_lib.lua')) + "`n" + (Get-Content -Raw (Join-Path $sc 'light_lib.lua'))
$env0 = @{PSTF_TEST_TICK = '1'; PSTF_TBC_NOFIGHT = '1'; PSTF_FEEDBACK_LOG = '1'}
$clips = [ordered]@{
  walk   = @{Timeout = 300}
  spells = @{Timeout = 400}
  layers = @{Timeout = 400}
}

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
$music = $null
$ini = Join-Path $Game 'pst_forever\pst_forever.ini'
$iniOff = @('dice_panel')   # combat_text/save_banner off would bring back the engine's own floaters
$iniOld = @{}
$failed = @()
try {
  $music = Set-Value $baldur $musicPat '0'
  foreach ($k in $iniOff) { $iniOld[$k] = Set-Value $ini "^($k=)(\S+)()" '0' }
  foreach ($name in $clips.Keys) {
    if ($Only.Count -and $Only -notcontains $name) { continue }
    $c = $clips[$name]
    $lua = Join-Path $tmp "light_$name.lua"
    Set-Content -Encoding utf8 $lua ($lib + "`n" + (Get-Content -Raw (Join-Path $sc "light_$name.lua")))
    # the mouse rests in the middle of the screen: at an edge of the (windowed) game it scrolls the view off Ignus
    Add-Type -AssemblyName System.Windows.Forms
    $scr = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    [System.Windows.Forms.Cursor]::Position = New-Object System.Drawing.Point(($scr.Width / 2), ($scr.Height / 2))
    $envc = $env0.Clone()
    $launch = @{Save = '000000990'; Lua = $lua; Env = $envc; Until = "light_${name}: done|TEST FAIL"; Timeout = $c.Timeout}
    if ($Dry) {
      $dir = Join-Path $out "dry_$name"
      if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
      New-Item -ItemType Directory -Force $dir | Out-Null
      $envc.PSTF_SHOT_DIR = $dir
      $envc.PSTF_SHOT_EVERY_MS = '700'
      Write-Host "light: dry run $name -> $dir"
      & (Join-Path $root 'tools\launch.ps1') @launch -Close | Select-String "light_${name}:|TEST FAIL|faulted|CRASH"
    } else {
      Write-Host "light: recording $name"
      & (Join-Path $root 'tools\record.ps1') -Out (Join-Path $out "$name.mp4") -Width $Width -Fps $Fps -Launch $launch
    }
    if ($LASTEXITCODE -ne 0) { $failed += $name }
    Set-Value $baldur $musicPat '0' | Out-Null   # the engine writes Baldur.lua back on exit
  }
} finally {
  foreach ($k in $iniOld.Keys) { Set-Value $ini "^($k=)(\S+)()" $iniOld[$k] | Out-Null }
  if ($null -ne $music) { Set-Value $baldur $musicPat $music | Out-Null; Write-Host "light: game music back to $music" }
}
if ($failed.Count) { Write-Host "light: FAILED $($failed -join ', ')"; exit 1 }
Write-Host "light: clips in $out"
