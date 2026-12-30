# SPDX-License-Identifier: GPL-2.0-or-later
# Every spell cast out of a fight (tests\ingame\status_audit.lua) and the names and icons it gave, judged by tools/status_audit.py.
#   tools\status_audit.ps1 [-Only SPWI408,SPPR101]
#   -Pause = the game is paused again and again as each spell lands
param([string[]]$Only = @(), [int]$Timeout = 1500, [switch]$Pause)
$root = Split-Path -Parent $PSScriptRoot
$tmp = Join-Path $root 'build\tmp_status_audit.lua'
$o = ($Only -join ',') -replace '\s', ''
$pre = if ($o) { "pstfAuditOnly = '$o'`n" } else { '' }
if ($Pause) { $pre += "pstfAuditPause = true`n" }
$pre + (Get-Content (Join-Path $root 'tests\ingame\spell_list.lua') -Raw) + "`n" + (Get-Content (Join-Path $root 'tests\ingame\status_audit.lua') -Raw) | Set-Content $tmp -Encoding utf8
# at normal speed: a name counts as said for six real seconds (combat_text.h kCtCastSaidMs)
& (Join-Path $PSScriptRoot 'launch.ps1') -Save 000000990 -Lua $tmp -Env @{PSTF_TEST_TICK = '1'; PSTF_TBC_NOFIGHT = '1'; PSTF_FEEDBACK_LOG = '1'; PSTF_DLG_TEST = '1' } -Until 'status_audit: ok|TEST FAIL|test tick error' -Close -Timeout $Timeout *> $null
$rc = $LASTEXITCODE
$log = Join-Path $root 'build\duration\status_audit.log'
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
Copy-Item 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs\pst_forever.log' $log
"game run: exit $rc"
python -I (Join-Path $PSScriptRoot 'status_audit.py') $log
exit $rc
