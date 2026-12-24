# SPDX-License-Identifier: GPL-2.0-or-later
# M2 to M6 (docs/MULTIPLAYER_PLAN.md) in one session with two windows, about a minute:
#   M2 host loads a save, client joins and gets a companion, both reach the same world   M3 the party changes area
#   M4 the host saves   M5 double click on an inventory slot   M6 chat over the head in a fight   C1 a guest makes a character (-Hero: and customizes it)
#   M7 the Players button on the options screen, the chat bar dragged, a guest pauses and resumes, nobody new during a fight
# Needs New-MpSecond (mp_lib.ps1) and a deploy. Pictures and both logs in build\mp.
#   tools\mp\test_play.ps1 [-Only M3,M4] [-Ini @{'smooth.interpolation'='0'}]
param([string]$Save = '000000126', [string[]]$Only = @('M3', 'M4', 'M5', 'M7', 'M6', 'C1'), [hashtable]$Ini = @{ 'tbc.turn_based' = '0' }, [switch]$Hero)  # -Hero: C1 makes the Sorceress (needs the heroes' art), else a tiefling
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0
function Check([bool]$ok, [string]$what) { Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) $what"; if (-not $ok) { $script:fail++ } }
function Step([string]$id, [scriptblock]$run) {
  if ($id -ne 'M2' -and $id -notin $Only) { return }
  Write-Host "-- $id"
  try { & $run } catch {
    Check $false "${id}: $_"
    foreach ($w in 'host', 'client') { try { Save-MpShot $w "fail_${id}_$w" } catch { Write-Host "     $_" } }
    if ($id -eq 'M2' -or "$_" -match 'crashed|closed by itself') { throw 'stop' }
  }
}
$members = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then t[#t + 1] = p end end; return table.concat(t, ' ') end)()"
function Both([string]$expr) { (Get-MpValue host $expr), (Get-MpValue client $expr) }
try {
  Step M2 {
    Start-Mp -Ini $Ini
    Join-Mp $Save
    Check $true "client in the lobby, plays $(Get-MpValue host 'mpaCharacters[2].name')"
    Save-MpShot client 'm2_lobby_client'
    Start-MpWorld
    Start-Sleep 3
    $h, $c = Both $members
    Check ($h -and $h -eq $c) "same party: $h | $c"
    $h, $c = Both 'PSTF_AreaRes()'
    Check ($h -and $h -eq $c) "same area: $h | $c"
    $t0 = Get-MpValue client '(PSTF_WorldTime())'; Start-Sleep 2; $t1 = Get-MpValue client '(PSTF_WorldTime())'
    Check ([double]$t1 -gt [double]$t0) "the client's world runs: $t0 to $t1"
    Save-MpShot host 'm2_world_host'; Save-MpShot client 'm2_world_client'
  }
  Step C1 {
    # A guest makes a character: the host's game makes it and announces it, and it is in both windows with the same name, face and
    # abilities. With -Hero the guest then changes its look and voice on the Customize screen: the host's game makes that and passes it on.
    $who = if ($Hero) { "'sorceress', 1, 15, 'Kaelith Moor', 9, 9, 3, 0, 0, 0, 8, 1, 2, 0, 2, 0, 7" } else { "'tiefling_f', 1, 2, 'Kaelith Moor', 9, 9, 3, 0, 0, 0" }
    $why = Get-MpValue client "(pstfCgMake($who))"
    Check ($why -eq '') "the guest's ask: '$why'"
    foreach ($w in 'host', 'client') { Send-Mp $w "local old = mpOnChatMessage; mpSeen = ''; function mpOnChatMessage(m) mpSeen = mpSeen .. m; return old(m) end" }
    Wait-MpTrue host "PSTF_CgState() == 'joined'" 15
    Start-Sleep 3
    $h, $c = Both $members
    Check ($h -eq $c -and @($h -split ' ').Count -eq 6) "six in both parties: $h | $c"
    $look = "(function() local id = PSTF_PartyId(5); local _, _, _, n, f = PSTF_CgState(id); return n .. ', ' .. f .. ', ' .. PSTF_Stat(id, 36, 38, 39, 40, 41, 42) .. ', set ' .. tostring((select(2, PSTF_CgItems(id)))) end)()"
    $h, $c = Both $look
    Check ($h -like "Kaelith Moor, $(if ($Hero) { 'WMPSOR, *, set CL?' } else { 'WMPANN, *' })" -and $h -eq $c) "same character: $h | $c"
    Save-MpShot host 'c1_host'; Save-MpShot client 'c1_client'
    if ($Hero) {
      $why = Get-MpValue client "(function() currentID = PSTF_PartyId(5); pstfCgCustomOpen(); pstfCuTurn(1); pstfCuVoice(3); pstfCuDone(); return pstfCu.msg end)()"
      Check ($why -eq '') "the guest's Customize: '$why'"
      Start-Sleep 3
      $h, $c = Both "(function() local _, r, v = PSTF_CgOurs(PSTF_PartyId(5)); return r .. ' ' .. v end)()"
      Check ($h -eq 'warlock 3' -and $h -eq $c) "the new look and voice in both windows: $h | $c"
      Save-MpShot client 'c1_customized_client'
    }
    $h, $c = Both 'mpSeen'
    Check (-not $h -and -not $c) "nothing about it in the chat: '$h' | '$c'"
  }
  Step M3 {
    # Each window moves the members it plays next to the exit; then a click on the exit, as a player's.
    $reg = Get-MpValue host "PSTF_Regions():match('(%-?%d+):%a+:%-?%d+:%-?%d+:to0402:[^:]*:%-?%d+,%-?%d+;') or PSTF_Regions():match('(%-?%d+):travel')"
    $xy = (Get-MpValue host "PSTF_Regions():match('$($reg -replace '-', '%-'):%a+:%-?%d+:%-?%d+:[^:]*:[^:]*:(%-?%d+,%-?%d+);')") -split ','
    $from = Get-MpValue host 'PSTF_AreaRes()'
    foreach ($w in 'host', 'client') {
      Send-Mp $w "for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then PSTF_EvalAs(p, ('JumpToPoint([%d.%d])'):format($($xy[0]) - 200 + 30 * i, $($xy[1]) + 140), 1) end end"
    }
    Start-Sleep 2
    Send-Mp host "PSTF_CenterAt($($xy[0]), $($xy[1]))"
    Send-Mp host "local x, y = PSTF_ObjectPoint($reg); PSTF_ClickObject($reg, x, y)"
    foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_AreaRes() ~= '$from' and PSTF_AreaRes() ~= ''" 30 }
    Start-Sleep 3
    $h, $c = Both 'PSTF_AreaRes()'
    Check ($h -eq $c) "both went from $from to $h | $c"
    Save-MpShot client 'm3_client'
  }
  Step M4 {
    $before = @(Get-ChildItem (Join-Path $Mp.host.Home 'mpsave') -Directory | ForEach-Object { "$($_.Name) $($_.LastWriteTime.Ticks)" })
    Send-Mp host 'worldScreen:OnQuickSaveButtonClick(false)'
    Start-Sleep 5
    $new = @(Get-ChildItem (Join-Path $Mp.host.Home 'mpsave') -Directory | Where-Object { "$($_.Name) $($_.LastWriteTime.Ticks)" -notin $before })
    Check ($new.Count -gt 0) "saved: $($new.Name -join ', ')"
    $t0 = Get-MpValue client '(PSTF_WorldTime())'; Start-Sleep 1; $t1 = Get-MpValue client '(PSTF_WorldTime())'
    Check ([double]$t1 -gt [double]$t0) "the client still runs: $t0 to $t1"
  }
  Step M5 {
    Send-Mp host 'Infinity_OnPortraitLClick(0)'; Start-Sleep 1   # the Nameless One's bag: C1's new character has nothing in it
    Send-Mp host 'e:GetActiveEngine():OnLeftPanelButtonClick(3)'
    Wait-MpTrue host "mpOnStack('INVENTORY')" 15
    Start-Sleep 1
    Save-MpShot host 'm5_inventory'
    Send-Mp host 'mpTestDbl = 0; local f = slotDoubleClick; function slotDoubleClick(...) mpTestDbl = mpTestDbl + 1; return f(...) end'
    # Real double clicks (1024x768): the bag's third item, an empty bag slot, a worn ring.
    foreach ($at in '600 537', '900 587', '100 257') { Send-Mp host "PSTF_Input('move $at; wait 250; click 1 2')"; Start-Sleep 2 }
    Save-MpShot host 'm5_after'
    $n = Get-MpValue host 'mpTestDbl'
    Check ([int]$n -ge 2) "$n double clicks reached the slots (the empty one takes none), still running"
    Send-Mp host "for _, m in ipairs{'ITEM_DESCRIPTION', 'POPUP_DETAILS'} do if mpOnStack(m) then Infinity_PopMenu(m) end end"
    Send-Mp host 'e:GetActiveEngine():OnLeftPanelButtonClick(3)'
    Start-Sleep 1
  }
  Step M7 {
    $menus = "(Infinity_IsMenuOnStack('ESC_MENU') and 'options ' or '') .. (e:GetActiveEngine() == e:GetEngineWorld() and 'world' or 'else')"
    # a guest pauses the game for both, and resumes it
    foreach ($want in 'true', 'false') {
      Send-Mp client 'worldScreen:TogglePauseGame(true)'; Start-Sleep 2
      $h, $c = Both 'tostring(worldScreen:CheckIfPaused())'
      Check ($h -eq $want -and $c -eq $want) "the guest toggles pause: paused $h | $c"
    }
    # the chat bar by its tab, with the mouse
    $was = Get-MpValue host "table.concat({Infinity_GetArea('MP_CHAT_OVERLAY')}, ' ')"
    Send-Mp host "local w = Infinity_GetScreenSize(); PSTF_Input(('move %d 21; wait 200; down 1; wait 100; move %d 121; wait 100; move %d 221; wait 100; up 1'):format(w - 420 + 268, w - 420 + 168, w - 420 + 68))"
    Start-Sleep 2
    $now = Get-MpValue host "mpChat.right .. ' ' .. mpChat.top .. ' ' .. table.concat({Infinity_GetArea('MP_CHAT_OVERLAY')}, ' ')"
    Check ($now -like '320 200 -320 200*') "the chat bar dragged 200 px left and down: from $was to $now"
    Save-MpShot host 'm7_chat_host'
    # options screen, then Players
    Send-Mp host 'e:GetActiveEngine():OnLeftPanelButtonClick(7)'; Start-Sleep 2
    Save-MpShot host 'm7_options_host'
    Check ((Get-MpValue host $menus) -like 'options*') 'the options screen is open'
    Send-Mp host "local w, h = Infinity_GetScreenSize(); PSTF_Input(('move %d %d; wait 300; click 1'):format((w - 1024) / 2 + 942, (h - 768) / 2 + 119))"; Start-Sleep 2
    Save-MpShot host 'm7_players_host'
    $on = Get-MpValue host "tostring(mpOnStack('MULTIPLAYER'))"
    Check ($on -match 'true|1') "Players opens the Players screen: $on"
    Send-Mp host 'e:GetActiveEngine():SelectEngine(worldScreen)'; Start-Sleep 1
    # a fight: the guest's ask is refused on its own screen
    Send-Mp host 'PSTF_SetHp(PSTF_MakeEnemyNearest(), 500, 500)'
    Send-Mp host "PSTF_EvalAs(PSTF_PartyId(0), 'Attack(NearestEnemyOf(Myself))', 1)"
    Wait-MpTrue host 'PSTF_CgFight() == 1' 15
    Wait-MpTrue client 'PSTF_CgFight() == 1' 15
    foreach ($w in 'host', 'client') {
      $why = Get-MpValue $w "(pstfCgMake('tiefling_f', 1, 2, 'Late Guest', 9, 9, 3, 0, 0, 0))"
      Check ($why -eq 'in_fight') "no new character in a fight (${w}): '$why'"
    }
  }
  Step M6 {
    # A real fight on the host: the Nameless One swings at the nearest creature, so his action queue is busy.
    $a = Get-MpValue host "PSTF_PartyId(0)"
    Send-Mp host "PSTF_SetHp(PSTF_MakeEnemyNearest(), 500, 500); PSTF_EvalAs($a, 'Attack(NearestEnemyOf(Myself))', 1)"
    Start-Sleep 2
    $act = [int](Get-MpValue host "(PSTF_Action($a))")
    Check ($act -in 3, 94, 98, 134) "the host's character attacks (action $act)"
    # PST shows the line as a world text (CGameText): PSTF_WorldText gives how many there were and the last one's words.
    $n = 0; $bad = @()
    foreach ($w in 'host', 'client', 'client', 'host', 'client', 'host') {
      $n++; $text = "line $n from the $w"
      Send-Mp $w "mpChatEnterKey(); mpChatEditOverlay = '$text'; mpChatSendAndClose()"
      Start-Sleep -Milliseconds 900
      if ($n -le 2) { Save-MpShot host "m6_${w}_line_host"; Save-MpShot client "m6_${w}_line_client" }
      foreach ($see in 'host', 'client') {
        $said = Get-MpValue $see '(select(6, PSTF_WorldText()))'
        if ($said.Trim() -ne $text) { $bad += "'$text' was '$said' in the $see window" }
      }
    }
    Check (-not $bad.Count) "$n chat lines over the heads, both windows$(if ($bad.Count) { ': ' + ($bad -join '; ') })"
  }
  foreach ($w in 'host', 'client') { Check ((Read-MpLog $w) -notmatch 'cmd \d+: (?!ok)|faulted|CRASH [(]') "$w log clean" }
} catch { if ("$_" -ne 'stop') { Write-Host "FAIL $_"; $fail++ } } finally { Stop-Mp; Exit-Game $lock }
Write-Host "play: $(if ($fail) { "$fail failed" } else { 'ok' })"
exit [int]($fail -gt 0)
