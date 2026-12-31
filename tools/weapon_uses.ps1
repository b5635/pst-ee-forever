# SPDX-License-Identifier: GPL-2.0-or-later
# Uses a weapon action, saves, loads that save and checks its uses, then rests (tests\ingame\weapon_uses.lua). Deletes only the save it made.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
Set-Location $root
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition\save'
$log = 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs\pst_forever.log'
if (Get-ChildItem $saves -Directory -Filter '*PSTF weapon uses*') { throw "a save named 'PSTF weapon uses' is already there" }
# Each start in a PowerShell of its own: the one that started a game lists it as running after it has closed.
function Run([string]$save) {
  $cmd = "Set-Location '$root'; for (`$i = 0; `$i -lt 60 -and (Get-Process Torment -ErrorAction SilentlyContinue); `$i++) { Start-Sleep -Milliseconds 500 }; .\tools\launch.ps1 -Save $save " +
    "-Lua tests\ingame\weapon_uses.lua -Env @{ PSTF_DLG_TEST = '1'; PSTF_TEST_TICK = '1'; PSTF_CMD_DIR = '$root\build\tmp\weapon_uses' } " +
    "-Until 'weapon_uses: .*(ok|TEST FAIL)|CRASH \(' -Close -Timeout 90"
  $out = powershell -NoProfile -ExecutionPolicy Bypass -Command $cmd
  $got = @(Select-String -Path $log -Pattern 'weapon_uses: |CRASH \(' | ForEach-Object Line)
  if (-not ($out -match 'launch: ')) { throw "the game did not start: $out" }
  $got }
New-Item -ItemType Directory -Force (Join-Path $root 'build\tmp\weapon_uses') | Out-Null  # with it the game has PSTF_Shot
$made = $null
try {
  $a = Run '000000126'; $a
  $made = Get-ChildItem $saves -Directory -Filter '*PSTF weapon uses*'
  if (@($made).Count -ne 1) { throw 'no save was written' }
  "save folder: $($made.Name)"
  $b = Run ($made.Name.Substring(0, 9)); $b
  if (($a -match 'save ok') -and ($b -match 'rest ok')) { 'weapon_uses.ps1: ok' } else { 'weapon_uses.ps1: FAIL'; exit 1 }
} finally { if ($made) { $made | Remove-Item -Recurse -Force } }
