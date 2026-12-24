# SPDX-License-Identifier: GPL-2.0-or-later
# Makes a character, saves, loads that save and compares name, face and abilities. Deletes only the save it made.
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
Set-Location $root
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition\save'
$log = 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs\pst_forever.log'
if (Get-ChildItem $saves -Directory -Filter '*PSTF chargen test*') { throw "a save named 'PSTF chargen test' is already there" }
# Each start in a PowerShell of its own: the one that started a game lists it as running after it has closed.
function Run([string]$save) {
  $cmd = "Set-Location '$root'; for (`$i = 0; `$i -lt 60 -and (Get-Process Torment -ErrorAction SilentlyContinue); `$i++) { Start-Sleep -Milliseconds 500 }; .\tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=1','party.size=9','dev.starting_gear=1' -Run { .\tools\launch.ps1 -Save $save " +
    "-Lua tests\ingame\chargen_save.lua -Env @{ PSTF_DLG_TEST = '1'; PSTF_TBC_NOFIGHT = '1' } " +
    "-Until 'chargen_save: .*(ok|TEST FAIL)|CRASH \(' -Close -Timeout 60 }"
  $out = powershell -NoProfile -ExecutionPolicy Bypass -Command $cmd
  $got = @(Select-String -Path $log -Pattern 'chargen_save: |CRASH \(' | ForEach-Object Line)
  if (-not ($out -match 'launch: ')) { throw "the game did not start: $out" }
  $got }
$made = $null
try {
  $a = Run '000000126'; $a
  $made = Get-ChildItem $saves -Directory -Filter '*PSTF chargen test*'
  if (@($made).Count -ne 1) { throw 'no save was written' }
  "save folder: $($made.Name)"
  $b = Run ($made.Name.Substring(0, 9)); $b
  $x = ($a -match 'saving ') -replace '.*saving ', ''; $y = ($b -match 'loaded ') -replace '.*loaded ', ''
  if ("$x" -and "$x" -eq "$y") { "test_chargen_save: ok ($x)" } else { "test_chargen_save: FAIL saved '$x', loaded '$y'"; exit 1 }
} finally { if ($made) { $made | Remove-Item -Recurse -Force } }
