# SPDX-License-Identifier: GPL-2.0-or-later
# Do both PCs show the same character, and does he sound the same? Two windows on this PC, about three minutes. After every change the whole look is compared: body
# and weapon set, portrait names, the file the bar's face is drawn from, record sheet, voice, items. And no window may keep changing its sets (two PCs undoing each other).
#   L1 a guest makes a hero   L2 other weapons in hand, the host's hero, then the guest's   L3 the guest customizes   L4 the host customizes   L5 other weapons again
#   L6 what is heard: his answers to a click and an order in his player's window, his cries of pain in both   L7 all walk to the next area (a guest's game makes
#   the creatures anew there, the host's does not), then the guest customizes once more
# Needs New-MpSecond (mp_lib.ps1) and a deploy with the heroes' art. Pictures and both logs in build\mp.
#   tools\mp\test_looks.ps1
param([string]$Save = '000000126')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0
function Check([bool]$ok, [string]$what) { Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) $what"; if (-not $ok) { $script:fail++ } }
$id = 'PSTF_PartyId(5)'
# (34:FIST = the engine's bare hands in an empty weapon slot: a guest's game puts them there after travel, the host's does not.)
$look = "(function() local id = $id; local _, race, voice = PSTF_CgOurs(id); local items, set = PSTF_CgItems(id); items = items:gsub('34:FIST;', ''); local _, _, _, name, face, bar = PSTF_CgState(id); " +
  "return table.concat({name, race, 'voice ' .. voice, 'set ' .. set, 'bar ' .. bar, face, PSTF_CgSheet(id, ''), items}, ' ') end)()"
