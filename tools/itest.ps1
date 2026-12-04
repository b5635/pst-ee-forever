# SPDX-License-Identifier: GPL-2.0-or-later
# One in-game test, quiet: tools\launch.ps1 with the given args, then only our log lines that match -Show
# (default: lua notes, input, FAIL, faulted, CRASH, Lua errors). Exit code = launch.ps1's.
#   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\input.lua -Env @{PSTF_DLG_TEST='1'} -Until 'input: ok|TEST FAIL'
param([string]$Save, [Parameter(Mandatory)][string]$Lua, [hashtable]$Env = @{}, [string]$Until = 'ok|TEST FAIL',
      [int]$Timeout = 200, [switch]$NoHires, [string]$Show = 'lua note|input:|FAIL|faulted|CRASH|test error|lua error')
$a = @{ Lua = $Lua; Env = $Env; Until = $Until; Timeout = $Timeout; Close = $true }
if ($Save) { $a.Save = $Save }
if ($NoHires) { $a.NoHires = $true }
& "$PSScriptRoot\launch.ps1" @a *> $null
$code = $LASTEXITCODE
$log = 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs\pst_forever.log'
Select-String -Path $log -Pattern $Show | ForEach-Object Line
Select-String -Path $log -Pattern 'a person did this' | ForEach-Object Line
"itest: exit $code"
exit $code
