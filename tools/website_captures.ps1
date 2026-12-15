# SPDX-License-Identifier: GPL-2.0-or-later
# Website showcase captures: for each area/save, one screenshot run with everything on (the player's
# game, as the ini has it) and one with every feature switch off (vanilla look), same save, same
# loaded position, so the two halves are pixel-aligned before/after pairs for the website.
#   tools\website_captures.ps1 [-Out build\rec\website] [-Only hive,curst]
# Shots land in <Out>\enh_<id>\shot_*.bmp and <Out>\van_<id>\shot_*.bmp (game renders 1280x720 shots).
param(
  [string]$Out = 'build\rec\website',
  [string[]]$Only = @()
)
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null

$areas = @(
  @{ Id = 'mortuary';   Save = '000700020'; Area = 'Mortuary' },
  @{ Id = 'corpse';     Save = '000700034'; Area = 'Smoldering Corpse Bar' },
  @{ Id = 'festhall';   Save = '000000991'; Area = 'Civic Festhall, Clerk''s Ward' },
  @{ Id = 'ragpickers'; Save = '000700048'; Area = 'Ragpicker''s Square, Lower Ward' },
  @{ Id = 'curst';      Save = '000700184'; Area = 'Curst' },
  @{ Id = 'outlands';   Save = '000700164'; Area = 'Outlands' },
  @{ Id = 'hivenight';  Save = '000000166'; Area = 'The Hive, night' },
  @{ Id = 'hive';       Save = '000000126'; Area = 'The Hive' }
)
if ($Only) { $areas = $areas | Where-Object { $Only -contains $_.Id } }

foreach ($a in $areas) {
  foreach ($mode in 'enh', 'van') {
    # the previous run's -Close kill is asynchronous: wait for the process to be gone
    while (Get-Process -Name Torment -ErrorAction SilentlyContinue) { Start-Sleep -Milliseconds 500 }
    $dir = Join-Path $Out "$($mode)_$($a.Id)"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $shotDir = $dir
    if ((Get-ChildItem $dir -Filter '*.bmp' -ErrorAction SilentlyContinue).Count -ge 3) {
      Write-Host "== website captures: $($a.Id) $mode already captured, skipping =="
      continue
    }
    Write-Host "== website captures: $($a.Id) ($($a.Area)) $mode =="
    if ($mode -eq 'enh') {
      & (Join-Path $root 'tools\launch.ps1') -Save $a.Save -Lua 'tests\ingame\website_idle.lua' `
        -Env @{ PSTF_SHOT_DIR = $shotDir; PSTF_SHOT_EVERY_MS = '1500' } -Until 'shot_003' -Close -Timeout 240
    } else {
      & (Join-Path $root 'tools\with_ini.ps1') -AllOff -Run {
        & (Join-Path $root 'tools\launch.ps1') -Save $a.Save -Lua 'tests\ingame\website_idle.lua' `
          -Env @{ PSTF_SHOT_DIR = $shotDir; PSTF_SHOT_EVERY_MS = '1500' } -Until 'shot_003' -Close -Timeout 240
      }
    }
    Write-Host "   shots: $((Get-ChildItem $dir -Filter '*.bmp' -ErrorAction SilentlyContinue).Count)"
  }
}
Write-Host '== website captures: done =='