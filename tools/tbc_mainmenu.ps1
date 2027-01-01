# SPDX-License-Identifier: GPL-2.0-or-later
# Saves with a buff on, quits to the main menu, loads that save (tests\ingame\tbc_mainmenu.lua). Deletes only the save it made.
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition\save'
if (Get-ChildItem $saves -Directory -Filter '*PSTF main menu*') { throw "a save named 'PSTF main menu' is already there" }
try {
  tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_mainmenu.lua -Env @{ PSTF_TEST_TICK = '1' } `
    -Until 'tbc_mainmenu: ok|TEST FAIL' -Timeout 120 -Show 'tbc_mainmenu: |test tick error|CRASH \(|tbc: fight [0-9]'
  $code = $LASTEXITCODE
} finally { Get-ChildItem $saves -Directory -Filter '*PSTF main menu*' | Remove-Item -Recurse -Force }
exit $code