$sets = "(select(3, PSTF_CgItems($id)))"
function Same([string]$when, [string]$like) {
  Start-Sleep 2
  $h = Get-MpValue host $look; $c = Get-MpValue client $look
  Check ($h -eq $c) "${when}: same look: $h | $c"
  if ($like) { Check ($h -like $like -and $c -like $like) "${when}: $like" }
  $a = (Get-MpValue host $sets), (Get-MpValue client $sets); Start-Sleep 2; $b = (Get-MpValue host $sets), (Get-MpValue client $sets)
  Check ("$a" -eq "$b") "${when}: the sets stand still (changes so far $a, 2 s later $b)"
}
function Weapons([string]$letter) {
  $who = if ((Get-MpValue host "PSTF_Net($id):match('mine=(%d)')") -eq '1') { 'host' } else { 'client' }
  foreach ($w in @(36, 'D'), @(37, 'H'), @(38, 'C'), @(35, 'A')) {
    Send-Mp $who "PSTF_EvalAs($id, 'SelectWeaponAbility($($w[0]),0)', 1)"
    Same "weapon slot $($w[0]) by the $who" "* set ${letter}L$($w[1]) *"
  }
}
function Customize([string]$who, [int]$voice) {
  $why = Get-MpValue $who "(function() currentID = $id; pstfCgCustomOpen(); pstfCuTurn(1); pstfCuVoice($voice); pstfCuDone(); return pstfCu.msg end)()"
  Check ($why -eq '') "the $who's Customize: '$why'"
}
# The voice files playing now in a window, listened to for a while ("" = none of the nine sets).
$files = (Get-Content (Join-Path $MpRoot 'data\voicesets\voicesets.tsv') | Select-Object -Skip 1 | ForEach-Object { "'" + (($_ -split "`t")[2] -replace '\.WAV$', '') + "'" }) -join ','
function Heard([string]$who) {
  $all = @()
  $end = (Get-Date).AddSeconds(2)
  while ((Get-Date) -lt $end) {
    $all += (Get-MpValue $who "(function() local r = {} for _, f in ipairs{$files} do if PSTF_SoundCopies(f) > 0 then r[#r + 1] = f end end return table.concat(r, ' ') end)()") -split ' '
  }
  @($all | Where-Object { $_ } | Sort-Object -Unique) -join ' '
}
# A click on his portrait and an order: "selected" (files F G H S T) and "order given" lines must all be of one voice set.
function Answers([string]$who, [string]$set) {
  Send-Mp $who "Infinity_OnPortraitLClick(0); Infinity_OnPortraitLClick(5); PSTF_CenterOn($id); local x, y = PSTF_SpritePos($id); PSTF_Input(('wait 700; world %d %d; wait 200; click 1'):format(x + 50, y + 40))"
  $said = Heard $who
  Check ($said -match "^$set[FGHST]\b" -and -not ($said -split ' ' -notmatch "^$set\w$")) "his answers in the $who window are all ${set}: '$said'"
}
try {
  Start-Mp -Ini @{ 'dev.starting_gear' = '1'; 'tbc.turn_based' = '0' }
  Join-Mp $Save
  Start-MpWorld
  Start-Sleep 3
  Write-Host '-- L1'
  $why = Get-MpValue client "(pstfCgMake('sorceress', 1, 15, 'Kaelith Moor', 9, 9, 3, 0, 0, 0, 8, 1, 2, 0, 2, 0, 7))"
  Check ($why -eq '') "the guest's ask: '$why'"
  Wait-MpTrue host "PSTF_CgState() == 'joined'" 15
  Same 'made' '* sorceress voice 7 * bar WMPSOR WMPSOR STPCLF *'
  Write-Host '-- L2'; Weapons 'C'
  Write-Host '-- L2b'
  Send-Mp host 'mpAutoAssignTo(6, 2)'
  Wait-MpTrue client "PSTF_Net($id):match('mine=(%d)') == '1'" 15
  Same 'handed to the guest' '* set CLA *'
  Weapons 'C'
  Write-Host '-- L3'; Customize client 3; Same 'guest customized' '* warlock voice 3 set WL? bar WMPWRL WMPWRL STPWLF *'
  Write-Host '-- L4'; Customize host 8; Same 'host customized' '* amazon voice 8 set AL? bar WMPAMZ WMPAMZ STPALF *'
  foreach ($w in 'host', 'client') { Send-Mp $w "PSTF_CenterOn($id)" }
  Start-Sleep 1
  foreach ($w in 'host', 'client') { Save-MpShot $w "looks_$w" }
  Write-Host '-- L5'; Weapons 'A'
  Write-Host '-- L6'
  Answers client FEMALE3
  $foe = Get-MpValue host '(PSTF_MakeEnemyNearest())'
  foreach ($w in 'host', 'client') { Send-Mp $w "PSTF_SetHp($id, 500, 500)" }
  $x, $y = (Get-MpValue host "(function() local x, y = PSTF_SpritePos($id); return math.floor(x) .. ',' .. math.floor(y) end)()") -split ','
  Send-Mp host "PSTF_SetHp($foe, 500, 500); PSTF_EvalAs($foe, 'ChangeStat(Myself,THAC0,-10,SET)', 1)"  # the party must not kill him first
  Start-Sleep 1
  Send-Mp host "PSTF_EvalAs($foe, 'JumpToPoint([$([int]$x - 40).$([int]$y + 10)])', 1)"
  Start-Sleep 1
  Send-Mp host "PSTF_EvalAs($foe, 'Attack(Player6)', 1)"
  $cry = "(select(5, PSTF_CgItems($id)))"
  foreach ($w in 'host', 'client') { try { Wait-MpTrue $w "$cry ~= ''" 25 } catch {} }
  $h = Get-MpValue host $cry; $c = Get-MpValue client $cry
  Check ($h -like 'FEMALE3?' -and $c -like 'FEMALE3?') "his cry of pain in both windows: '$h' | '$c'"
  Send-Mp host "PSTF_EvalAs($foe, 'Kill(Myself)', 1)"
  Write-Host '-- L7'
  Start-Sleep 2
  $reg = Get-MpValue host "PSTF_Regions():match('(%-?%d+):%a+:%-?%d+:%-?%d+:to0402:')"
  $rx, $ry = (Get-MpValue host "PSTF_Regions():match('$($reg -replace '-', '%-'):%a+:%-?%d+:%-?%d+:[^:]*:[^:]*:(%-?%d+,%-?%d+);')") -split ','
  $from = Get-MpValue host 'PSTF_AreaRes()'
  foreach ($w in 'host', 'client') {
    Send-Mp $w "for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then PSTF_EvalAs(p, ('JumpToPoint([%d.%d])'):format($rx - 200 + 30 * i, $ry + 140), 1) end end"
  }
  Start-Sleep 2
  Send-Mp host "PSTF_CenterAt($rx, $ry)"
  Send-Mp host "local x, y = PSTF_ObjectPoint($reg); PSTF_ClickObject($reg, x, y)"
  foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_AreaRes() ~= '$from' and PSTF_AreaRes() ~= ''" 30 }
  Start-Sleep 2
  Same 'in the next area' '* amazon voice 8 set AL? bar WMPAMZ WMPAMZ STPALF *'
  foreach ($w in 'host', 'client') { Save-MpShot $w "looks_travel_$w" }
  Customize client 3; Same 'guest customized there' '* voice 3 *'
  Answers client MALE3
  foreach ($w in 'host', 'client') { Check ((Read-MpLog $w) -notmatch 'cmd \d+: (?!ok)|faulted|CRASH [(]') "$w log clean" }
} catch { Write-Host "FAIL $_"; $fail++ } finally { Stop-Mp; Exit-Game $lock }
Write-Host "looks: $(if ($fail) { "$fail failed" } else { 'ok' })"
exit [int]($fail -gt 0)
