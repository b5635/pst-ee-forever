# SPDX-License-Identifier: GPL-2.0-or-later
# Turn-based fights and rolls in a multiplayer game, two windows on this PC (docs/MULTIPLAYER_PLAN.md phase 3):
#   T1 who runs what: names of the creatures on both PCs   T2 a fight starts in both with the same order   T3 each player plays
#   their own turns, nobody else's   T4 rolls, HP, stances and effects reach the other PC   T5 the guest and the host switch the mode
#   T6 a lock roll is watched   T7 a dialogue's roll rows   T8 the guest leaves mid-fight   T9 attacks of opportunity between two PCs   T10 the guest's spells
#   T11 shared turns: neighbours in the order act at the same time, each player with their own, the foe after all of them
# T2 to T10 follow one turn at a time, so shared_turns is off for them; T11 switches it on on the host.
# Needs New-MpSecond (mp_lib.ps1) and a deploy. Pictures and both logs in build\mp.
#   tools\mp\test_turns.ps1 [-Only T2,T3] [-Ini @{'tbc.turn_based'='0'}]   (turn_based=0 fails T2: the toggle check)
param([string]$Save = '000000126', [string[]]$Only = @('T1', 'T2', 'T3', 'T4', 'T5', 'T6', 'T7', 'T8', 'T9', 'T10', 'T11'), [hashtable]$Ini = @{ 'tbc.turn_based' = '1' })
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0
$t00 = Get-Date
function Check([bool]$ok, [string]$what) { Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) $what"; if (-not $ok) { $script:fail++ } }
function Step([string]$id, [scriptblock]$run) {
  if ($id -ne 'T0' -and $id -notin $Only) { return }
  Write-Host "-- $id ($([int]((Get-Date) - $t00).TotalSeconds) s)"
  try { & $run } catch {
    Check $false "${id}: $_"
    foreach ($w in 'host', 'client') { try { Save-MpShot $w "fail_${id}_$w" } catch { Write-Host "     $_" } }
    if ($id -eq 'T0' -or "$_" -match 'crashed|closed by itself') { throw 'stop' }
  }
}
# PSTF_TbcNet as a table
function Net([string]$who) {
  $h = @{}
  foreach ($p in ((Get-MpValue $who 'PSTF_TbcNet(1)') -split ' ')) { $k, $v = $p -split '=', 2; $h[$k] = $v }
  $h
}
function Both([string]$expr) { (Get-MpValue host $expr), (Get-MpValue client $expr) }
# The order without who has had its turn: the same on both PCs, whenever each was asked.
function Order($n) { (($n.order -replace '[x*]', '') -split ',' | Where-Object { $_ }) -join ',' }
$ids = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then t[#t + 1] = PSTF_Net(p):match('id=(%S+)') end end; return table.concat(t, ' ') end)()"
try {
  Step T0 {
    $want = @{ 'tbc.shared_turns' = '0' }
    foreach ($k in $Ini.Keys) { $want[$k] = $Ini[$k] }
    Start-Mp -Ini $want
    Join-Mp $Save
    Start-MpWorld
    Start-Sleep 2
  }
  Step T1 {
    Wait-MpTrue host "PSTF_Net():find('peers=1') ~= nil" 10
    Wait-MpTrue client "PSTF_Net():find('peers=1') ~= nil" 10
    $h, $c = Both $ids
    Check ($h -and $h -eq $c) "the party has the same names on both PCs: $h | $c"
    $h, $c = Both "PSTF_Net(PSTF_PartyId(1)):match('mine=(%d)')"
    Check ($h -eq '0' -and $c -eq '1') "the guest's character is run by the guest: host $h, guest $c"
    $h, $c = Both "PSTF_Net():match('role=(%a+)')"
    Check ($h -eq 'host' -and $c -eq 'guest') "roles: $h, $c"
  }
  # One roll panel, opened on one PC and watched on the other: $who rolls a forced number.
  function Rolled([string]$who, [string]$name, [int]$nat, [int]$outcome, [switch]$Skip) {
    $o = if ($who -eq 'host') { 'client' } else { 'host' }
    Wait-MpTrue $who 'pstfDr.open and not pstfDr.r.watch' 20
    Wait-MpTrue $o 'pstfDr.open and pstfDr.r.watch' 5
    $a = Get-MpValue $who "(pstfDr.r.title .. ' ' .. pstfDr.r.mod .. ' ' .. pstfDr.r.dc)"
    $b = Get-MpValue $o "(pstfDr.r.title .. ' ' .. pstfDr.r.mod .. ' ' .. pstfDr.r.dc)"
    Check ($a -eq $b) "${name}: the same panel in both windows: $a | $b"
    Check ((Get-MpValue $o 'pstfDrCanRoll()') -ne 'true') "${name}: only the one who rolls can roll"
    Start-Sleep 1
    Send-Mp $who "PSTF_RollForce($nat); pstfDrRollClick()"
    Wait-MpTrue $o 'pstfDr.t0 ~= nil' 5
    $a = Get-MpValue $who "(pstfDr.nat .. ' ' .. pstfDr.total .. ' ' .. pstfDr.out)"
    $b = Get-MpValue $o "(pstfDr.nat .. ' ' .. pstfDr.total .. ' ' .. pstfDr.out)"
    Check ($a -eq $b -and $a -match "^$nat .* $outcome$") "${name}: the same throw: $a | $b"
    if ($Skip) {  # both panels go to the result
      Send-Mp $who 'pstfDrSkip()'
      Wait-MpTrue $o 'pstfDr.skipped ~= nil' 5
      Check $true "${name}: skipped in both"
    }
    Wait-MpTrue $who 'pstfDrContinueOn()' 15
    Save-MpShot $who "${name}_$who"; Save-MpShot $o "${name}_$o"
    Send-Mp $who 'pstfDrContinue()'
    Wait-MpTrue $o 'not pstfDr.open' 10
    Check $true "${name}: gone in both"
  }
  Step T6 {
    # The host's character fails to pick a door's lock; the guest's character then bashes it open.
    $a = Get-MpValue host 'PSTF_PartyId(0)'
    $f = Get-MpValue host "(function() for id, x, y, n in PSTF_Locks($a, 4000):gmatch('(%-?%d+):%a+:%d:%d+:(%-?%d+),(%-?%d+):([^;]+);') do return id .. ' ' .. x .. ' ' .. y .. ' ' .. n end end)()"
    $id, $x, $y, $name = $f -split ' ', 4
    Send-Mp host "PSTF_SetLock($id, 1, 20)"
    $net = Get-MpValue host "PSTF_Net($id):match('id=(%S+)')"
    $cid = Get-MpValue client "(function() for id, n in PSTF_Locks(PSTF_PartyId(1), 6000):gmatch('(%-?%d+):%a+:%d:%d+:%-?%d+,%-?%d+:([^;]+);') do if n == '$name' then return id end end end)()"
    Check ((Get-MpValue client "PSTF_Net($cid):match('id=(%S+)')") -eq $net) "the door $name has one name on both PCs: $net"
    Send-Mp client "PSTF_SetLock($cid, 1, 20)"
    Send-Mp host "PSTF_EvalAs($a, 'JumpToPoint([$([int]$x - 90).$([int]$y + 40)])', 1)"
    $b = Get-MpValue client 'PSTF_PartyId(1)'
    Send-Mp client "PSTF_EvalAs($b, 'JumpToPoint([$([int]$x - 40).$([int]$y + 60)])', 1)"
    Start-Sleep 1
    Send-Mp host "PSTF_EvalAs($a, 'PickLock(""$name"")', 1)"
    Rolled host 't6_pick' 1 2
    Start-Sleep 1
    $at = (Read-MpLog client).Length
    Send-Mp client "PSTF_EvalAs($b, 'BashDoor(""$name"")', 1)"
    Rolled client 't6_bash' 20 3 -Skip
    Start-Sleep 2
    $q = "(function() for id, l in PSTF_Locks(PSTF_PartyId(0), 6000):gmatch('(%-?%d+):%a+:(%d):') do if id == 'ID' then return l end end end)()"
    $h = Get-MpValue host ($q.Replace('ID', $id)); $c = Get-MpValue client ($q.Replace('ID', $cid))
    Check ($h -eq '0' -and $c -eq '0') "the bashed door is open on both PCs (locked: host $h, guest $c)"
    $h = Get-MpValue host 'worldScreen:CheckIfPaused()'; $c = Get-MpValue client 'worldScreen:CheckIfPaused()'
    Check ($h -ne 'true' -and $c -ne 'true') "nobody stays paused: $h $c"
  }
  Step T7 {
    # dlgroll.lua's skeleton: a reply that needs STR 13. The host talks, the guest sees the row and the roll.
    $a = Get-MpValue host 'PSTF_PartyId(0)'; $m = Get-MpValue host 'PSTF_PartyId(3)'
    foreach ($do in 'DestroyPartyItem("PRYBAR",1)', 'SetGlobal("Skeleton_Examine","GLOBAL",1)', 'SetGlobal("Morte_Skel_Mort_Quip2","GLOBAL",1)') { Send-Mp host "PSTF_EvalAs($a, '$do')" }
    Send-Mp host "PSTF_EvalAs($m, 'StartDialogOverride(""DSKELW"",Protagonist)', 1)"
    $row = "(function() for k, v in ipairs(dialogTable) do if v.pstfRoll then return k end end end)()"
    Wait-MpTrue host 'hasDialogResponse and #dialogTable > 0' 10
    Start-Sleep 1
    Save-MpShot client 't7_more_client'
    Send-Mp host "if #dialogOverflowTable > 0 then for _, v in ipairs(dialogOverflowTable) do table.insert(dialogTable, v) end; dialogOverflowTable = {}; buildResponsesList(); triggerChatboxScroll() end"  # Show More
    Wait-MpTrue host $row 3
    Wait-MpTrue client $row 5
    Start-Sleep 1
    Save-MpShot host 't7_list_host'; Save-MpShot client 't7_list_client'
    $all = "(function() local t = {}; for k, v in ipairs(dialogTable) do t[#t + 1] = (getDialogEntryText(k):gsub('%^0x%x%x%x%x%x%x%x%x', ''):gsub('%^%-', ''):gsub('^%s+', '')) end; return table.concat(t, ' / ') end)()"
    Write-Host "     host:  $(Get-MpValue host $all)"; Write-Host "     guest: $(Get-MpValue client $all)"
    $n = "(function() local n, m = 0, 0; for _, t in ipairs{dialogTable, dialogOverflowTable} do for k, v in ipairs(t) do if v.pstfRoll then n = n + 1 elseif v.marker or v.far then m = m + 1 end end end; return n .. ' and ' .. m .. ' replies' end)()"
    $h, $c = Both $n
    Check ($h -eq $c) "roll rows, host and guest: $h | $c"
    Send-Mp host "pstfDlgReplyClick(dialogTable[$row].marker)"
    Rolled host 't7' 15 1
    Start-Sleep 1
    Save-MpShot client 't7_won_client'
    $h, $c = Both $n
    Write-Host "     host:  $(Get-MpValue host $all)"; Write-Host "     guest: $(Get-MpValue client $all)"
    Check ($h -eq $c) "rows after the won roll: $h | $c"
    for ($i = 0; $i -lt 12 -and (Get-MpValue host 'PSTF_DlgNode()') -ne '0'; $i++) {
      Send-Mp host "for k, v in ipairs(dialogTable) do if v.marker and not v.pstfRoll then worldScreen:OnDialogReplyClick(v.marker) return end end worldScreen:StepDialog()"
      Start-Sleep -Milliseconds 700
    }
  }
  if ($Only | Where-Object { $_ -in 'T2', 'T3', 'T4', 'T5', 'T8', 'T9', 'T10', 'T11' }) {
    Step T0 {
      # T6 leaves its two at a door with nobody near: back to the others
      $x, $y = (Get-MpValue host "(function() local x, y = PSTF_SpritePos(PSTF_PartyId(2)) return x .. ' ' .. y end)()") -split ' '
      Send-Mp host "PSTF_EvalAs(PSTF_PartyId(0), 'JumpToPoint([$([int]$x - 48).$y])', 1)"
      Send-Mp client "PSTF_EvalAs(PSTF_PartyId(1), 'JumpToPoint([$([int]$x - 96).$y])', 1)"
      Start-Sleep 1
      Send-Mp host 'PSTF_MakeEnemyNearest()'
      Wait-MpTrue host "PSTF_TbcNet(1):find('running=1') ~= nil" 15
      Send-Mp host "for i = 1, 40 do local id = PSTF_FightId(i); if not id or id == -1 then break end; if PSTF_Side(id) == 2 then PSTF_SetHp(id, 500, 500) end end"
    }
  }
  Step T2 {
    foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_TbcNet(1):find('running=1') ~= nil" 15 }
    Start-Sleep 1
    $h = Net host; $c = Net client
    Check ((Order $h) -eq (Order $c) -and $h.in -eq $c.in -and [int]$h.in -ge 3) "same order: $(Order $h) | $(Order $c)"
    Check ($h.fight -eq $c.fight -and $h.cur -eq $c.cur) "same fight and turn: $($h.fight) $($h.cur) | $($c.fight) $($c.cur)"
    Save-MpShot host 't2_host'; Save-MpShot client 't2_client'
  }
  Step T3 {
    # 24 turns at most: each player walks a little and ends their own turns; the other PC may not.
    $own = @{ host = 0; client = 0 }; $refused = 0; $rounds = @{}; $last = ''; $moved = 0; $foe = 0
    $end = (Get-Date).AddSeconds(100)
    while ((Get-Date) -lt $end -and ($own.host -lt 2 -or $own.client -lt 2 -or $foe -lt 1)) {
      $h = Net host
      if ($h.running -ne '1') { break }
      $key = "$($h.round) $($h.cur)"
      if ($key -eq $last) { Start-Sleep -Milliseconds 150; continue }
      $c = Net client
      if ($c.cur -ne $h.cur) { Start-Sleep -Milliseconds 100; continue }
      $last = $key; $rounds[$h.round] = 1
      $who = if ($h.mine -eq '1') { 'host' } else { 'client' }
      $other = if ($who -eq 'host') { 'client' } else { 'host' }
      if ((Get-MpValue $who '(PSTF_PlayerEndTurn ~= nil and select(3, PSTF_TbcCurrent()))') -ne 'true') { $foe++; continue }
      if ((Get-MpValue $other 'PSTF_PlayerEndTurn()') -eq 'false') { $refused++ }
      # its feet: a short walk seen on the other PC
      $id = Get-MpValue $who '(PSTF_TbcCurrent())'
      $far = Get-MpValue $other '(PSTF_TbcCurrent())'
      $x0 = Get-MpValue $other "(function() local x, y = PSTF_SpritePos($far) return x .. ' ' .. y end)()"
      Send-Mp $who "local x, y = PSTF_SpritePos($id); PSTF_EvalAs($id, ('MoveToPoint([%d.%d])'):format(x + 60, y + 30), 1)"
      Start-Sleep -Milliseconds 1500
      $x1 = Get-MpValue $other "(function() local x, y = PSTF_SpritePos($far) return x .. ' ' .. y end)()"
      if ($x0 -ne $x1) { $moved++ }
      for ($i = 0; $i -lt 20 -and (Get-MpValue $who 'PSTF_PlayerEndTurn()') -ne 'true'; $i++) { Start-Sleep -Milliseconds 300 }
      $own[$who]++
      Write-Host "     round $($h.round): $who played $($h.cur) ($x0 -> $x1 in the other window)"
    }
    Check ($own.host -ge 2 -and $own.client -ge 2) "turns played: host $($own.host), guest $($own.client), foes $foe, rounds $($rounds.Count)"
    Check ($refused -eq ($own.host + $own.client)) "End Turn refused to the other player $refused times"
    Check ($moved -ge 2) "$moved walks seen on the other PC"
    Check ((Read-MpLog host) -notmatch 'does not count|does not answer') 'every End Turn of the guest counted, no turn passed over'
    Check ((Read-MpLog client) -notmatch 'fight \d+ over') 'the guest kept the same fight (the host sets its clock back now and then)'
  }
  Step T4 {
    # The guest's character swings, then casts, in its own turn; the host sees the rolls and the damage.
    $n0 = [int](Net host).rolls
    $hit = $false; $end = (Get-Date).AddSeconds(60)
    while (-not $hit -and (Get-Date) -lt $end) {
      $c = Net client
      if ($c.running -ne '1') { break }
      if ($c.mine -eq '1' -and $c.handed -eq '0' -and (Get-MpValue client '(select(3, PSTF_TbcCurrent()))') -eq 'true') {
        $id = Get-MpValue client '(PSTF_TbcCurrent())'
        Send-Mp client "PSTF_EvalAs($id, 'Attack(NearestEnemyOf(Myself))', 1)"
        for ($i = 0; $i -lt 30; $i++) { Start-Sleep -Milliseconds 300; if ([int](Net host).rolls -gt $n0) { $hit = $true; break } }
        Save-MpShot host 't4_host'; Save-MpShot client 't4_client'
        for ($i = 0; $i -lt 20 -and (Get-MpValue client 'PSTF_PlayerEndTurn()') -ne 'true'; $i++) { Start-Sleep -Milliseconds 300 }
      } elseif ((Get-MpValue host '(select(3, PSTF_TbcCurrent()))') -eq 'true') { Send-Mp host 'PSTF_PlayerEndTurn()' }
      Start-Sleep -Milliseconds 200
    }
    Check $hit "the guest's attack roll reached the host (rolls $n0 -> $((Net host).rolls))"
    $hp = "(function() local t = {}; for i = 1, 40 do local id = PSTF_FightId(i); if not id or id == -1 then break end; t[#t + 1] = PSTF_Net(id):match('id=(%S+)') .. '=' .. tostring((select(3, PSTF_Stats(id)))) end; table.sort(t); return table.concat(t, ' ') end)()"
    Start-Sleep 1
    $h, $c = Both $hp
    Check ($h -and $h -eq $c) "same hit points: $h | $c"
  }
  Step T10 {
    # The guest's Dak'kon casts at the host's creature, then on himself: the host gets the damage and the icon.
    $me = Get-MpValue client 'PSTF_PartyId(1)'
    $foe = Get-MpValue client "(function() for i = 1, 40 do local id = PSTF_FightId(i); if not id or id == -1 then return -1 end; if PSTF_Side(id) == 2 then return id end end end)()"
    Send-Mp client "PSTF_EvalAs($me, 'AddXPObject(Myself,3000000)')"
    $spells = @(2107, 2216); $k = 0; $refused = 0; $end = (Get-Date).AddSeconds(60)
    $hp0 = [int](Get-MpValue host "(select(3, PSTF_Stats($foe)))")
    while ($k -lt 2 -and (Get-Date) -lt $end) {
      $c = Net client
      if ($c.running -ne '1') { break }
      if ($c.mine -eq '1' -and $c.handed -eq '0' -and (Get-MpValue client '(PSTF_TbcCurrent())') -eq $me) {
        $who = if ($k -eq 0) { 'NearestEnemyOf(Myself)' } else { 'Myself' }
        $n0 = [int](Get-MpValue client "PSTF_Casts($me)")
        Send-Mp client "PSTF_EvalAs($me, 'SpellNoDec($who,$($spells[$k]))')"
        for ($i = 0; $i -lt 30 -and [int](Get-MpValue client "PSTF_Casts($me)") -eq $n0; $i++) { Start-Sleep -Milliseconds 200 }
        if ($i -lt 30) { $k++ }
        for ($i = 0; $i -lt 40 -and (Get-MpValue client 'PSTF_PlayerEndTurn()') -ne 'true'; $i++) { $refused++; Start-Sleep -Milliseconds 300 }
      } elseif ((Get-MpValue host '(select(3, PSTF_TbcCurrent()))') -eq 'true') { Send-Mp host 'PSTF_PlayerEndTurn()' }
      Start-Sleep -Milliseconds 150
    }
    Start-Sleep 1
    $h, $c = Both "(select(3, PSTF_Stats($foe)))"
    Check ($k -ge 1 -and [int]$h -lt $hp0 -and $h -eq $c) "Magic Missile from the guest hurt the host's creature: $hp0 -> $h | $c"
    Check ($refused -gt 0) "End Turn waited for the spell ($refused times)"
    $h, $c = Both "(function() local n, s = PSTF_Status(PSTF_PartyId(1)); return n .. ' ' .. tostring(s) end)()"
    Check ($k -eq 2 -and $h -eq $c -and $h -notmatch '^0') "same status icons on the guest's character: $h | $c"
    Save-MpShot host 't10_host'; Save-MpShot client 't10_client'
  }
  function Read-Combat($who) {   # the game keeps this file open: read it shared
    $f = [IO.File]::Open((Join-Path $Mp.$who.Game 'pst_forever\logs\combat.log'), 'Open', 'Read', 'ReadWrite, Delete')
    try { (New-Object IO.StreamReader $f).ReadToEnd() } finally { $f.Close() }
  }
  Step T9 {
    # Attacks of opportunity between two PCs: the guest's character walks out of the foe's reach (the host's creature swings), the
    # foe walks out of the guest's (its character swings on the guest's PC while the foe waits on the host's).
    $foe = Get-MpValue host "(function() for i = 1, 40 do local id = PSTF_FightId(i); if not id or id == -1 then return -1 end; if PSTF_Side(id) == 2 then return id end end end)()"
    $fnet = Get-MpValue host "PSTF_Net($foe):match('id=(%S+)')"
    $end = (Get-Date).AddSeconds(70); $did = @{}
    Send-Mp host "PSTF_SetHp($foe, 300, 300)"
    while ((Get-Date) -lt $end -and -not ($did.out -and $did.in)) {
      $h = Net host
      if ($h.running -ne '1') { break }
      $me = Get-MpValue client 'PSTF_PartyId(1)'
      if ($h.mine -eq '0') {
        $c = Net client
        if ($c.cur -ne $h.cur -or $c.handed -eq '1') { continue }
        $p = Get-MpValue host "(function() local x, y = PSTF_SpritePos($foe) return x .. ' ' .. y end)()"
        $x, $y = $p -split ' '
        # beside the foe, then away: twice the foe's reach
        Send-Mp client "PSTF_EvalAs($me, 'JumpToPoint([$([int]$x + 34).$y])', 1)"
        Start-Sleep -Milliseconds 700
        Send-Mp client "PSTF_EvalAs($me, 'MoveToPoint([$([int]$x + 190).$([int]$y + 40)])', 1)"
        Start-Sleep 3
        Send-Mp client "PSTF_EvalAs($me, 'JumpToPoint([$([int]$x + 34).$y])', 1)"   # and back beside it for the foe's own turn
        Start-Sleep -Milliseconds 700
        for ($i = 0; $i -lt 20 -and (Get-MpValue client 'PSTF_PlayerEndTurn()') -ne 'true'; $i++) { Start-Sleep -Milliseconds 300 }
      } elseif ($h.cur -eq $fnet -and (Get-MpValue host '(select(3, PSTF_TbcCurrent()))') -ne 'true') {
        $x, $y = (Get-MpValue host "(function() local x, y = PSTF_SpritePos($foe) return x .. ' ' .. y end)()") -split ' '
        Send-Mp host "PSTF_EvalAs($foe, 'MoveToPoint([$([int]$x - 190).$([int]$y + 40)])', 1)"
        Start-Sleep 3
      } elseif ((Get-MpValue host '(select(3, PSTF_TbcCurrent()))') -eq 'true') { Send-Mp host 'PSTF_PlayerEndTurn()' }
      Start-Sleep -Milliseconds 150
      $l = Read-Combat host
      $k = Read-Combat client
      $did.in = $l -match "AOO .*swung \(its player's PC\)"; $did.out = $k -match "AOO .*swung \(its player's PC\)"
    }
    Check $did.out "the foe (host's PC) swung at the guest's character as it walked away"
    Check $did.in "the guest's character swung at the foe as it walked away"
    Check (-not ($l + $k -match 'no answer about its attack')) 'no reaction went without an answer'
  }
  Step T11 {
    # The order: the host's Nameless One, the guest's character, another one of the host's, a foe, the rest.
    $a = Get-MpValue host 'PSTF_PartyId(0)'; $b = Get-MpValue host 'PSTF_PartyId(1)'; $c = Get-MpValue host 'PSTF_PartyId(2)'
    $mine = Get-MpValue client 'PSTF_PartyId(1)'
    $foe = Get-MpValue host "(function() for i = 1, 40 do local id = PSTF_FightId(i); if not id or id == -1 then return -1 end; if PSTF_Side(id) == 2 then return id end end end)()"
    $na, $nb, $nc, $nf = $a, $b, $c, $foe | ForEach-Object { Get-MpValue host "PSTF_Net($_):match('id=(%S+)')" }
    Send-Mp host "PSTF_SharedTurns(1); PSTF_SetInitiative($a, -80); PSTF_SetInitiative($b, -70); PSTF_SetInitiative($c, -60); PSTF_SetInitiative($foe, -50)"
    function Acting($n) { (($n.order -split ',' | Where-Object { $_ -match '\*$' }) -replace '\*', '' | Sort-Object) -join ' ' }
    function EndTurn([string]$who, [string]$id) {   # ends that one's turn, once it has the orders in that window
      for ($i = 0; $i -lt 40; $i++) {
        if ((Get-MpValue $who "((PSTF_TbcCurrent()) == $id and PSTF_PlayerEndTurn())") -eq 'true') { return }
        Start-Sleep -Milliseconds 200
      }
      throw "$who cannot end the turn of $id"
    }
    # On to the next round, which the three begin together: until then everybody's turns are ended as they come.
    function To-Group {
      $r0 = (Net host).round
      $all = ($na, $nb, $nc | Sort-Object) -join ' '; $end = (Get-Date).AddSeconds(40)
      while ((Get-Date) -lt $end) {
        $h = Net host
        if ($h.running -ne '1') { throw 'the fight is over' }
        if ([int]$h.round -gt [int]$r0 -and (Acting $h) -eq $all) { Start-Sleep -Milliseconds 500; return }
        foreach ($w in 'host', 'client') { Send-Mp $w "local _, r, p = PSTF_TbcCurrent() if p and r <= $r0 then PSTF_PlayerEndTurn() end" }
        Start-Sleep -Milliseconds 150
      }
      throw "the three never act together: $($h.order)"
    }
    To-Group
    $h = Net host; $g = Net client
    Check ((Acting $h) -eq (Acting $g)) "three act at once on both PCs: $(Acting $h) | $(Acting $g)"
    Check ($h.cur -eq $na -and $g.cur -eq $nb) "each player has their own: host $($h.cur), guest $($g.cur)"
    Save-MpShot host 't11_host'; Save-MpShot client 't11_client'
    # both walk at the same moment, each seen on the other PC
    $pos = { param($w, $i) (Get-MpValue $w "(function() local x, y = PSTF_SpritePos($i) return x .. ' ' .. y end)()") -split ' ' }
    $fa = Get-MpValue client 'PSTF_PartyId(0)'
    $x1, $y1 = & $pos host $a; $x2, $y2 = & $pos client $mine; $p1 = & $pos client $fa; $p2 = & $pos host $b
    Send-Mp host "PSTF_EvalAs($a, 'MoveToPoint([$([int]$x1 - 70).$([int]$y1 + 40)])', 1)"
    Send-Mp client "PSTF_EvalAs($mine, 'MoveToPoint([$([int]$x2 + 60).$([int]$y2 + 50)])', 1)"
    Start-Sleep -Milliseconds 2500
    $q1 = & $pos client $fa; $q2 = & $pos host $b
    Check ("$p1" -ne "$q1" -and "$p2" -ne "$q2") "both walked in the same span: host's $p1 -> $q1 (seen by the guest), guest's $p2 -> $q2 (seen by the host)"
    # the host can take its other one, never the guest's
    Check ((Get-MpValue host "PSTF_TurnSwitch($b)") -eq 'false') "the host cannot take the guest's character"
    Check ((Get-MpValue host "PSTF_TurnSwitch($c)") -eq 'true') 'the host switches to its other one'
    Wait-MpTrue host "(PSTF_TbcCurrent()) == $c" 5
    Check ((Net client).cur -eq $nb) 'the guest keeps their own meanwhile'
    # the host's two end, the guest's does not: the foe waits
    EndTurn host $c
    Wait-MpTrue host "(PSTF_TbcCurrent()) == $a" 5
    EndTurn host $a
    Start-Sleep -Milliseconds 1500
    $h = Net host; $g = Net client
    Check ((Acting $h) -eq $nb -and (Acting $g) -eq $nb) "only the guest's turn is left, the foe waits: $(Acting $h) | $(Acting $g)"
    EndTurn client $mine
    Wait-MpTrue host "(PSTF_TbcCurrent()) == $foe" 8
    Check $true "the foe goes once the guest is done too"
    # the other way round: the guest ends first
    To-Group
    EndTurn client $mine
    Start-Sleep -Milliseconds 1500
    $h = Net host; $g = Net client
    $two = ($na, $nc | Sort-Object) -join ' '
    Check ((Acting $h) -eq $two -and (Acting $g) -eq $two) "the guest is done first, the host's two go on: $(Acting $h) | $(Acting $g)"
    Check ((Get-MpValue client 'PSTF_PlayerEndTurn()') -eq 'false') 'the guest has nothing left to end'
    EndTurn host $a
    EndTurn host $c
    Wait-MpTrue host "(PSTF_TbcCurrent()) == $foe" 8
    Check ((Read-MpLog host) -notmatch 'does not answer') 'nobody was passed over'
    Send-Mp host 'PSTF_SharedTurns(0)'
  }
  Step T5 {
    foreach ($by in 'client', 'host') {
      Send-Mp $by "PSTF_CombatMode(0, 'the HUD button')"
      foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_TbcNet(1):find('running=0') ~= nil and PSTF_CombatMode():sub(1, 1) == '0'" 5 }
      Check $true "the $by switches to real time: the fight is over in both windows"
      Send-Mp $by 'PSTF_CombatMode(1)'
      foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_TbcNet(1):find('running=1') ~= nil" 15 }
      Check $true 'and back to turns in both'
    }
    Check ((Read-MpLog client) -match 'combat mode sound turn_based_exit') "the guest's button plays its sound"
  }
  Step T8 {
    Stop-Process -Id $Mp.client.Proc.Id -Confirm:$false
    $Mp.client.Proc.WaitForExit(10000) | Out-Null
    # the host goes on: nobody waits for the turn of a player who is gone
    $at = (Read-MpLog host).Length
    $turns = @{}; $end = (Get-Date).AddSeconds(45)
    while ((Get-Date) -lt $end -and $turns.Count -lt 5) {
      $h = Net host
      if ($h.running -ne '1') { break }
      $turns["$($h.round) $($h.cur)"] = 1
      if ((Get-MpValue host '(select(3, PSTF_TbcCurrent()))') -eq 'true') { Send-Mp host 'PSTF_PlayerEndTurn()' }
      Start-Sleep -Milliseconds 400
    }
    Check ($turns.Count -ge 5) "$($turns.Count) turns went on after the guest's game closed"
  }
  foreach ($w in 'host', 'client') { Check ((Read-MpLog $w) -notmatch 'cmd \d+: (?!ok)|faulted|CRASH [(]') "$w log clean" }
} catch { if ("$_" -ne 'stop') { Write-Host "FAIL $_"; $fail++ } } finally { Stop-Mp; Exit-Game $lock }
Write-Host "turns: $(if ($fail) { "$fail failed" } else { 'ok' }) ($([int]((Get-Date) - $t00).TotalSeconds) s)"
exit [int]($fail -gt 0)
