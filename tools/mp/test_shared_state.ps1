# SPDX-License-Identifier: GPL-2.0-or-later
# Multiplayer, real time: what one PC knows about a creature reaches the other one, in two windows on this PC (~40 s).
#   colour   a colour effect (its light) on the guest's character and on a bystander the host runs
#   held     a bystander outside any fight is held: the guest's game shows the condition and the pulse, and drops both after
#   box      the host looks into a container: its world goes on
#   tools\mp\test_shared_state.ps1 [-Save 000700012]
param([string]$Save = '000700012')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\mp_lib.ps1"
. "$PSScriptRoot\..\game_lock.ps1"
$lock = Enter-Game
$fail = 0
function Check([string]$what, [bool]$ok, [string]$more) { Write-Host "  $(if ($ok) { 'ok  ' } else { 'FAIL' }) ${what}: $more"; if (-not $ok) { $script:fail++ } }
# The creature with this owner and object, by its number in this window.
$find = @'
function pstfNear(slot) local x, y = PSTF_SpritePos(PSTF_PartyId(slot)) local best, bd = -1, 1e9
  for i, a, b in select(2, PSTF_Actors(3000)):gmatch('(%-?%d+),(%-?%d+),(%-?%d+);') do local id, party = tonumber(i), false
    for k = 0, 8 do if PSTF_PartyId(k) == id then party = true end end
    local d = (a - x) ^ 2 + (b - y) ^ 2 if not party and d < bd then best, bd = id, d end end return best end
function pstfAt(x, y) local best, bd = -1, 900
  for i, a, b in select(2, PSTF_Actors(9000)):gmatch('(%-?%d+),(%-?%d+),(%-?%d+);') do local d = (a - x) ^ 2 + (b - y) ^ 2
    if d < bd then best, bd = tonumber(i), d end end return best end
'@
try {
  $env:PSTF_TEST_TICK = '1'; $env:PSTF_TBC_NOFIGHT = '1'
  try { Start-Mp -Save $Save -Ini @{ 'tbc.turn_based' = '0'; 'hires.sprites' = '0'; 'hires.effects' = '0'; 'hires.areas' = '0'; 'voice.narration' = '0' } }
  finally { Remove-Item Env:PSTF_TEST_TICK, Env:PSTF_TBC_NOFIGHT }
  Join-Mp $Save
  Start-MpWorld
  foreach ($w in 'host', 'client') { Send-Mp $w $find }
  $slot = 1..5 | Where-Object { (Get-MpValue client "PSTF_Net(PSTF_PartyId($_)):match('mine=(%d)')") -eq '1' } | Select-Object -First 1
  $npc = Get-MpValue host 'pstfNear(0)'
  $xy = Get-MpValue host "string.format('%d,%d', PSTF_SpritePos($npc))"
  $far = Get-MpValue client "pstfAt($xy)"
  Write-Host "  guest plays place $slot, bystander host $npc at $xy, guest $far"
  Send-Mp client "PSTF_StatusFxApply(PSTF_PartyId($slot), 9, 0x40A0FF00, 0x1E0000, 20)"
  Send-Mp host "PSTF_StatusFxApply($npc, 9, 0xFF402000, 0x1E0000, 20) PSTF_StatusFxApply($npc, 109, 0, 2, 5)"
  Start-Sleep -Milliseconds 700   # [statusfx] glow_seconds ends a coloured glow after a moment
  $a = Get-MpValue client "PSTF_Colors(PSTF_PartyId($slot))"; $b = Get-MpValue host "PSTF_Colors(PSTF_PartyId($slot))"
  Check 'colour on the guest''s character' ($a -and $a -eq $b) "guest $a host $b"
  $a = Get-MpValue host "PSTF_Colors($npc)"; $b = Get-MpValue client "PSTF_Colors($far)"
  Check 'colour on the bystander' ($a -and $a -eq $b) "host $a guest $b"
  $a = Get-MpValue host "tostring((PSTF_Conditions($npc)))"; $b = Get-MpValue client "tostring((PSTF_Conditions($far)))"
  Check 'held bystander' ($a -and $a -ne '0' -and $a -eq $b) "host '$a' guest '$b', pulse: $(Get-MpValue client 'table.concat({PSTF_StatusFxPulse()}, " ")')"
  Start-Sleep -Seconds 7
  $a = Get-MpValue host "tostring((PSTF_Conditions($npc)))"; $b = Get-MpValue client "tostring((PSTF_Conditions($far)))"
  Check 'held no more' ($a -eq $b) "host '$a' guest '$b', pulse: $(Get-MpValue client 'table.concat({PSTF_StatusFxPulse()}, " ")')"
  # box: the first container of the area, the Nameless One beside it
  $box = Get-MpValue host "(PSTF_Locks(PSTF_PartyId(0), 9000):match('(%-?%d+):box:[^;]*') or '-1')"
  $at = Get-MpValue host "(PSTF_Locks(PSTF_PartyId(0), 9000):match('%-?%d+:box:[^:]*:[^:]*:(%-?%d+,%-?%d+)') or '')"
  $p = Get-MpValue host "string.format('%d,%d', PSTF_ObjectPoint($box))"
  Send-Mp host "PSTF_EvalAs(PSTF_PartyId(0), 'JumpToPoint([$($at -replace ',', '.')])', 1)"
  Start-Sleep -Seconds 1
  Send-Mp host "PSTF_ClickObject($box, $p)"
  Wait-MpTrue host "Infinity_IsMenuOnStack('WORLD_CONTAINER')" 8
  $t1 = [int](Get-MpValue host '(PSTF_Clocks())'); Start-Sleep -Seconds 2; $t2 = [int](Get-MpValue host '(PSTF_Clocks())')
  Check 'box: the world goes on' ($t2 -gt $t1 + 20) "box $box at $at, open, clock $t1 -> $t2"
} catch { Write-Host "FAIL $_"; $fail++ } finally { Stop-Mp; Exit-Game $lock }
Write-Host $(if ($fail) { "shared_state: TEST FAIL ($fail)" } else { 'shared_state: ok' })
exit [int]($fail -gt 0)
