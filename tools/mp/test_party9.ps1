# SPDX-License-Identifier: GPL-2.0-or-later
# Nine characters in multiplayer ([party] with [mp]), two windows on this PC, about a minute:
#   N1 the lobby shows the nine of save 000000201, the host gives the 9th to the guest   N2 both worlds have the same nine in the same slots,
#   the 9th is the guest's to command
#   N3 all nine travel   N4 the 7th leaves and joins again   N5 the host saves, nine portraits in the save
# Needs New-MpSecond (mp_lib.ps1) and a deploy. Pictures and both logs in build\mp (p9_*.png). -Ini @{'party.enabled'='0'} fails N1: the toggle check.
#   tools\mp\test_party9.ps1
param([string]$Save = '000000201', [hashtable]$Ini = @{})
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0
function Check([bool]$ok, [string]$what) { Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) $what"; if (-not $ok) { $script:fail++ } }
function Both([string]$expr) { (Get-MpValue host $expr), (Get-MpValue client $expr) }
# Script names by portrait slot, so ids may differ between the PCs.
$party = "(PSTF_Party():match('count=%d+') .. ' ' .. PSTF_PartyNames())"
$net = 'PSTF_PartyNet()'
try {
  Start-Mp -Ini $Ini
  Join-Mp $Save
  $names = "(function() local t = {}; for i = 1, 9 do t[i] = tostring((mpaCharacters[i] or {}).name) end; return table.concat(t, ',') end)()"
  foreach ($w in 'host', 'client') { try { Wait-MpTrue $w "not (',' .. $names .. ','):find(',,', 1, true)" 15 } catch { Write-Host "     $_" } }
  $h, $c = Both $names
  Check ($h -eq $c -and @($h -split ',' | Where-Object { $_ -and $_ -ne 'nil' }).Count -eq 9) "N1 nine in both lobbies: $h | $c"
  Send-Mp host 'mpChangePlayerClick(9)'
  Start-Sleep 1
  Save-MpShot host 'p9_change_host'
  Send-Mp host "currentMultiplayerSelectPlayer = 2; multiplayerScreen:OnPlayerSelection(1); Infinity_PopMenu('MP_PICKPLAYER')"; Start-Sleep 1
  $h, $c = Both '(mpaCharacters[9].player)'
  Check ($h -eq '2' -and $c -eq '2') "N1 the 9th is the guest's: $h | $c"
  Send-Mp client 'if not mpaCharacters[9].ready then mpReadyClick(9) end'
  Wait-MpTrue host 'multiplayer.donebuttonclickable' 15
  Save-MpShot host 'p9_lobby_host'; Save-MpShot client 'p9_lobby_client'
  Start-MpWorld
  Start-Sleep 4
  $h, $c = Both $party
  Check ($h -eq $c -and $h -like 'count=9 *') "N2 the same nine: $h | $c"
  $h, $c = Both "PSTF_Net(PSTF_PartyId(8)):match('mine=(%d)')"
  Check ($h -eq '0' -and $c -eq '1') "N2 the 9th is run by the guest: host $h, guest $c"
  Save-MpShot host 'p9_world_host'; Save-MpShot client 'p9_world_client'

  # each window moves the members it runs next to the exit, then a click on it, as test_play.ps1's M3
  $reg = Get-MpValue host "PSTF_Regions():match('(%-?%d+):%a+:%-?%d+:%-?%d+:to0402:')"
  $xy = (Get-MpValue host "PSTF_Regions():match('$($reg -replace '-', '%-'):%a+:%-?%d+:%-?%d+:[^:]*:[^:]*:(%-?%d+,%-?%d+);')") -split ','
  $from = Get-MpValue host 'PSTF_AreaRes()'
  foreach ($w in 'host', 'client') {
    Send-Mp $w "for i = 0, 8 do local p = PSTF_PartyId(i); if p > 0 then PSTF_EvalAs(p, ('JumpToPoint([%d.%d])'):format($($xy[0]) - 200 + 30 * i, $($xy[1]) + 140), 1) end end"
  }
  Start-Sleep 2
  Send-Mp host "PSTF_CenterAt($($xy[0]), $($xy[1])); local x, y = PSTF_ObjectPoint($reg); PSTF_ClickObject($reg, x, y)"
  foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_AreaRes() ~= '$from' and PSTF_AreaRes() ~= ''" 30 }
  Start-Sleep 3
  $a, $b = Both 'PSTF_AreaRes()'
  $h, $c = Both $party
  Check ($a -eq $b -and $h -eq $c -and $h -like 'count=9 *') "N3 all nine went from $from to $a | ${b}: $h | $c"
  $here = "(function() local n = 0; for i = 0, 8 do if PSTF_AreaRes(PSTF_PartyId(i)) == PSTF_AreaRes() then n = n + 1 end end; return n end)()"
  $h, $c = Both $here
  Check ($h -eq '9' -and $c -eq '9') "N3 all nine stand in the new area: $h | $c"
  Save-MpShot client 'p9_travel_client'

  $id = Get-MpValue host '(PSTF_PartyId(6))'
  Send-Mp host "PSTF_EvalAs($id, 'LeaveParty()', 1)"
  foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_Party():match('count=8') ~= nil" 15 }
  $h, $c = Both $party
  Check ($h -eq $c -and $h -like 'count=8 *') "N4 one left: $h | $c"
  Send-Mp host "PSTF_EvalAs($id, 'JoinParty()', 1)"
  foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_Party():match('count=9') ~= nil" 15 }
  $h, $c = Both $party
  Check ($h -eq $c -and $h -like 'count=9 *') "N4 and joined again: $h | $c"
  $h, $c = Both $net
  Check ($h -match 'sent=[1-9]' -and $c -match 'got=[1-9]\d* big=[1-9]') "N4 the party order went over with nine slots: $h | $c"

  $t0 = Get-Date
  Send-Mp host 'worldScreen:OnQuickSaveButtonClick(false)'
  Start-Sleep 5
  $new = @(Get-ChildItem (Join-Path $Mp.host.Home 'mpsave') -Directory | Where-Object { $_.LastWriteTime -gt $t0.AddSeconds(-2) })
  $faces = if ($new) { @(Get-ChildItem -LiteralPath $new[0].FullName | Where-Object { $_.Name -like 'PORTRT*.BMP' }).Count } else { 0 }
  Check ($faces -eq 9) "N5 saved with $faces portraits: $($new.Name -join ', ')"
} catch { Write-Host "FAIL $_"; $fail++; foreach ($w in 'host', 'client') { try { Save-MpShot $w "p9_fail_$w" } catch {} } } finally { Stop-Mp; Exit-Game $lock }
Write-Host "party9: $(if ($fail) { "$fail failed" } else { 'ok' })"
exit [int]($fail -gt 0)
